#include "clLocalHistoryStore.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
constexpr std::string_view kPathFile = "path.txt";
constexpr std::string_view kBeforeSave = "before";
constexpr std::string_view kSaved = "saved";
constexpr std::string_view kUnsaved = "unsaved";
// File systems usually allow 255 bytes for a name. The name of a version also has the time and the kind
constexpr size_t kMaxNameLength = 150;

std::string ToUTF8(const fs::path& path)
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

std::optional<std::string> ReadFile(const fs::path& path)
{
    std::ifstream in{path, std::ios::binary};
    if (!in) {
        return std::nullopt;
    }
    std::string content{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    if (in.bad()) {
        return std::nullopt;
    }
    return content;
}

/// Write to a temporary file first: a version is complete, or it does not exist
bool WriteFile(const fs::path& path, const std::string& content)
{
    fs::path temp = path;
    temp += ".tmp";
    std::error_code ec;
    {
        std::ofstream out{temp, std::ios::binary | std::ios::trunc};
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        if (!out) {
            fs::remove(temp, ec);
            return false;
        }
    }
    fs::rename(temp, path, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        return false;
    }
    return true;
}

/// FNV-1a. std::hash can change between versions of the compiler
std::string Hash(std::string_view text)
{
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : text) {
        hash = (hash ^ c) * 1099511628211ULL;
    }
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(hash));
    return buffer;
}

/// Keep the end of a long name: it has the extension
std::string ShortenName(std::string name)
{
    if (name.length() > kMaxNameLength) {
        size_t start = name.length() - kMaxNameLength;
        while (start < name.length() && (static_cast<unsigned char>(name[start]) & 0xC0) == 0x80) {
            ++start; // do not cut a UTF-8 character
        }
        name.erase(0, start);
    }
    return name;
}

/// The name of a version is <time>-<kind>-<file name>
std::optional<clLocalHistoryStore::Version> ParseName(const fs::path& file)
{
    const std::string name = ToUTF8(file.filename());
    if (name.ends_with(".tmp")) {
        return std::nullopt;
    }
    clLocalHistoryStore::Version version;
    const char* end = name.data() + name.size();
    const auto [ptr, error] = std::from_chars(name.data(), end, version.time_ms);
    if (error != std::errc{} || ptr == end || *ptr != '-') {
        return std::nullopt;
    }
    std::string_view rest{ptr + 1, static_cast<size_t>(end - ptr - 1)};
    const std::string_view kind = rest.substr(0, rest.find('-'));
    if (kind == kBeforeSave) {
        version.kind = clLocalHistoryStore::Kind::kBeforeSave;
    } else if (kind == kSaved) {
        version.kind = clLocalHistoryStore::Kind::kSaved;
    } else if (kind == kUnsaved) {
        version.kind = clLocalHistoryStore::Kind::kUnsaved;
    } else {
        return std::nullopt;
    }
    version.file = file;
    return version;
}

std::vector<fs::path> ListFolder(const fs::path& folder)
{
    std::vector<fs::path> result;
    std::error_code ec;
    for (fs::directory_iterator it{folder, ec}, end; !ec && it != end; it.increment(ec)) {
        result.push_back(it->path());
    }
    return result;
}
} // namespace

clLocalHistoryStore::clLocalHistoryStore(fs::path root)
    : clLocalHistoryStore(std::move(root), Limits{})
{
}

clLocalHistoryStore::clLocalHistoryStore(fs::path root, const Limits& limits)
    : m_root(std::move(root))
    , m_limits(limits)
{
}

fs::path clLocalHistoryStore::ToPath(std::string_view utf8) { return {std::u8string{utf8.begin(), utf8.end()}}; }

fs::path clLocalHistoryStore::GetFolder(const std::string& path) const { return m_root / Hash(path); }

std::string clLocalHistoryStore::ReadPath(const fs::path& folder) { return ReadFile(folder / kPathFile).value_or(""); }

std::vector<clLocalHistoryStore::Version> clLocalHistoryStore::ReadFolder(const fs::path& folder)
{
    std::vector<Version> versions;
    for (const auto& file : ListFolder(folder)) {
        auto version = ParseName(file);
        if (!version) {
            continue;
        }
        std::error_code ec;
        version->size = fs::file_size(file, ec);
        if (!ec) {
            versions.push_back(std::move(*version));
        }
    }
    std::sort(
        versions.begin(), versions.end(), [](const Version& a, const Version& b) { return a.time_ms > b.time_ms; });
    return versions;
}

bool clLocalHistoryStore::PrepareFolder(const fs::path& folder, const std::string& path)
{
    std::error_code ec;
    if (fs::exists(folder / kPathFile, ec)) {
        // 2 paths can have the same hash, but this is very rare: do not mix their versions
        return ReadPath(folder) == path;
    }
    fs::create_directories(folder, ec);
    if (ec) {
        return false;
    }
    // Other users must not read the copies: the original can be in a private folder
    fs::permissions(folder.parent_path(), fs::perms::owner_all, ec);
    return WriteFile(folder / kPathFile, path);
}

bool clLocalHistoryStore::Add(const std::string& path, Kind kind, int64_t now_ms)
{
    const fs::path source = ToPath(path);
    std::error_code ec;
    if (!fs::is_regular_file(source, ec)) {
        return false;
    }
    const auto size = fs::file_size(source, ec);
    if (ec || size > m_limits.max_file_size) {
        return false;
    }
    const auto content = ReadFile(source);
    return content && AddText(path, *content, kind, now_ms);
}

bool clLocalHistoryStore::AddText(const std::string& path, const std::string& content, Kind kind, int64_t now_ms)
{
    const fs::path source = ToPath(path);
    std::error_code ec;
    if (content.size() > m_limits.max_file_size) {
        return false;
    }

    const fs::path folder = GetFolder(path);
    if (!PrepareFolder(folder, path)) {
        return false;
    }
    auto versions = ReadFolder(folder);
    if (!versions.empty()) {
        if (versions.front().size == content.size() && ReadFile(versions.front().file) == content) {
            return false;
        }
        // Keep the order if the clock went back, or if 2 versions have the same time
        now_ms = std::max(now_ms, versions.front().time_ms + 1);
    }

    std::string name = std::to_string(now_ms);
    name += '-';
    name += kind == Kind::kBeforeSave ? kBeforeSave : kind == Kind::kUnsaved ? kUnsaved : kSaved;
    name += '-';
    name += ShortenName(ToUTF8(source.filename()));
    const fs::path target = folder / ToPath(name);
    if (!WriteFile(target, content)) {
        return false;
    }
    // Keep the permissions, for example of a script. We must be able to delete the copy later
    const auto status = fs::status(source, ec);
    if (!ec) {
        fs::permissions(target, status.permissions() | fs::perms::owner_read | fs::perms::owner_write, ec);
    }

    // `versions` does not have the new version
    for (size_t i = 0; i < versions.size(); ++i) {
        if (i + 1 >= m_limits.max_versions_per_file || now_ms - versions[i].time_ms > m_limits.max_age_ms) {
            fs::remove(versions[i].file, ec);
        }
    }
    return true;
}

std::vector<clLocalHistoryStore::Version> clLocalHistoryStore::GetVersions(const std::string& path) const
{
    const fs::path folder = GetFolder(path);
    if (ReadPath(folder) != path) {
        return {};
    }
    return ReadFolder(folder);
}

std::vector<clLocalHistoryStore::File> clLocalHistoryStore::GetFiles() const
{
    std::vector<File> files;
    for (const auto& folder : ListFolder(m_root)) {
        File file{ReadPath(folder)};
        if (file.path.empty()) {
            continue;
        }
        const auto versions = ReadFolder(folder);
        if (!versions.empty()) {
            file.time_ms = versions.front().time_ms;
            files.push_back(std::move(file));
        }
    }
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.time_ms > b.time_ms; });
    return files;
}

void clLocalHistoryStore::Rename(const std::string& from, const std::string& to)
{
    if (from == to) {
        return;
    }
    const auto versions = GetVersions(from);
    const fs::path target = GetFolder(to);
    if (versions.empty() || !PrepareFolder(target, to)) {
        return;
    }
    std::error_code ec;
    for (const auto& version : versions) {
        fs::rename(version.file, target / version.file.filename(), ec);
    }
    if (GetVersions(from).empty()) {
        fs::remove_all(GetFolder(from), ec);
    }
}

void clLocalHistoryStore::RenameFolder(const std::string& from, const std::string& to)
{
    const auto is_separator = [](char ch) {
        return ch == '/' || ch == static_cast<char>(fs::path::preferred_separator);
    };
    if (from.empty() || from == to) {
        return;
    }
    for (const auto& file : GetFiles()) {
        if (file.path.length() > from.length() && file.path.compare(0, from.length(), from) == 0 &&
            is_separator(file.path[from.length()])) {
            Rename(file.path, to + file.path.substr(from.length()));
        }
    }
}

bool clLocalHistoryStore::RestoreFile(const Version& version, const std::string& path)
{
    const fs::path target = ToPath(path);
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    return fs::copy_file(version.file, target, fs::copy_options::none, ec) && !ec;
}

void clLocalHistoryStore::Prune(int64_t now_ms)
{
    std::vector<Version> all;
    std::error_code ec;
    for (const auto& folder : ListFolder(m_root)) {
        if (!fs::exists(folder / kPathFile, ec)) {
            continue; // not ours
        }
        for (auto& version : ReadFolder(folder)) {
            if (now_ms - version.time_ms > m_limits.max_age_ms) {
                fs::remove(version.file, ec);
            } else {
                all.push_back(std::move(version));
            }
        }
    }

    std::sort(all.begin(), all.end(), [](const Version& a, const Version& b) { return a.time_ms > b.time_ms; });
    uintmax_t total = 0;
    for (const auto& version : all) {
        total += version.size;
        if (total > m_limits.max_total_size) {
            fs::remove(version.file, ec);
        }
    }

    for (const auto& folder : ListFolder(m_root)) {
        if (fs::exists(folder / kPathFile, ec) && ReadFolder(folder).empty()) {
            fs::remove_all(folder, ec);
        }
    }
}
