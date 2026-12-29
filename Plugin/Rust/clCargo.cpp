#include "clCargo.hpp"

#include "Platform/Platform.hpp"
#include "clDirChanger.hpp"
#include "clProcessLock.hpp"
#include "clWindowsSetup.hpp"
#include "clWindowsTools.hpp"
#include "fileutils.h"
#include "procutils.h"

#include <algorithm>
#include <assistant/common/json.hpp>
#include <filesystem>
#include <set>
#include <utility>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/log.h>
#include <wx/regex.h>
#include <wx/tokenzr.h>
#include <wx/utils.h>

namespace
{
constexpr const char* kNewestEdition = "2024";

#ifdef __WXMSW__
constexpr const char* kExe = ".exe";
#else
constexpr const char* kExe = "";
#endif

/// A path with "/" everywhere, to compare it and to add to it. Windows takes it too
wxString Unix(const wxString& path) { return clWindowsTools::ToShellPath(path); }

/// Windows file names are the same with upper and lower case letters
bool IsSamePath(const wxString& a, const wxString& b)
{
#ifdef __WXMSW__
    return Unix(a).CmpNoCase(Unix(b)) == 0;
#else
    return a == b;
#endif
}

const char* const kMainRs = R"(fn main() {
    println!("Hello, world!");
}
)";

const char* const kLibRs = R"(pub fn add(left: u64, right: u64) -> u64 {
    left + right
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn it_works() {
        let result = add(2, 2);
        assert_eq!(result, 4);
    }
}
)";

const char* const kGitIgnore = R"(# Made by Cargo and CodeLite, not a part of the program
/target
/.codelite
)";

wxString GetHome(const char* variable, const char* folder)
{
    wxString path;
    if (::wxGetEnv(variable, &path) && !path.empty()) {
        return wxFileName(path, wxEmptyString).GetPath();
    }
#ifdef __WXMSW__
    // Rust uses this one, also when HOME is set (for example in a terminal of MSYS2)
    if (::wxGetEnv("USERPROFILE", &path) && !path.empty()) {
        return path + "/" + folder;
    }
#endif
    return wxGetHomeDir() + "/" + folder;
}

bool IsProgramFile(const wxString& path) { return !path.empty() && wxFileName::IsFileExecutable(path); }

/// The programs in ~/.cargo/bin are links to rustup, which starts the real one. They are there even when the real one
/// is not installed
bool IsRustupLink(const wxString& path)
{
    const wxString rustup = clCargo::GetCargoHome() + "/bin/rustup" + kExe;
    std::error_code error;
    const bool is_same =
        std::filesystem::equivalent(path.ToStdString(wxConvUTF8), rustup.ToStdString(wxConvUTF8), error);
    return !error && is_same;
}

wxString ReadText(const wxString& path)
{
    wxString text;
    if (wxFileName::FileExists(path)) {
        FileUtils::ReadFileContent(wxFileName(path), text);
    }
    return text;
}

wxString GetText(const nlohmann::json& json, const char* name)
{
    const auto iter = json.find(name);
    return iter != json.end() && iter->is_string() ? wxString::FromUTF8(iter->get<std::string>()) : wxString();
}

wxArrayString GetTexts(const nlohmann::json& json, const char* name)
{
    wxArrayString result;
    if (const auto iter = json.find(name); iter != json.end() && iter->is_array()) {
        for (const auto& item : *iter) {
            if (item.is_string()) {
                result.Add(wxString::FromUTF8(item.get<std::string>()));
            }
        }
    }
    return result;
}

/// "cdylib", "rlib", "proc-macro" and so on are all libraries
wxString GetKind(const nlohmann::json& target)
{
    const wxArrayString kinds = GetTexts(target, "kind");
    if (kinds.empty()) {
        return {};
    }
    static const std::set<wxString> others = {"bin", "example", "test", "bench", "custom-build"};
    return others.contains(kinds[0]) ? kinds[0] : wxString("lib");
}

/// The package that a file belongs to: the one with the longest path
wxString FindMember(const clCargo::Info& info, const wxString& source)
{
    wxString result;
    for (const wxString& folder : info.members) {
        if (clCargo::IsInFolder(source, folder) && folder.length() > result.length()) {
            result = folder;
        }
    }
    return result;
}

/// The files next to src/bin/tool/main.rs belong to it. The files next to src/main.rs do not: they can also belong to
/// the library, and src/bin/tool.rs has no other files
wxString GetOwnFolder(const clCargo::Target& target)
{
    const wxFileName source(target.source);
    const wxString folder = source.GetPath();
    return source.GetFullName() == "main.rs" && !IsSamePath(folder, target.folder + "/src") ? folder : wxString();
}
} // namespace

namespace clCargo
{
// ---------------------------------------------------------------------------
// The tools
// ---------------------------------------------------------------------------

bool IsInFolder(const wxString& path, const wxString& folder)
{
    if (folder.empty()) {
        return false;
    }
    wxString prefix = Unix(folder);
    if (!prefix.EndsWith("/")) {
        prefix << "/";
    }
#ifdef __WXMSW__
    return Unix(path).Lower().StartsWith(prefix.Lower());
#else
    return path.StartsWith(prefix);
#endif
}

wxString GetCargoHome() { return GetHome("CARGO_HOME", ".cargo"); }

wxString GetRustupHome() { return GetHome("RUSTUP_HOME", ".rustup"); }

wxString ParseDefaultToolchain(const wxString& settings)
{
    for (const wxString& line : ::wxStringTokenize(settings, "\r\n", wxTOKEN_STRTOK)) {
        wxString value;
        const wxString name = wxString(line.BeforeFirst('=', &value)).Trim().Trim(false);
        if (name.StartsWith("[")) {
            break; // the overrides for folders
        }
        if (name == "default_toolchain") {
            return value.AfterFirst('"').BeforeFirst('"');
        }
    }
    return {};
}

wxString GetToolchain()
{
    const wxString name = ParseDefaultToolchain(ReadText(GetRustupHome() + "/settings.toml"));
    if (name.empty()) {
        return {};
    }
    const wxString toolchains = GetRustupHome() + "/toolchains/";
#ifdef __WXMSW__
    // gdb can only debug programs of the GNU toolchain, so it wins over the one for Microsoft's compiler
    wxString gnu = name;
    if (!gnu.Replace("-msvc", "-gnu") && !gnu.EndsWith("-gnu")) {
        gnu << "-x86_64-pc-windows-gnu";
    }
    if (wxFileName::DirExists(toolchains + gnu)) {
        return toolchains + gnu;
    }
#endif
    if (wxFileName::DirExists(toolchains + name)) {
        return toolchains + name;
    }
    // "stable" is the short name of "stable-x86_64-unknown-linux-gnu"
    const wxString found = ::wxFindFirstFile(toolchains + name + "-*", wxDIR);
    return found;
}

wxString GetForcedToolchain()
{
#ifdef __WXMSW__
    const wxString chosen = ParseDefaultToolchain(ReadText(GetRustupHome() + "/settings.toml"));
    const wxString used = wxFileName(GetToolchain()).GetFullName();
    return chosen.EndsWith("-msvc") && used.EndsWith("-gnu") ? used : wxString();
#else
    return {};
#endif
}

wxString FindTool(const wxString& name)
{
    if (const wxString toolchain = GetToolchain(); !toolchain.empty()) {
        if (const wxString path = toolchain + "/bin/" + name + kExe; IsProgramFile(path)) {
            return path;
        }
    }
    if (const wxString path = GetCargoHome() + "/bin/" + name + kExe; IsProgramFile(path) && !IsRustupLink(path)) {
        return path; // "cargo install" puts programs there
    }
    wxString path_variable;
    ::wxGetEnv("PATH", &path_variable);
#ifdef __WXMSW__
    const wxString separator = ";";
#else
    const wxString separator = ":";
    path_variable << ":/usr/local/bin:/usr/bin";
#endif
    for (const wxString& folder : ::wxStringTokenize(path_variable, separator, wxTOKEN_STRTOK)) {
        if (const wxString path = folder + "/" + name + kExe; IsProgramFile(path) && !IsRustupLink(path)) {
            return path;
        }
    }
    return {};
}

wxString FindProgram()
{
    const wxString rustup_cargo = GetCargoHome() + "/bin/cargo" + kExe;
    if (IsProgramFile(rustup_cargo) && (!IsRustupLink(rustup_cargo) || !GetToolchain().empty())) {
        return rustup_cargo;
    }
    return FindTool("cargo");
}

wxArrayString GetMissingTools()
{
    wxArrayString missing;
    if (FindProgram().empty()) {
        missing.Add("cargo");
    }
    for (const char* name : {"rust-analyzer", "rustfmt", "cargo-clippy"}) {
        if (FindTool(name).empty()) {
            missing.Add(name);
        }
    }
#ifdef __WXMSW__
    if (wxFileName(GetToolchain()).GetFullName().EndsWith("-msvc") && !clWindowsSetup::HasMsvcTools()) {
        missing.Add("Rust for MinGW");
    }
#endif
    return missing;
}

wxString GetGdbCommands()
{
    // The same as the script "rust-gdb" of Rust does
    const wxString rustc = FindTool("rustc");
    if (rustc.empty()) {
        return {};
    }
    wxFileName folder(FileUtils::RealPath(rustc));
    folder.RemoveLastDir();
    const wxString scripts = folder.GetPath() + "/lib/rustlib/etc";
    if (!wxFileName::FileExists(scripts + "/gdb_load_rust_pretty_printers.py")) {
        return {};
    }
    wxString text = scripts;
    text.Replace("\\", "\\\\");
    text.Replace("'", "\\'");
    wxString commands;
    commands << "python import sys\n"
             << "python sys.path.insert(0, '" << text << "')\n"
             << "python import gdb_load_rust_pretty_printers\n";
    if (!scripts.Contains(" ")) {
        // The program names the same file. This only prevents a warning that it was not found
        commands << "add-auto-load-safe-path " << scripts << "\n"
                 << "directory " << scripts << "\n";
    }
    // The debugger can go into the code of Rust itself. Its files are on this computer, but in another folder
    const wxString sources = folder.GetPath() + "/lib/rustlib/src/rust";
    if (wxFileName::DirExists(sources) && !sources.Contains(" ")) {
        wxString version;
        wxArrayString output;
        ProcUtils::SafeExecuteCommand("\"" + rustc + "\" -vV", output);
        for (const wxString& line : output) {
            if (line.StartsWith("commit-hash: ", &version)) {
                commands << "set substitute-path /rustc/" << version.Trim() << " " << sources << "\n";
            }
        }
    }
    return commands;
}

wxString GetCrateName(const wxString& name)
{
    wxString crate;
    for (const auto& c : name) {
        crate << (static_cast<unsigned>(c.GetValue()) < 128 && wxIsalnum(c) ? wxUniChar(c) : wxUniChar('_'));
    }
    return crate.empty() || wxIsdigit(crate[0]) ? "_" + crate : crate;
}

wxString GetMainFunction(const wxString& program) { return GetCrateName(wxFileName(program).GetName()) + "::main"; }

// ---------------------------------------------------------------------------
// Projects
// ---------------------------------------------------------------------------

bool IsProject(const wxString& folder)
{
    return !folder.empty() && wxFileName::FileExists(wxFileName(folder, kProjectFile).GetFullPath());
}

wxString FindProject(const wxString& path, const wxString& top)
{
    if (path.empty()) {
        return {};
    }
    wxFileName folder = wxFileName::DirExists(path) ? wxFileName(path, wxEmptyString) : wxFileName(path);
    const wxString last = top.empty() ? wxString() : wxFileName(top, wxEmptyString).GetPath();
    while (true) {
        if (IsProject(folder.GetPath())) {
            return folder.GetPath();
        }
        if (folder.GetDirCount() == 0 || folder.GetPath() == last) {
            return {};
        }
        folder.RemoveLastDir();
    }
}

bool HasProjectCode(const wxString& folder)
{
    if (folder.empty()) {
        return false;
    }
    // Cargo, rustup and rust-analyzer look for these in the folder and in all the folders above it
    wxFileName current(folder, wxEmptyString);
    while (true) {
        const wxString path = current.GetPath();
        for (const char* name :
             {kProjectFile, "rust-toolchain", "rust-toolchain.toml", "rust-project.json", ".rust-project.json"}) {
            if (wxFileName::FileExists(path + "/" + name)) {
                return true;
            }
        }
        // The settings of the user are the same everywhere
        if (path + "/.cargo" != GetCargoHome() &&
            (wxFileName::FileExists(path + "/.cargo/config.toml") || wxFileName::FileExists(path + "/.cargo/config"))) {
            return true;
        }
        if (current.GetDirCount() == 0) {
            break;
        }
        current.RemoveLastDir();
    }
    // rust-analyzer also looks one level deeper
    wxDir dir;
    wxLogNull no_log;
    if (wxString name; dir.Open(folder) && dir.GetFirst(&name, wxEmptyString, wxDIR_DIRS | wxDIR_HIDDEN)) {
        do {
            if (IsProject(folder + "/" + name)) {
                return true;
            }
        } while (dir.GetNext(&name));
    }
    return false;
}

wxString ParseEdition(const wxString& text)
{
    static const wxRegEx re(R"(^[ \t]*edition[ \t]*=[ \t]*["']([0-9]{4})["'])", wxRE_DEFAULT | wxRE_NEWLINE);
    return re.Matches(text) ? re.GetMatch(text, 1) : wxString();
}

wxString GetEdition(const wxString& filename)
{
    const wxString project = FindProject(filename);
    if (project.empty()) {
        return kNewestEdition;
    }
    wxString edition = ParseEdition(ReadText(project + "/" + kProjectFile));
    if (edition.empty()) {
        // "edition.workspace = true": the edition of the workspace, in a folder above this one
        wxFileName parent(project, wxEmptyString);
        while (edition.empty() && parent.GetDirCount() > 0) {
            parent.RemoveLastDir();
            const wxString above = FindProject(parent.GetPath());
            if (above.empty()) {
                break;
            }
            edition = ParseEdition(ReadText(above + "/" + kProjectFile));
            parent = wxFileName(above, wxEmptyString);
        }
    }
    // Without an edition, Cargo uses the first one
    return edition.empty() ? wxString("2015") : edition;
}

wxString CheckProjectName(const wxString& name)
{
    const wxString text = wxString(name).Trim().Trim(false);
    if (text.empty()) {
        return _("Give the project a name");
    }
    for (const auto& c : text) {
        if (static_cast<unsigned>(c.GetValue()) >= 128 || (!wxIsalnum(c) && c != '-' && c != '_')) {
            return _("Rust allows only letters, numbers, _ and - in the name");
        }
    }
    if (!wxIsalpha(text[0])) {
        return _("The name must start with a letter");
    }
    // Rust can not use its own words, and some names would hide a part of Rust
    static const std::set<wxString> reserved = {
        "abstract", "alloc", "as",     "async", "await",  "become",   "box",      "break",      "const",
        "continue", "core",  "crate",  "do",    "dyn",    "else",     "enum",     "extern",     "false",
        "final",    "fn",    "for",    "gen",   "if",     "impl",     "in",       "let",        "loop",
        "macro",    "match", "mod",    "move",  "mut",    "override", "priv",     "proc_macro", "proc-macro",
        "pub",      "ref",   "return", "self",  "static", "std",      "struct",   "super",      "test",
        "trait",    "true",  "try",    "type",  "typeof", "union",    "unsafe",   "unsized",    "use",
        "virtual",  "where", "while",  "yield", "build",  "deps",     "examples", "incremental"};
    if (reserved.contains(text.Lower())) {
        return wxString::Format(_("Rust uses the name \"%s\" itself. Choose another one"), text);
    }
    return {};
}

wxString CreateProject(const wxString& folder, const wxString& name, Kind kind, wxString& error)
{
    error = CheckProjectName(name);
    if (!error.empty()) {
        return {};
    }
    if (wxFileName::FileExists(folder)) {
        error = wxString::Format(_("There is already a file with this name:\n%s"), folder);
        return {};
    }
    if (wxFileName::DirExists(folder)) {
        wxDir dir(folder);
        if (!dir.IsOpened() || dir.HasFiles() || dir.HasSubDirs()) {
            error = wxString::Format(_("This folder already has files. Choose another name or location.\n%s"), folder);
            return {};
        }
    }
    const wxFileName parent(wxFileName(folder).GetPath(), wxEmptyString);
    {
        wxLogNull no_log;
        if (!parent.DirExists() && !parent.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
            error = wxString::Format(_("The folder could not be created:\n%s"), folder);
            return {};
        }
    }

    const wxString package = wxString(name).Trim().Trim(false);
    const wxString source = folder + (kind == Kind::kLibrary ? "/src/lib.rs" : "/src/main.rs");
    if (const wxString cargo = FindProgram(); !cargo.empty()) {
        // In the home folder: Cargo reads settings in the folder where it starts
        wxString command;
        wxArrayString lines;
#ifdef __WXMSW__
        command << "\"" << cargo << "\" new --vcs none --name " << package
                << (kind == Kind::kLibrary ? " --lib " : " --bin ") << "\"" << folder << "\"";
        {
            // The project folder is given in full, so settings of the current folder do not matter
            clDirChanger home{wxGetHomeDir()};
            ProcUtils::SafeExecuteCommand(command, lines);
        }
#else
        command << "cd " << clProcessLock::Quote(wxGetHomeDir()) << " && " << clProcessLock::Quote(cargo)
                << " new --vcs none --name " << clProcessLock::Quote(package)
                << (kind == Kind::kLibrary ? " --lib " : " --bin ") << clProcessLock::Quote(folder)
                << " </dev/null 2>&1";
        ProcUtils::SafeExecuteCommand(command, lines, nullptr, true);
#endif
        const wxString output = wxJoin(lines, '\n', 0);
        if (!wxFileName::FileExists(source)) {
            error = wxString::Format(_("Cargo could not create the project:\n%s"), output);
            return {};
        }
    } else {
        // Rust is installed later. These are the same files
        wxString manifest;
        manifest << "[package]\nname = \"" << package << "\"\nversion = \"0.1.0\"\nedition = \"" << kNewestEdition
                 << "\"\n\n[dependencies]\n";
        if (!wxFileName(folder + "/src", wxEmptyString).Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL) ||
            !FileUtils::WriteFileContent(wxFileName(folder, kProjectFile), manifest) ||
            !FileUtils::WriteFileContent(wxFileName(source), kind == Kind::kLibrary ? kLibRs : kMainRs)) {
            error = wxString::Format(_("The files could not be written in this folder:\n%s"), folder);
            return {};
        }
    }
    FileUtils::WriteFileContent(wxFileName(folder + "/.gitignore"), kGitIgnore);
    return source;
}

std::optional<Info> ParseInfo(const wxString& json)
{
    const auto root = nlohmann::json::parse(json.ToStdString(wxConvUTF8), nullptr, false);
    if (!root.is_object() || !root.contains("packages") || !root["packages"].is_array()) {
        return std::nullopt;
    }
    Info info;
    info.workspace_root = Unix(GetText(root, "workspace_root"));
    info.target_dir = Unix(GetText(root, "target_directory"));
    const wxArrayString default_ids = GetTexts(root, "workspace_default_members");
    for (const auto& package : root["packages"]) {
        if (!package.is_object()) {
            continue;
        }
        const wxString name = GetText(package, "name");
        const wxString folder = Unix(wxFileName(GetText(package, "manifest_path")).GetPath());
        // Older versions of Cargo do not write the default members: then all of them are
        const bool is_default = default_ids.empty() || default_ids.Index(GetText(package, "id")) != wxNOT_FOUND;
        info.members.Add(folder);
        if (is_default) {
            info.default_packages.Add(name);
            if (const wxString program = GetText(package, "default_run"); !program.empty()) {
                info.default_programs.Add(program);
            }
        }
        const auto targets = package.find("targets");
        if (targets == package.end() || !targets->is_array()) {
            continue;
        }
        for (const auto& item : *targets) {
            if (item.is_object()) {
                info.targets.push_back({GetText(item, "name"),
                                        GetKind(item),
                                        name,
                                        folder,
                                        Unix(GetText(item, "src_path")),
                                        GetTexts(item, "required-features")});
            }
        }
    }
    return info;
}

const Target* FindTargetToRun(const Info& info, const wxString& source)
{
    // The program that this file is a part of
    for (const auto& target : info.targets) {
        if (target.IsProgram() && !source.empty() &&
            (IsSamePath(target.source, source) || IsInFolder(source, GetOwnFolder(target)))) {
            return &target;
        }
    }

    // A program of its package. After that, one of the packages that "cargo run" uses, and then any
    const wxString member = FindMember(info, source);
    const Target* best = nullptr;
    int best_score = 0;
    for (const auto& target : info.targets) {
        if (target.kind != "bin") {
            continue;
        }
        int score = 1;
        if (!member.empty() && IsSamePath(target.folder, member)) {
            score += 8;
        }
        if (info.default_packages.Index(target.package) != wxNOT_FOUND) {
            score += 4;
        }
        if (info.default_programs.Index(target.name) != wxNOT_FOUND) {
            score += 2;
        }
        if (target.name == target.package) {
            score += 1;
        }
        if (score > best_score) {
            best = &target;
            best_score = score;
        }
    }
    return best;
}

const Target* FindTestTarget(const Info& info, const wxString& source)
{
    const wxString member = FindMember(info, source);
    if (member.empty()) {
        return nullptr;
    }
    const Target* library = nullptr;
    const Target* program = nullptr;
    for (const auto& target : info.targets) {
        if (!IsSamePath(target.folder, member) || target.kind == "custom-build") {
            continue;
        }
        if (IsSamePath(target.source, source) || IsInFolder(source, GetOwnFolder(target))) {
            return &target;
        }
        if (target.kind == "lib") {
            library = &target;
        } else if (target.kind == "bin" && IsSamePath(target.source, member + "/src/main.rs")) {
            program = &target;
        }
    }
    // A module is usually in the library, and without a library it is in the program
    return IsInFolder(source, member + "/src") ? (library ? library : program) : nullptr;
}

bool HasSource(const Info& info, const wxString& source)
{
    return source.EndsWith(".rs") && !FindMember(info, source).empty() && !IsInFolder(source, info.target_dir);
}

std::vector<wxString> GetArguments(const Target& target)
{
    std::vector<wxString> arguments = {"-p", target.package};
    if (target.kind == "lib") {
        arguments.push_back("--lib");
    } else {
        arguments.push_back("--" + target.kind);
        arguments.push_back(target.name);
    }
    if (!target.features.empty()) {
        arguments.push_back("--features");
        arguments.push_back(wxJoin(target.features, ',', 0));
    }
    return arguments;
}

wxString ParseProgram(const wxString& messages, const Target& target, bool is_test)
{
    wxString result;
    for (const wxString& line : ::wxStringTokenize(messages, "\n", wxTOKEN_STRTOK)) {
        if (!line.Contains("\"compiler-artifact\"")) {
            continue;
        }
        const auto json = nlohmann::json::parse(line.ToStdString(wxConvUTF8), nullptr, false);
        if (!json.is_object() || !json.contains("target") || !json["target"].is_object()) {
            continue;
        }
        const auto& artifact = json["target"];
        const auto profile = json.find("profile");
        const bool runs_tests = profile != json.end() && profile->is_object() && profile->value("test", false);
        const wxString program = Unix(GetText(json, "executable"));
        if (!program.empty() && runs_tests == is_test && GetText(artifact, "name") == target.name &&
            IsSamePath(GetText(artifact, "src_path"), target.source)) {
            result = program;
        }
    }
    return result;
}

wxString GetUsualProgram(const Info& info, const Target& target, bool is_release)
{
    return info.target_dir + (is_release ? "/release/" : "/debug/") + (target.kind == "example" ? "examples/" : "") +
           target.name + kExe;
}
} // namespace clCargo
