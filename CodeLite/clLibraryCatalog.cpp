#include "clLibraryCatalog.hpp"

#include <algorithm>
#include <assistant/common/json.hpp>
#include <cctype>
#include <fstream>
#include <optional>
#include <regex>

namespace
{
/// The sentences of a note that do not speak about Ubuntu or its package manager
std::string WithoutUbuntuAdvice(const std::string& note)
{
    static const std::regex advice{"sudo |\\bapt\\b|\\bApt\\b|Ubuntu|\\.deb\\b|lib[a-z0-9.+-]*-dev\\b"};
    std::string result;
    size_t start = 0;
    while (start < note.size()) {
        // A sentence ends with ". " before a capital letter or a number. "e.g. this" stays in one piece
        size_t end = start;
        while ((end = note.find(". ", end)) != std::string::npos && end + 2 < note.size() &&
               !std::isupper(static_cast<unsigned char>(note[end + 2])) &&
               !std::isdigit(static_cast<unsigned char>(note[end + 2]))) {
            end += 2;
        }
        end = end == std::string::npos ? note.size() : end + 1;
        const std::string sentence = note.substr(start, end - start);
        if (!std::regex_search(sentence, advice)) {
            result += (result.empty() ? "" : " ") + sentence;
        }
        start = end + 1;
    }
    return result;
}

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

/// The switches go into xmake.lua: a name, and on, off or a list of simple words
bool IsConfig(const std::string& name, const std::string& value)
{
    const auto is_good = [](unsigned char c) { return std::islower(c) || std::isdigit(c) || c == '_'; };
    return !name.empty() && std::ranges::all_of(name, is_good) && !value.empty() &&
           std::ranges::all_of(value, [&](unsigned char c) { return is_good(c) || c == ',' || c == '-' || c == '.'; });
}

/// nullopt: there is a mistake in it
std::optional<clCppLibrary::Configs> GetConfigs(const nlohmann::json& item)
{
    clCppLibrary::Configs configs;
    auto iter = item.find("configs");
    if (iter == item.end() || iter->is_null()) {
        return configs;
    }
    if (!iter->is_object()) {
        return std::nullopt;
    }
    for (const auto& [name, value] : iter->items()) {
        if (value.is_boolean() && IsConfig(name, "true")) {
            configs[name] = value.get<bool>();
        } else if (value.is_string() && IsConfig(name, value.get<std::string>())) {
            configs[name] = value.get<std::string>();
        } else {
            return std::nullopt;
        }
    }
    return configs;
}

/// The name of a folder or a path in it. Never above it, and never a hidden one
bool IsSafePath(const std::string& path)
{
    return !path.empty() && path.find("//") == std::string::npos && path.back() != '/' && path[0] != '/' &&
           path[0] != '.' && path.find("/.") == std::string::npos && path[0] != '-' &&
           std::ranges::all_of(path, [](unsigned char c) {
               return std::isalnum(c) || std::string_view{"-_.+/"}.find(static_cast<char>(c)) != std::string_view::npos;
           });
}

void AddMissing(std::vector<std::string>& list, const std::vector<std::string>& more)
{
    for (const auto& item : more) {
        if (std::ranges::find(list, item) == list.end()) {
            list.push_back(item);
        }
    }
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
    if (!copy.empty()) {
        return Source::kCopy;
    }
    if (package.empty() || system_copy || package.starts_with("apt::") || package.starts_with("pkgconfig::")) {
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
        if (system == "msys2") {
            tools = {"mingw-w64-ucrt-x86_64-git", "curl", "zip", "unzip", "tar", "mingw-w64-ucrt-x86_64-pkgconf"};
        }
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

clCppLibrary clCppLibrary::WithParts(const std::vector<size_t>& chosen) const
{
    clCppLibrary result = *this;
    for (size_t index : chosen) {
        if (index >= parts.size()) {
            continue;
        }
        const Part& part = parts[index];
        for (const auto& [name, value] : part.configs) {
            auto& now = result.configs[name];
            const auto* more = std::get_if<std::string>(&value);
            const auto* old = std::get_if<std::string>(&now);
            // Lists are joined: "s3" and "sqs" give "s3,sqs"
            now = more && old && !old->empty() ? *old + "," + *more : value;
        }
        AddMissing(result.target_lines, part.target_lines);
        AddMissing(result.part_lines, part.target_lines);
        AddMissing(result.system_packages, part.system_packages);
        AddMissing(result.needs, part.needs);
    }
    return result;
}

std::vector<size_t> clCppLibrary::GetFirstParts(const std::string& header) const
{
    std::vector<size_t> with_header;
    std::vector<size_t> normal;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!header.empty() && std::ranges::find(parts[i].headers, header) != parts[i].headers.end()) {
            with_header.push_back(i);
        }
        if (parts[i].is_default) {
            normal.push_back(i);
        }
    }
    return with_header.empty() ? normal : with_header;
}

std::string clLibraryCatalog::Load(const std::filesystem::path& folder, const std::filesystem::path& user_file)
{
    m_libraries.clear();
    m_sizes.clear();
    m_copies.clear();

    std::string error = LoadCopies(folder / "copied-files.json");
    if (error.empty()) {
        error = LoadLibraries(folder / "cpp-libraries.json");
    }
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
    const bool is_linux = system == "apt" || system == "rpm" || system == "pacman";
    if (!is_linux && system != "msys2") {
        return;
    }
    std::ifstream file{folder / "system-packages.json"};
    const auto table = nlohmann::json::parse(file, nullptr, false);
    const auto find = [&](const std::string& package) {
        const auto item = table.is_object() ? table.find(package) : table.end();
        return item != table.end() && item->is_object() ? *item : nlohmann::json::object();
    };

    // Change the names of Ubuntu into the ones of this system. Those that nobody knows are added to `unknown`
    const auto translate = [&](std::vector<std::string>& list, std::string& unknown) {
        std::vector<std::string> packages;
        for (const auto& package : list) {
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
        list = std::move(packages);
    };

    // Some libraries are taken ready from the system or from MSYS2 instead of being built. On Windows others do not
    // work
    std::ifstream own_file{folder / (is_linux ? "linux-libraries.json" : "windows-libraries.json")};
    const nlohmann::json own = nlohmann::json::parse(own_file, nullptr, false);
    const auto find_own = [&own](const char* list, const std::string& name) -> const nlohmann::json* {
        if (!own.is_object() || !own.contains(list) || !own[list].is_object()) {
            return nullptr;
        }
        const auto item = own[list].find(name);
        return item == own[list].end() ? nullptr : &*item;
    };
    const auto take_ready = [](clCppLibrary& library, const nlohmann::json& ready) {
        library.package = GetString(ready, "package");
        library.system_packages = GetStrings(ready, "install");
        library.links = GetStrings(ready, "links");
        library.target_lines = GetStrings(ready, "target_lines");
        library.root_lines.clear();
        library.configs.clear();
        library.parts.clear();
        library.needs.clear();
        library.copy.clear();
        library.system_copy = !library.package.empty();
    };

    for (auto& library : m_libraries) {
        const auto* ready = find_own("ready", library.name);
        if (ready && ready->is_object()) {
            const auto on = GetStrings(*ready, "on");
            if (is_linux && std::ranges::find(on, system) == on.end()) {
                ready = nullptr;
            } else {
                take_ready(library, *ready);
                if (is_linux && ready->contains("note")) {
                    library.note = GetString(*ready, "note");
                }
            }
        }
        if (system == "apt") {
            continue; // the names are the ones of Ubuntu
        }
        library.system = system;
        if (ready && !is_linux) {
            continue;
        }
        if (const auto* reason = find_own("unavailable", library.name); reason && reason->is_string()) {
            library.install = clCppLibrary::Install::kByHand;
            library.note = "CodeLite can not install it on Windows. " + reason->get<std::string>() +
                           (library.note.empty() ? "" : " " + library.note);
            continue;
        }
        for (auto& part : library.parts) {
            std::string unknown;
            translate(part.system_packages, unknown);
            if (!unknown.empty()) {
                library.note += (library.note.empty() ? "" : " ") + std::string("The part \"") + part.name +
                                "\" also needs what Ubuntu calls " + unknown +
                                ": install it with your package manager.";
            }
        }
        std::string unknown;
        translate(library.system_packages, unknown);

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

    // The notes were written for Ubuntu. On Windows, advice such as "sudo apt install" only confuses
    if (system == "msys2") {
        for (auto& library : m_libraries) {
            library.note = WithoutUbuntuAdvice(library.note);
        }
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

        library.target_lines = GetStrings(item, "target_lines");
        library.root_lines = GetStrings(item, "root_lines");
        library.needs = GetStrings(item, "needs");
        library.copy = GetString(item, "copy");
        auto configs = GetConfigs(item);
        bool is_good = configs.has_value();
        library.configs = configs.value_or(clCppLibrary::Configs{});
        if (auto parts = item.find("parts"); parts != item.end() && parts->is_array()) {
            for (const auto& entry : *parts) {
                configs = entry.is_object() ? GetConfigs(entry) : std::nullopt;
                if (!configs) {
                    is_good = false;
                    continue;
                }
                clCppLibrary::Part part;
                part.name = GetString(entry, "name");
                part.headers = GetStrings(entry, "headers");
                part.is_default = GetBool(entry, "default");
                part.configs = std::move(*configs);
                part.target_lines = GetStrings(entry, "target_lines");
                part.system_packages = GetStrings(entry, "system_packages");
                part.needs = GetStrings(entry, "needs");
                is_good = is_good && !part.name.empty() && std::ranges::all_of(part.system_packages, IsPackageName);
                library.parts.push_back(std::move(part));
            }
        }

        const std::string install = GetString(item, "install");
        if (install == "auto") {
            library.install = clCppLibrary::Install::kAuto;
            // Without a package there must be something else that changes the project
            const bool has_work = !library.package.empty() || !library.copy.empty() || !library.target_lines.empty();
            if (!is_good || !has_work || (!library.package.empty() && !IsPackageName(library.package)) ||
                (!library.copy.empty() && !m_copies.contains(library.copy)) ||
                !std::ranges::all_of(library.system_packages, IsPackageName) ||
                !std::ranges::all_of(library.links, IsPackageName)) {
                error = path.string() + ": " + library.name + " has a mistake in its package, parts or files";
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

std::string clLibraryCatalog::LoadCopies(const std::filesystem::path& path)
{
    std::ifstream file{path};
    const auto list = nlohmann::json::parse(file, nullptr, false);
    if (!list.is_object()) {
        return "Could not read " + path.string();
    }
    for (const auto& [name, item] : list.items()) {
        Copy copy;
        const std::string url = GetString(item, "url");
        copy.from = GetString(item, "from");
        bool is_good = IsSafePath(name) && name.find('/') == std::string::npos && url.starts_with("https://");
        double bytes = 0;
        // Each one is [the path on the server, the path in the folder, sha256, size]
        for (const auto& entry : item.value("files", nlohmann::json::array())) {
            if (!entry.is_array() || entry.size() != 4 || !entry[0].is_string() || !entry[1].is_string() ||
                !entry[2].is_string() || !entry[3].is_number() || !IsSafePath(entry[1].get<std::string>())) {
                is_good = false;
                break;
            }
            copy.files.push_back(
                {url + entry[0].get<std::string>(), entry[1].get<std::string>(), entry[2].get<std::string>()});
            bytes += entry[3].get<double>();
        }
        if (!is_good || copy.files.empty()) {
            return path.string() + ": " + name + " has a mistake";
        }
        copy.mb = bytes / (1000 * 1000);
        m_copies.emplace(name, std::move(copy));
    }
    return {};
}

const clLibraryCatalog::Copy* clLibraryCatalog::GetCopy(const clCppLibrary& library) const
{
    auto iter = library.copy.empty() ? m_copies.end() : m_copies.find(library.copy);
    return iter == m_copies.end() ? nullptr : &iter->second;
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

    if (const Copy* copy = GetCopy(library)) {
        result.push_back({library.copy, copy->from, copy->mb, false});
    }

    auto add = [&](const std::string& name) {
        if (std::ranges::find(result, name, &Download::package) != result.end()) {
            return;
        }
        Download download{name};
        if (auto iter = m_sizes.find(name); iter != m_sizes.end()) {
            download.mb = iter->second.mb;
            download.from = iter->second.from;
            download.tool = iter->second.tool;
        }
        result.push_back(std::move(download));
    };
    auto add_with_needs = [&](const std::string& package) {
        add(package);
        if (auto iter = m_sizes.find(package); iter != m_sizes.end()) {
            for (const auto& name : iter->second.needs) {
                // Size 0: it comes from the system
                if (auto need = m_sizes.find(name); need == m_sizes.end() || need->second.mb != 0) {
                    add(name);
                }
            }
        }
    };
    if (!library.package.empty()) {
        // A package that is new in the list has no size yet
        add_with_needs(library.package.substr(0, library.package.find('[')));
    }
    for (const auto& name : library.needs) {
        add_with_needs(name);
    }
    return result;
}
