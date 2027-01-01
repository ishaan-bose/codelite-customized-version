#include "Rules.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string_view>

#ifdef _WIN32
#include "windows/WinUtil.hpp"

#include <cwctype>
#endif

namespace AgentRules
{
namespace
{
// Folders in the home folder that hold logins, or programs and settings that run by themselves. They, the folders
// inside them, and the folders that contain them can not be shared for writing.
constexpr std::array<std::string_view, 22> kPrivateFolders = {
    "AppData", // Windows: the settings and programs of all tools
    ".ssh",    ".gnupg",          ".aws",     ".azure",  ".kube",     ".docker", ".codelite",
    ".pki",    ".password-store", ".mozilla", ".config", ".local",    ".cache",  "snap",
    ".var",    ".thunderbird",    ".claude",  ".codex",  ".opencode", ".gnome",  "bin",
};

// These can not be shared at all, also not read-only
constexpr std::array<std::string_view, 22> kSecretFolders = {
    // Windows: saved logins of CodeLite, of Windows and of browsers
    "AppData/Roaming/codelite",
    "AppData/Roaming/CodeLiteFork-PLACEHOLDER", // CL_WIN_PRODUCT_NAME in CMakeLists.txt
    "AppData/Roaming/Microsoft",
    "AppData/Roaming/Mozilla",
    "AppData/Roaming/GitHub CLI",
    "AppData/Roaming/gcloud",
    "AppData/Local/Microsoft",
    "AppData/Local/Google",
    ".ssh",
    ".gnupg",
    ".aws",
    ".azure",
    ".kube",
    ".docker",
    ".codelite",
    ".pki",
    ".mozilla",
    ".thunderbird",
    ".claude",
    ".password-store",
    ".codex",
    ".config",
};

// Files with saved logins, in any folder that is shared
constexpr std::array<std::string_view, 9> kSecretFiles = {
    ".git-credentials",
    ".netrc",
    ".npmrc",
    ".pypirc",
    "credentials",
    "credentials.toml",
    ".credentials.json",
    ".pgpass",
    ".my.cnf",
};

// The folders of the system. A permitted folder can not be one of them, nor inside
constexpr std::array<std::string_view, 12> kSystemFolders = {
    "/usr",
    "/etc",
    "/bin",
    "/sbin",
    "/lib",
    "/lib64",
    "/boot",
    "/dev",
    "/proc",
    "/sys",
    "/run",
    "/var",
};

bool IsRoot(const fs::path& path) { return path == path.root_path(); }

/// The real path, with all links resolved. Empty: it does not exist
fs::path Canonical(const fs::path& path, std::error_code& ec)
{
#ifdef _WIN32
    if (const auto real = WinUtil::RealPath(path)) {
        ec.clear();
        return *real;
    }
    ec = std::make_error_code(std::errc::no_such_file_or_directory);
    return {};
#else
    return fs::canonical(path, ec);
#endif
}

bool SamePart(const fs::path& a, const fs::path& b)
{
#ifdef _WIN32
    // Windows does not tell "Users" and "users" apart
    return std::ranges::equal(a.native(), b.native(), [](wchar_t x, wchar_t y) { return towlower(x) == towlower(y); });
#else
    return a == b;
#endif
}

#ifdef _WIN32
/// Is `real` a folder of Windows, of the installed programs or a network share?
bool IsSystemPath(const fs::path& real)
{
    if (real.native().rfind(L"\\\\", 0) == 0) {
        return true; // a network share: other people can change it
    }
    for (const wchar_t* name : {L"SystemRoot", L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramData"}) {
        if (const wchar_t* value = _wgetenv(name); value != nullptr && IsInside(real, fs::path(value))) {
            return true;
        }
    }
    return false;
}
#endif
} // namespace

bool IsInside(const fs::path& path, const fs::path& folder)
{
    auto p = path.begin();
    for (const auto& part : folder) {
        if (part.empty()) { // a slash at the end
            continue;
        }
        if (p == path.end() || !SamePart(*p, part)) {
            return false;
        }
        ++p;
    }
    return true;
}

std::optional<fs::path> CheckFolder(const std::string& path, const fs::path& home, Share share, std::string& why)
{
    std::error_code ec;
#ifdef _WIN32
    const fs::path given(WinUtil::Wide(path));
    const bool isFull = given.is_absolute();
#else
    const fs::path given(path);
    const bool isFull = !path.empty() && path[0] == '/';
#endif
    if (!isFull || path.find('\0') != std::string::npos) {
        why = "The folder needs a full path";
        return std::nullopt;
    }
    const fs::path real = Canonical(given, ec);
    if (ec) {
        why = "The folder does not exist";
        return std::nullopt;
    }
    const bool isFolder = fs::is_directory(real, ec);
    if (!isFolder && (share == Share::kWritable || !fs::is_regular_file(real, ec))) {
        why = "This is not a folder";
        return std::nullopt;
    }
    const fs::path realHome = Canonical(home, ec);
    if (ec || realHome.empty() || IsRoot(realHome)) {
        why = "The home folder was not found";
        return std::nullopt;
    }
    if (IsRoot(real) || IsInside(realHome, real)) {
        why = "This would share the whole home folder. Choose the folder of the project";
        return std::nullopt;
    }

    const auto inOrAround = [&](std::string_view name) {
        const fs::path folder = fs::weakly_canonical(realHome / name, ec);
        return IsInside(real, folder) || IsInside(folder, real) || IsInside(real, realHome / name);
    };
    if (share == Share::kReadOnly) {
#ifdef _WIN32
        // winget puts the programs that it installs here. These are programs, not logins
        const fs::path winget = realHome / "AppData/Local/Microsoft/WinGet/Packages";
        const bool is_program = IsInside(real, winget) && !IsInside(winget, real);
#else
        const bool is_program = false;
#endif
        for (const auto name : kSecretFolders) {
            if (!is_program && inOrAround(name)) {
                why = "This folder can hold passwords or keys";
                return std::nullopt;
            }
        }
#ifdef _WIN32
        if (real.native().rfind(L"\\\\", 0) == 0) {
            why = "This is a folder on the network";
            return std::nullopt;
        }
#endif
        for (const auto name : {"/proc", "/sys", "/dev", "/run", "/boot"}) {
            if (IsInside(real, name)) {
                why = "This is a folder of the system";
                return std::nullopt;
            }
        }
        return real;
    }

    for (const auto name : kPrivateFolders) {
        if (inOrAround(name)) {
            why = "This folder holds logins, settings or programs of other tools";
            return std::nullopt;
        }
    }
    for (const auto name : kSystemFolders) {
        if (IsInside(real, name)) {
            why = "This is a folder of the system";
            return std::nullopt;
        }
    }
#ifdef _WIN32
    if (IsSystemPath(real)) {
        why = "This is a folder of the system or on the network";
        return std::nullopt;
    }
    // Other people's home folders
    if (IsInside(real, realHome.parent_path()) && !IsInside(real, realHome)) {
        why = "This folder belongs to other users";
        return std::nullopt;
    }
    // A project can be directly on the drive, for example C:\myproject. A drive as a whole was refused above
    if (IsInside(realHome.parent_path(), real)) {
#else
    // /home, /tmp, /mnt ... and other people's home folders
    if (real.parent_path() == real.root_path()) {
#endif
        why = "This folder is too wide. Choose the folder of the project";
        return std::nullopt;
    }
    return real;
}

std::vector<fs::path> FindSecretFiles(const fs::path& folder, const fs::path& home)
{
    // Only the first levels are searched: this is for the saved logins of tools, not for the user's own files
    std::vector<fs::path> result;
    std::error_code ec;
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    size_t count = 0;
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (++count > 20000) {
            break;
        }
        if (it.depth() >= 1) {
            it.disable_recursion_pending();
        }
        const auto u8name = it->path().filename().u8string();
        const std::string name(u8name.begin(), u8name.end());
        if (std::find(kSecretFiles.begin(), kSecretFiles.end(), name) != kSecretFiles.end() &&
            it->is_regular_file(ec)) {
            result.push_back(it->path());
        }
        ec.clear();
    }
    (void)home;
    return result;
}

std::vector<fs::path> FindGitFolders(const fs::path& folder, size_t maxEntries, bool& complete)
{
    std::vector<fs::path> result;
    std::error_code ec;
    complete = true;
    size_t count = 0;
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (++count > maxEntries) {
            complete = false;
            break;
        }
        const auto name = it->path().filename();
        if (name == ".git") {
            result.push_back(it->path());
            it.disable_recursion_pending();
        } else if (name == "node_modules") {
            it.disable_recursion_pending();
        }
    }
    return result;
}

std::optional<fs::path> ResolveInside(const std::string& path, const std::vector<fs::path>& folders)
{
    if (path.empty() || folders.empty() || path.find('\0') != std::string::npos) {
        return std::nullopt;
    }
    std::error_code ec;
#ifdef _WIN32
    const fs::path given(WinUtil::Wide(path));
    const bool isFull = given.is_absolute();
#else
    const fs::path given(path);
    const bool isFull = path[0] == '/';
#endif
    const fs::path full = isFull ? given : folders.front() / given;
    const fs::path real = Canonical(full, ec);
    if (ec) {
        return std::nullopt;
    }
    for (const auto& folder : folders) {
        if (IsInside(real, folder)) {
            return real;
        }
    }
    return std::nullopt;
}

bool IsHostName(const std::string& host)
{
    if (host.empty() || host.size() > 253 || host.find('.') == std::string::npos || host.front() == '.' ||
        host.back() == '.' || host.find("..") != std::string::npos) {
        return false;
    }
    bool letterInLastPart = false;
    for (size_t i = 0; i < host.size(); ++i) {
        const unsigned char c = host[i];
        if (c == '.') {
            letterInLastPart = false;
        } else if (std::isalpha(c)) {
            letterInLastPart = true;
        } else if (!std::isdigit(c) && c != '-') {
            return false;
        }
    }
    // "10.0.0.1", and forms such as "0x7f.1" that some programs read as a number
    return letterInLastPart && host.rfind("0x", 0) != 0;
}

std::string MakeVisible(const std::string& text, bool keepNewLines)
{
    std::string out;
    out.reserve(text.size());
    const auto code = [&out](const char* format, unsigned value) {
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), format, value);
        out += buffer;
    };
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = text[i];
        if (c < 0x80) {
            if (c == '\n' && keepNewLines) {
                out += '\n';
            } else if (c < 0x20 || c == 0x7f) {
                code("\\x%02x", c);
            } else {
                out += static_cast<char>(c);
            }
            ++i;
            continue;
        }
        const int length = (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
        uint32_t value = length == 2 ? c & 0x1f : length == 3 ? c & 0x0f : c & 0x07;
        bool ok = length != 0 && i + length <= text.size();
        for (int k = 1; ok && k < length; ++k) {
            const unsigned char next = text[i + k];
            ok = (next & 0xc0) == 0x80;
            value = (value << 6) | (next & 0x3f);
        }
        if (!ok) {
            code("\\x%02x", c);
            ++i;
            continue;
        }
        const bool misleading = value < 0xa0 || value == 0xa0 || value == 0xad || value == 0x034f || value == 0x061c ||
                                value == 0x115f || value == 0x1160 || value == 0x17b4 || value == 0x17b5 ||
                                (value >= 0x180b && value <= 0x180f) || (value >= 0x2000 && value <= 0x200f) ||
                                (value >= 0x2028 && value <= 0x202f) || (value >= 0x205f && value <= 0x206f) ||
                                value == 0x3000 || value == 0x3164 || (value >= 0xfe00 && value <= 0xfe0f) ||
                                value == 0xfeff || value == 0xffa0 || (value >= 0xfff0 && value <= 0xfffb) ||
                                value >= 0xe0000 || (value >= 0xd800 && value <= 0xf8ff);
        if (misleading) {
            code("<U+%04X>", value);
        } else {
            out.append(text, i, length);
        }
        i += length;
    }
    return out;
}
} // namespace AgentRules
