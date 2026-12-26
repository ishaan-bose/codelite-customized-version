#include "clLibraryCatalog.hpp"

#include <algorithm>
#include <assistant/common/json.hpp>
#include <cctype>
#include <fstream>

namespace
{
std::string ToLower(std::string text)
{
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::vector<std::string> SplitWords(const std::string& text)
{
    std::vector<std::string> words;
    std::string word;
    for (char c : text + " ") {
        if (c != ' ' && c != '\t') {
            word += c;
        } else if (!word.empty()) {
            words.push_back(std::move(word));
            word.clear();
        }
    }
    return words;
}

/// A missing or null value gives the default one. The list is edited by hand
std::string GetString(const nlohmann::json& item, const char* key)
{
    auto iter = item.find(key);
    return iter != item.end() && iter->is_string() ? iter->get<std::string>() : std::string{};
}

bool GetBool(const nlohmann::json& item, const char* key)
{
    auto iter = item.find(key);
    return iter != item.end() && iter->is_boolean() && iter->get<bool>();
}

std::vector<std::string> GetStrings(const nlohmann::json& item, const char* key)
{
    std::vector<std::string> result;
    auto iter = item.find(key);
    if (iter != item.end() && iter->is_array()) {
        for (const auto& value : *iter) {
            if (value.is_string()) {
                result.push_back(value.get<std::string>());
            }
        }
    }
    return result;
}

/// The package names go into xmake.lua and into a command for the terminal
bool IsPackageName(const std::string& name)
{
    return !name.empty() && name[0] != '-' && std::ranges::all_of(name, [](unsigned char c) {
        return std::isalnum(c) || std::string_view{"-_.+:/[],"}.find(static_cast<char>(c)) != std::string_view::npos;
    });
}

/// Is it a word of its own in this text? For example "json" in "nlohmann/json"
bool HasWholeWord(const std::string& text, const std::string& word)
{
    auto is_letter = [&](size_t pos) {
        return pos < text.size() && std::isalnum(static_cast<unsigned char>(text[pos]));
    };
    for (size_t pos = text.find(word); pos != std::string::npos; pos = text.find(word, pos + 1)) {
        if ((pos == 0 || !is_letter(pos - 1)) && !is_letter(pos + word.size())) {
            return true;
        }
    }
    return false;
}

/// How well one word fits. 0: not at all
int GetScore(const clCppLibrary& library, const std::string& word)
{
    const std::string name = ToLower(library.name);
    const std::string alias = ToLower(library.GetAlias());
    if (name == word || alias == word) {
        return 100;
    }
    if (HasWholeWord(name, word)) {
        return 80;
    }
    if (name.starts_with(word) || alias.starts_with(word)) {
        return 60;
    }
    if (name.find(word) != std::string::npos || alias.find(word) != std::string::npos) {
        return 40;
    }
    for (const auto& header : library.headers) {
        if (ToLower(header).find(word) != std::string::npos) {
            return 30;
        }
    }
    if (ToLower(library.category).find(word) != std::string::npos) {
        return 20;
    }
    return ToLower(library.description).find(word) != std::string::npos ? 15 : 0;
}

int GetInstallOrder(const clCppLibrary* library) { return library->install == clCppLibrary::Install::kByHand ? 1 : 0; }
} // namespace

clCppLibrary::Source clCppLibrary::GetSource() const
{
    if (package.starts_with("vcpkg::")) {
        return Source::kVcpkg;
    }
    if (system_copy || package.starts_with("apt::") || package.starts_with("pkgconfig::")) {
        return Source::kSystem;
    }
    return Source::kXmake;
}

std::vector<std::string> clCppLibrary::GetSystemPackages() const
{
    std::vector<std::string> packages = system_packages;
    if (GetSource() == Source::kVcpkg) {
        // A new Ubuntu has no curl, and vcpkg stops without these
        std::vector<std::string> tools{"git", "curl", "zip", "unzip", "tar"};
        tools.push_back(system == "rpm" ? "/usr/bin/pkg-config" : system == "pacman" ? "pkgconf" : "pkg-config");
        for (const auto& tool : tools) {
            if (std::ranges::find(packages, tool) == packages.end()) {
                packages.push_back(tool);
            }
        }
    }
    return packages;
}

std::string clCppLibrary::GetAlias() const
{
    const size_t where = package.rfind("::");
    std::string alias = where == std::string::npos ? package : package.substr(where + 2);
    // vcpkg features, for example "ffmpeg[x264]"
    return alias.substr(0, alias.find('['));
}

std::string clLibraryCatalog::Load(const std::filesystem::path& folder, const std::filesystem::path& user_file)
{
    m_libraries.clear();
    m_sizes.clear();

    std::string error = LoadLibraries(folder / "cpp-libraries.json");
    std::error_code ec;
    if (error.empty() && !user_file.empty() && std::filesystem::exists(user_file, ec)) {
        error = LoadLibraries(user_file);
    }

    // Without this file only the sizes are missing
    std::ifstream file{folder / "download-sizes.json"};
    const auto sizes = nlohmann::json::parse(file, nullptr, false);
    if (sizes.is_object()) {
        for (const auto& [name, item] : sizes.items()) {
            if (!item.is_object()) {
                continue;
            }
            Size size;
            if (auto mb = item.find("mb"); mb != item.end() && mb->is_number()) {
                size.mb = mb->get<double>();
            }
            size.from = GetString(item, "from");
            size.tool = GetBool(item, "tool");
            size.needs = GetStrings(item, "needs");
            m_sizes.emplace(name, std::move(size));
        }
    }
    return error;
}

void clLibraryCatalog::UseSystem(const std::filesystem::path& folder, const std::string& system)
{
    if (system != "rpm" && system != "pacman") {
        return;
    }
    std::ifstream file{folder / "system-packages.json"};
    const auto table = nlohmann::json::parse(file, nullptr, false);
    const auto find = [&](const std::string& package) {
        const auto item = table.is_object() ? table.find(package) : table.end();
        return item != table.end() && item->is_object() ? *item : nlohmann::json::object();
    };

    for (auto& library : m_libraries) {
        library.system = system;
        std::vector<std::string> packages;
        std::string unknown;
        for (const auto& package : library.system_packages) {
            const auto item = find(package);
            std::vector<std::string> names = GetStrings(item, system.c_str());
            if (names.empty() && system == "rpm" && !item.contains("rpm") && item.contains("pkgconfig")) {
                names.push_back("pkgconfig(" + GetString(item, "pkgconfig") + ")");
            }
            if (names.empty() && (!item.contains(system) || item[system].is_null())) {
                unknown += (unknown.empty() ? "" : ", ") + package;
            }
            for (auto& name : names) {
                if (std::ranges::find(packages, name) == packages.end()) {
                    packages.push_back(std::move(name));
                }
            }
        }
        library.system_packages = std::move(packages);

        // Xmake finds these with the name of the .pc file
        bool is_known = true;
        if (library.package.starts_with("apt::")) {
            const std::string pc = GetString(find(library.package.substr(5)), "pkgconfig");
            is_known = !pc.empty() && unknown.empty();
            if (is_known) {
                library.package = "pkgconfig::" + pc;
            } else if (unknown.empty()) {
                unknown = library.package.substr(5);
            }
        } else if (library.GetSource() == clCppLibrary::Source::kSystem) {
            is_known = unknown.empty();
        }
        if (library.install != clCppLibrary::Install::kAuto || unknown.empty()) {
            continue;
        }
        if (!is_known) {
            library.install = clCppLibrary::Install::kByHand;
        }
        library.note = (is_known ? "It also needs what Ubuntu calls " : "Ubuntu calls it ") + unknown +
                       ". CodeLite does not know the name on your system: install it with your package manager." +
                       (library.note.empty() ? "" : " " + library.note);
    }
}

std::string clLibraryCatalog::LoadLibraries(const std::filesystem::path& path)
{
    std::ifstream file{path};
    if (!file) {
        return "Could not open " + path.string();
    }

    nlohmann::json list;
    try {
        list = nlohmann::json::parse(file);
    } catch (const nlohmann::json::exception& e) {
        return path.string() + ": " + e.what();
    }
    if (!list.is_array()) {
        return path.string() + ": this is not a list";
    }

    std::string error;
    for (const auto& item : list) {
        if (!item.is_object() || GetString(item, "name").empty()) {
            error = path.string() + ": an entry has no name";
            continue;
        }
        clCppLibrary library;
        library.name = GetString(item, "name");
        library.description = GetString(item, "description");
        library.category = GetString(item, "category");
        library.headers = GetStrings(item, "headers");
        library.header_dirs = GetStrings(item, "header_dirs");
        library.package = GetString(item, "package");
        library.system_packages = GetStrings(item, "system_packages");
        library.system_copy = GetBool(item, "system_copy");
        library.links = GetStrings(item, "links");
        library.note = GetString(item, "note");
        if (auto tier = item.find("tier"); tier != item.end() && tier->is_number_integer()) {
            library.tier = tier->get<int>();
        }
        library.only_for = GetString(item, "only_for");
        library.homepage = GetString(item, "homepage");

        const std::string install = GetString(item, "install");
        if (install == "auto") {
            library.install = clCppLibrary::Install::kAuto;
            if (!IsPackageName(library.package) || !std::ranges::all_of(library.system_packages, IsPackageName) ||
                !std::ranges::all_of(library.links, IsPackageName)) {
                error = path.string() + ": " + library.name + " has a wrong package name";
                continue;
            }
        } else if (install == "none") {
            library.install = clCppLibrary::Install::kNone;
        }

        auto iter = std::ranges::find(m_libraries, library.name, &clCppLibrary::name);
        if (iter != m_libraries.end()) {
            *iter = std::move(library);
        } else {
            m_libraries.push_back(std::move(library));
        }
    }
    return error;
}

std::vector<const clCppLibrary*> clLibraryCatalog::Search(const std::string& text) const
{
    struct Match {
        const clCppLibrary* library = nullptr;
        int score = 0;
    };
    const auto words = SplitWords(ToLower(text));
    std::vector<Match> matches;
    for (const auto& library : m_libraries) {
        Match match{&library, 0};
        const bool fits = std::ranges::all_of(words, [&](const std::string& word) {
            const int score = GetScore(library, word);
            match.score += score;
            return score > 0;
        });
        if (fits) {
            // A famous library goes before a rare one that fits a bit better
            match.score += words.empty() ? 0 : (3 - library.tier) * 8;
            matches.push_back(match);
        }
    }
    std::ranges::stable_sort(matches, [](const Match& a, const Match& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        if (a.library->tier != b.library->tier) {
            return a.library->tier < b.library->tier;
        }
        return ToLower(a.library->name) < ToLower(b.library->name);
    });

    std::vector<const clCppLibrary*> result;
    for (const auto& match : matches) {
        result.push_back(match.library);
    }
    return result;
}

std::vector<const clCppLibrary*> clLibraryCatalog::FindByHeader(const std::string& header) const
{
    std::vector<const clCppLibrary*> result;
    if (header.empty()) {
        return result;
    }
    for (const auto& library : m_libraries) {
        if (std::ranges::find(library.headers, header) != library.headers.end()) {
            result.push_back(&library);
        }
    }
    // Not every header is in the list: use the folder, first the ones that belong to one library only
    auto add_by_folder = [&](const std::vector<std::string> clCppLibrary::*folders) {
        for (const auto& library : m_libraries) {
            if (std::ranges::any_of(library.*folders, [&](const std::string& item) {
                    const size_t slash = item.find('/');
                    return slash != std::string::npos && header.starts_with(item.substr(0, slash + 1));
                })) {
                result.push_back(&library);
            }
        }
    };
    if (result.empty()) {
        add_by_folder(&clCppLibrary::header_dirs);
    }
    if (result.empty()) {
        add_by_folder(&clCppLibrary::headers);
    }
    std::ranges::stable_sort(result, [](const clCppLibrary* a, const clCppLibrary* b) {
        return std::pair{a->tier, GetInstallOrder(a)} < std::pair{b->tier, GetInstallOrder(b)};
    });
    return result;
}

std::vector<clLibraryCatalog::Download> clLibraryCatalog::GetDownloads(const clCppLibrary& library) const
{
    std::vector<Download> result;
    if (library.install != clCppLibrary::Install::kAuto || library.GetSource() == clCppLibrary::Source::kSystem) {
        return result;
    }

    // A package that is new in the list has no size yet
    std::string package = library.package.substr(0, library.package.find('['));
    auto add = [&](const std::string& name) {
        Download download{name};
        if (auto iter = m_sizes.find(name); iter != m_sizes.end()) {
            download.mb = iter->second.mb;
            download.from = iter->second.from;
            download.tool = iter->second.tool;
        }
        result.push_back(std::move(download));
    };
    add(package);
    if (auto iter = m_sizes.find(package); iter != m_sizes.end()) {
        for (const auto& name : iter->second.needs) {
            // Size 0: it comes from the system
            if (auto need = m_sizes.find(name); need == m_sizes.end() || need->second.mb != 0) {
                add(name);
            }
        }
    }
    return result;
}
