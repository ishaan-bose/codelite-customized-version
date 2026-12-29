#include "clCrates.hpp"

#include "cl_standard_paths.h"
#include "fileutils.h"

#include <algorithm>
#include <array>
#include <assistant/common/json.hpp>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/regex.h>

namespace
{
using nlohmann::json;

constexpr const char* kOfficial = "registry+https://github.com/rust-lang/crates.io-index";
constexpr const char* kApi = "https://crates.io/api/v1/crates";
constexpr const char* kDownloadProject = "codelite-download";
constexpr size_t kMaxNameLength = 64;

std::string GetText(const json& object, const char* name)
{
    const auto iter = object.find(name);
    return iter != object.end() && iter->is_string() ? iter->get<std::string>() : std::string();
}

long long GetNumber(const json& object, const char* name)
{
    const auto iter = object.find(name);
    return iter != object.end() && iter->is_number() ? iter->get<long long>() : 0;
}

bool GetBool(const json& object, const char* name, bool value)
{
    const auto iter = object.find(name);
    return iter != object.end() && iter->is_boolean() ? iter->get<bool>() : value;
}

std::vector<std::string> GetList(const json& object, const char* name)
{
    std::vector<std::string> result;
    if (const auto iter = object.find(name); iter != object.end() && iter->is_array()) {
        for (const auto& item : *iter) {
            if (item.is_string()) {
                result.push_back(item.get<std::string>());
            }
        }
    }
    return result;
}

json Parse(const std::string& text) { return json::parse(text, nullptr, false); }

/// Only these texts go into the files that Cargo reads outside of the lock
bool IsPlain(const std::string& text, const char* more)
{
    return std::ranges::all_of(text, [more](unsigned char c) {
        return c < 128 && (std::isalnum(c) || std::string_view(more).find(c) != std::string_view::npos);
    });
}

bool IsValidVersion(const std::string& version) { return !version.empty() && IsPlain(version, ".-+_"); }

/// A text that can not be a web address is not opened
std::string GetLink(const json& object, const char* name)
{
    const std::string link = GetText(object, name);
    return link.starts_with("https://") || link.starts_with("http://") ? link : std::string();
}

void ReadCrate(const json& object, clCrates::Crate& crate)
{
    crate.name = GetText(object, "name");
    crate.description = GetText(object, "description");
    std::ranges::replace(crate.description, '\n', ' ');
    crate.version = GetText(object, "max_stable_version");
    if (crate.version.empty()) {
        crate.version = GetText(object, "newest_version");
    }
    crate.downloads = GetNumber(object, "downloads");
    crate.documentation = GetLink(object, "documentation");
    if (crate.documentation.empty()) {
        crate.documentation = "https://docs.rs/" + crate.name;
    }
    crate.homepage = GetLink(object, "homepage");
    crate.repository = GetLink(object, "repository");
}

/// The text between the quotes of `name = "text"`
std::optional<std::string> ReadLockValue(const std::string& line, const char* name)
{
    const std::string start = std::string(name) + " = \"";
    if (!line.starts_with(start) || !line.ends_with('"') || line.size() <= start.size()) {
        return std::nullopt;
    }
    return line.substr(start.size(), line.size() - start.size() - 1);
}

/// Reads "all(unix, not(target_os = \"macos\"))" from `where` on
bool ReadCondition(const std::string& text, size_t& where, const std::set<std::string>& settings)
{
    const size_t end = text.find_first_of("(),", where);
    const std::string name = text.substr(where, end == std::string::npos ? end : end - where);
    where += name.size();
    if (where >= text.size() || text[where] != '(') {
        return settings.contains(name);
    }
    bool has_true = false;
    bool has_false = false;
    while (where < text.size() && text[where] != ')') {
        ++where; // the ( or a comma
        if (where < text.size() && text[where] != ')') {
            (ReadCondition(text, where, settings) ? has_true : has_false) = true;
        }
    }
    ++where;
    return name == "any" ? has_true : !(name == "not" ? has_true : has_false);
}

/// What the list of crates.io tells about one version. Cargo keeps it in
/// registry/index/index.crates.io-1949cf8c6b5b557f/.cache/se/rd/serde: for each version the number and a JSON text,
/// with zeros between them
json ReadIndex(const std::vector<wxString>& folders, const clCrates::Locked& entry)
{
    std::string name = entry.name;
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
    std::string path = std::to_string(name.size()) + "/";
    if (name.size() > 3) {
        path = name.substr(0, 2) + "/" + name.substr(2, 2) + "/";
    } else if (name.size() == 3) {
        path += name.substr(0, 1) + "/";
    }
    for (const auto& folder : folders) {
        std::ifstream file{
            (folder + "/.cache/" + wxString::FromUTF8(path + name)).ToStdString(wxConvFile), std::ios::binary};
        const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const std::string key = std::string(1, '\0') + entry.version + std::string(1, '\0');
        if (const size_t where = text.find(key); where != std::string::npos) {
            const size_t start = where + key.size();
            return Parse(text.substr(start, text.find('\0', start) - start));
        }
    }
    return {};
}

/// A text for a TOML file. It has no quotes in it, see IsPlain()
std::string Quote(const std::string& text) { return "\"" + text + "\""; }
} // namespace

namespace clCrates
{
std::vector<std::string> Version::GetDefaultFeatures() const
{
    const auto iter = features.find("default");
    std::vector<std::string> result;
    if (iter != features.end()) {
        std::ranges::copy_if(iter->second, std::back_inserter(result), [](const std::string& name) {
            return name.find_first_of(":/") == std::string::npos;
        });
    }
    return result;
}

std::vector<std::string> Version::GetOtherFeatures(bool with_default) const
{
    const auto defaults = GetDefaultFeatures();
    std::vector<std::string> result;
    for (const auto& [name, _] : features) {
        // By custom, the ones with "_" at the start are not for users
        if (name != "default" && !name.starts_with('_') &&
            (!with_default || std::ranges::find(defaults, name) == defaults.end())) {
            result.push_back(name);
        }
    }
    return result;
}

bool IsValidName(const std::string& name)
{
    return !name.empty() && name.size() <= kMaxNameLength && std::isalpha(static_cast<unsigned char>(name[0])) &&
           IsPlain(name, "-_");
}

int CompareVersions(const std::string& a, const std::string& b)
{
    const auto read = [](const std::string& text) {
        std::array<long, 3> numbers{};
        std::istringstream in{text};
        for (long& number : numbers) {
            in >> number;
            if (!in || in.get() != '.') {
                break;
            }
        }
        return numbers;
    };
    const auto first = read(a);
    const auto second = read(b);
    return first < second ? -1 : (first == second ? 0 : 1);
}

std::string GetSearchAddress(const std::string& text)
{
    if (text.empty()) {
        return std::string(kApi) + "?sort=recent-downloads&per_page=50";
    }
    std::string query;
    for (const unsigned char c : text) {
        if (c < 128 && std::isalnum(c)) {
            query += static_cast<char>(c);
        } else {
            constexpr const char* kDigits = "0123456789ABCDEF";
            query += '%';
            query += kDigits[c / 16];
            query += kDigits[c % 16];
        }
    }
    return std::string(kApi) + "?per_page=50&q=" + query;
}

std::string GetCrateAddress(const std::string& name) { return std::string(kApi) + "/" + name; }

std::optional<std::vector<Crate>> ParseSearch(const std::string& text)
{
    const json root = Parse(text);
    if (!root.is_object() || !root.contains("crates") || !root["crates"].is_array()) {
        return std::nullopt;
    }
    std::vector<Crate> crates;
    for (const auto& item : root["crates"]) {
        if (!item.is_object()) {
            continue;
        }
        Crate crate;
        ReadCrate(item, crate);
        if (IsValidName(crate.name)) {
            // The one with exactly this name first
            crates.insert(GetBool(item, "exact_match", false) ? crates.begin() : crates.end(), std::move(crate));
        }
    }
    return crates;
}

std::optional<Crate> ParseCrate(const std::string& text)
{
    const json root = Parse(text);
    if (!root.is_object() || !root.contains("crate") || !root["crate"].is_object()) {
        return std::nullopt;
    }
    Crate crate;
    ReadCrate(root["crate"], crate);
    if (!IsValidName(crate.name) || !root.contains("versions") || !root["versions"].is_array()) {
        return std::nullopt;
    }
    for (const auto& item : root["versions"]) {
        if (!item.is_object() || !IsValidVersion(GetText(item, "num"))) {
            continue;
        }
        Version version;
        version.number = GetText(item, "num");
        version.date = GetText(item, "created_at").substr(0, 10);
        version.license = GetText(item, "license");
        version.rust = GetText(item, "rust_version");
        version.size = GetNumber(item, "crate_size");
        version.is_yanked = GetBool(item, "yanked", false);
        version.has_library = GetBool(item, "has_lib", true);
        if (const auto features = item.find("features"); features != item.end() && features->is_object()) {
            for (const auto& [name, _] : features->items()) {
                version.features[name] = GetList(*features, name.c_str());
            }
        }
        crate.versions.push_back(std::move(version));
    }
    return crate;
}

wxString FormatCount(long long count)
{
    if (count >= 1000 * 1000 * 1000) {
        return wxString::Format(_("%.1f billion"), count / 1e9);
    } else if (count >= 1000 * 1000) {
        return wxString::Format(_("%.1f million"), count / 1e6);
    } else if (count >= 1000) {
        return wxString::Format(_("%lld thousand"), count / 1000);
    }
    return wxString::Format("%lld", count);
}

std::optional<Project> ParseMetadata(const std::string& text)
{
    const json root = Parse(text);
    if (!root.is_object() || !root.contains("packages") || !root["packages"].is_array()) {
        return std::nullopt;
    }
    Project project;
    project.root = GetText(root, "workspace_root");
    for (const auto& item : root["packages"]) {
        if (!item.is_object()) {
            continue;
        }
        Package package;
        package.name = GetText(item, "name");
        package.manifest = GetText(item, "manifest_path");
        std::map<std::string, std::string> renamed;
        if (const auto list = item.find("dependencies"); list != item.end() && list->is_array()) {
            for (const auto& entry : *list) {
                if (!entry.is_object()) {
                    continue;
                }
                Dependency dependency;
                dependency.name = GetText(entry, "name");
                dependency.requirement = GetText(entry, "req");
                dependency.features = GetList(entry, "features");
                dependency.use_default_features = GetBool(entry, "uses_default_features", true);
                const std::string source = GetText(entry, "source");
                if (source.empty()) {
                    continue; // a folder of the user
                }
                dependency.is_official = source == kOfficial;
                const std::string rename = GetText(entry, "rename");
                renamed[rename.empty() ? dependency.name : rename] = dependency.name;
                package.dependencies.push_back(std::move(dependency));
            }
        }
        // A feature of the project can switch on features of its libraries: full = ["tokio/full"]
        if (const auto features = item.find("features"); features != item.end() && features->is_object()) {
            for (const auto& [name, _] : features->items()) {
                for (const auto& value : GetList(*features, name.c_str())) {
                    const size_t slash = value.find('/');
                    if (slash == std::string::npos) {
                        continue;
                    }
                    std::string library = value.substr(0, slash);
                    if (library.ends_with('?')) {
                        library.pop_back();
                    }
                    const auto real = renamed.find(library);
                    for (auto& dependency : package.dependencies) {
                        if (real != renamed.end() && dependency.name == real->second) {
                            dependency.features.push_back(value.substr(slash + 1));
                        }
                    }
                }
            }
        }
        project.packages.push_back(std::move(package));
    }
    return project;
}

std::vector<Locked> ParseLock(const std::string& text)
{
    // Cargo writes this file itself, always in the same way
    std::vector<Locked> result;
    std::istringstream in{text};
    std::string line;
    bool is_package = false;
    bool is_dependencies = false;
    while (std::getline(in, line)) {
        if (line.ends_with('\r')) {
            line.pop_back();
        }
        if (line.starts_with('[')) {
            is_package = line == "[[package]]";
            is_dependencies = false;
            if (is_package) {
                result.emplace_back();
            }
            continue;
        }
        if (!is_package) {
            continue;
        }
        Locked& entry = result.back();
        if (is_dependencies) {
            const size_t start = line.find('"');
            const size_t end = line.rfind('"');
            if (start != std::string::npos && end > start) {
                entry.dependencies.push_back(line.substr(start + 1, end - start - 1));
            }
            is_dependencies = line != "]";
        } else if (line == "dependencies = [") {
            is_dependencies = true;
        } else if (const auto name = ReadLockValue(line, "name")) {
            entry.name = *name;
        } else if (const auto version = ReadLockValue(line, "version")) {
            entry.version = *version;
        } else if (const auto checksum = ReadLockValue(line, "checksum")) {
            entry.checksum = *checksum;
        } else if (const auto source = ReadLockValue(line, "source")) {
            entry.is_official = *source == kOfficial;
        }
    }
    return result;
}

std::string MakeDownloadManifest(const std::vector<Dependency>& dependencies)
{
    std::ostringstream out;
    out << "# Written by CodeLite to download libraries\n"
           "[package]\nname = \""
        << kDownloadProject
        << "\"\nversion = \"0.0.0\"\nedition = \"2021\"\n\n"
           "[lib]\npath = \"lib.rs\"\n\n[workspace]\n\n[dependencies]\n";
    int count = 0;
    for (const auto& dependency : dependencies) {
        if (!dependency.is_official || !IsValidName(dependency.name) ||
            !IsPlain(dependency.requirement, " .,*^~=<>-+_")) {
            continue;
        }
        // Each one has an own name here, because a project can use two versions of a library
        out << "d" << count++ << " = { package = " << Quote(dependency.name)
            << ", version = " << Quote(dependency.requirement.empty() ? "*" : dependency.requirement);
        if (!dependency.use_default_features) {
            out << ", default-features = false";
        }
        std::string features;
        for (const auto& feature : dependency.features) {
            if (!feature.empty() && IsPlain(feature, "-_+./?:")) {
                features += (features.empty() ? "" : ", ") + Quote(feature);
            }
        }
        if (!features.empty()) {
            out << ", features = [" << features << "]";
        }
        out << " }\n";
    }
    return out.str();
}

std::string MakeDownloadLock(const std::vector<Locked>& locked)
{
    std::ostringstream out;
    out << "version = 3\n";
    for (const auto& entry : locked) {
        if (!entry.is_official || !IsValidName(entry.name) || !IsValidVersion(entry.version) ||
            !IsPlain(entry.checksum, "")) {
            continue;
        }
        out << "\n[[package]]\nname = " << Quote(entry.name) << "\nversion = " << Quote(entry.version)
            << "\nsource = " << Quote(kOfficial) << "\n";
        if (!entry.checksum.empty()) {
            out << "checksum = " << Quote(entry.checksum) << "\n";
        }
        std::string dependencies;
        for (const auto& dependency : entry.dependencies) {
            if (IsPlain(dependency, " .-+_")) {
                dependencies += " " + Quote(dependency) + ",\n";
            }
        }
        if (!dependencies.empty()) {
            out << "dependencies = [\n" << dependencies << "]\n";
        }
    }
    return out.str();
}

wxString WriteDownloadProject(const wxString& name,
                              const std::vector<Dependency>& dependencies,
                              const std::vector<Locked>& locked)
{
    const wxFileName folder{clStandardPaths::Get().GetUserDataDir() + "/rust-download/" + name, wxEmptyString};
    const auto write = [&folder](const char* file, const std::string& text) {
        return FileUtils::WriteFileContent(wxFileName(folder.GetPath(), file), wxString::FromUTF8(text));
    };
    if ((!folder.DirExists() && !folder.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) ||
        !write("Cargo.toml", MakeDownloadManifest(dependencies)) || !write("Cargo.lock", MakeDownloadLock(locked)) ||
        !write("lib.rs", "// Empty\n")) {
        return {};
    }
    return folder.GetPath();
}

List GetInstalled(const wxString& cargo_home)
{
    // registry/cache/index.crates.io-1949cf8c6b5b557f/serde-1.0.230.crate
    static const wxRegEx pattern{"^(.+)-([0-9]+\\.[0-9]+\\.[0-9]+.*)\\.crate$"};
    List result;
    const wxString cache = cargo_home + "/registry/cache";
    if (!wxFileName::DirExists(cache)) {
        return result;
    }
    wxDir top{cache};
    wxString folder;
    for (bool more = top.IsOpened() && top.GetFirst(&folder, "", wxDIR_DIRS); more; more = top.GetNext(&folder)) {
        wxDir files{cache + "/" + folder};
        wxString file;
        for (bool next = files.IsOpened() && files.GetFirst(&file, "*.crate", wxDIR_FILES); next;
             next = files.GetNext(&file)) {
            if (pattern.Matches(file)) {
                result[pattern.GetMatch(file, 1).ToStdString(wxConvUTF8)].insert(
                    pattern.GetMatch(file, 2).ToStdString(wxConvUTF8));
            }
        }
    }
    return result;
}

wxArrayString GetMissing(const Project& project, const std::vector<Locked>& locked, const List& installed)
{
    const auto is_installed = [&installed](const Locked& entry) {
        const auto iter = installed.find(entry.name);
        return iter != installed.end() && iter->second.contains(entry.version);
    };
    std::vector<std::string> names;
    const auto add = [&names](const std::string& name) {
        if (std::ranges::find(names, name) == names.end()) {
            names.push_back(name);
        }
    };
    for (const auto& package : project.packages) {
        for (const auto& dependency : package.dependencies) {
            // It can be there two times, with different versions
            const bool is_there = std::ranges::any_of(
                locked, [&](const Locked& entry) { return entry.name == dependency.name && is_installed(entry); });
            if (dependency.is_official && !is_there) {
                add(dependency.name);
            }
        }
    }
    const bool is_only_others = names.empty();
    for (const auto& entry : locked) {
        // With the ones above, the user knows enough. This list also has libraries that only other systems need
        if (is_only_others && entry.is_official && !is_installed(entry)) {
            add(entry.name);
        }
    }
    wxArrayString result;
    for (const auto& name : names) {
        result.Add(wxString::FromUTF8(name));
    }
    return result;
}

bool IsForSystem(const std::string& target, const std::set<std::string>& settings)
{
    std::string text;
    std::ranges::copy_if(target, std::back_inserter(text), [](char c) { return c != ' '; });
    if (!text.starts_with("cfg(")) {
        return settings.contains(text);
    }
    size_t where = 4;
    return ReadCondition(text, where, settings);
}

std::vector<Locked> GetToDownload(const std::vector<Locked>& locked,
                                  const List& installed,
                                  const wxString& cargo_home,
                                  const std::set<std::string>& settings)
{
    std::vector<wxString> folders;
    const wxString index = cargo_home + "/registry/index";
    if (wxDir top{wxFileName::DirExists(index) ? index : wxString("/")}; top.IsOpened()) {
        wxString folder;
        for (bool more = top.GetFirst(&folder, "index.crates.io-*", wxDIR_DIRS); more; more = top.GetNext(&folder)) {
            folders.push_back(index + "/" + folder);
        }
    }

    std::vector<Locked> result;
    std::set<const Locked*> seen;
    std::vector<const Locked*> open;
    for (const auto& entry : locked) {
        if (entry.name == kDownloadProject && !entry.is_official) {
            open.push_back(&entry);
        }
    }
    while (!open.empty()) {
        const Locked& entry = *open.back();
        open.pop_back();
        if (!seen.insert(&entry).second) {
            continue;
        }
        if (entry.is_official) {
            const auto iter = installed.find(entry.name);
            if (iter == installed.end() || !iter->second.contains(entry.version)) {
                result.push_back(entry);
            }
        }
        const json known = entry.is_official ? ReadIndex(folders, entry) : json();
        const auto is_needed = [&](const std::string& name) {
            const auto dependencies = known.is_object() ? known.find("deps") : known.end();
            if (!known.is_object() || dependencies == known.end() || !dependencies->is_array()) {
                return true;
            }
            return std::ranges::any_of(*dependencies, [&](const json& item) {
                if (!item.is_object() || GetText(item, "kind") == "dev") {
                    return false;
                }
                const std::string package = GetText(item, "package"); // when it has another name in the code
                const std::string target = GetText(item, "target");
                return (package.empty() ? GetText(item, "name") : package) == name &&
                       (target.empty() || IsForSystem(target, settings));
            });
        };
        for (const auto& dependency : entry.dependencies) {
            const size_t space = dependency.find(' ');
            const std::string name = dependency.substr(0, space);
            const std::string version = space == std::string::npos
                                            ? ""
                                            : dependency.substr(space + 1, dependency.find(' ', space + 1) - space - 1);
            if (!is_needed(name)) {
                continue;
            }
            for (const auto& other : locked) {
                if (other.name == name && (version.empty() || other.version == version)) {
                    open.push_back(&other);
                }
            }
        }
    }
    return result;
}

std::vector<std::string>
GetSystemPackages(const std::vector<Locked>& locked, const std::string& text, const std::string& system)
{
    const json table = Parse(text);
    std::vector<std::string> packages;
    if (!table.is_object()) {
        return packages;
    }
    const auto add = [&packages](const std::string& name) {
        if (std::ranges::find(packages, name) == packages.end()) {
            packages.push_back(name);
        }
    };
    for (const auto& entry : locked) {
        const auto rule = table.find(entry.name);
        if (!entry.is_official || rule == table.end() || !rule->is_object()) {
            continue;
        }
        const std::string unless = GetText(*rule, "unless");
        const bool has_own_copy =
            !unless.empty() && std::ranges::any_of(entry.dependencies, [&unless](const std::string& dependency) {
                return dependency.substr(0, dependency.find(' ')) == unless;
            });
        if (!has_own_copy) {
            for (const auto& package : GetList(*rule, system.c_str())) {
                add(package);
            }
            add(system == "rpm"      ? "/usr/bin/pkg-config"
                : system == "pacman" ? "pkgconf"
                : system == "msys2"  ? "mingw-w64-ucrt-x86_64-pkgconf"
                                     : "pkg-config");
        }
    }
    return packages;
}
} // namespace clCrates
