#include "clXmake.hpp"

#include "Platform/Platform.hpp"
#include "clProcessLock.hpp"
#include "clWindowsTools.hpp"
#include "cl_standard_paths.h"
#include "fileutils.h"
#include "procutils.h"

#include <algorithm>
#include <assistant/common/json.hpp>
#include <filesystem>
#include <map>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/log.h>
#include <wx/regex.h>
#include <wx/utils.h>

namespace
{
// Older versions do not understand all the options that CodeLite uses, nor the newest package descriptions
constexpr int kMinMajorVersion = 3;

const char* const kXmakeLua =
    R"lua(-- This file tells Xmake how to build the project. In CodeLite, press F5 to build and start it.
-- All the options: https://xmake.io

add_rules("mode.debug", "mode.release")
set_languages("%s")
set_warnings("all")

target("%s")
    set_kind("binary")
    add_files("src/**.%s")
    add_includedirs("src")
)lua";

const char* const kMainCxx = R"(#include <iostream>

int main()
{
    std::cout << "Hello, World!\n";
    return 0;
}
)";

const char* const kMainC = R"(#include <stdio.h>

int main(void)
{
    printf("Hello, World!\n");
    return 0;
}
)";

const char* const kGitIgnore = R"(# Made by Xmake and CodeLite, not a part of the program
.xmake/
build/
.codelite/
.cache/
compile_commands.json
)";

struct Program {
    time_t time = 0;
    wxString version;
    bool is_ok = false;
};

const Program& GetProgramInfo(const wxString& path)
{
    // Starting it takes about 0.1 seconds, so remember the answer until the file changes
    static std::map<wxString, Program> cache;
    const time_t time = wxFileModificationTime(path);
    auto& program = cache[path];
    if (program.time == time && !program.version.empty()) {
        return program;
    }
    program = {.time = time};
#ifdef __WXMSW__
    ::wxSetEnv("XMAKE_COLORTERM", "nocolor");
    const wxString output = ProcUtils::SafeExecuteCommand("\"" + path + "\" --version");
    ::wxUnsetEnv("XMAKE_COLORTERM");
#else
    const wxString output = ProcUtils::SafeExecuteCommand(
        "/bin/sh -c \"XMAKE_COLORTERM=nocolor " + clProcessLock::Quote(path) + " --version </dev/null 2>/dev/null\"");
#endif
    if (const auto version = clXmake::ParseVersion(output)) {
        program.version = wxString::Format("%d.%d", version->first, version->second);
        program.is_ok = version->first >= kMinMajorVersion;
    }
    return program;
}

/// The line that installs this library outside of the lock of the AI. The text comes from the xmake.lua of a project,
/// and an AI can have written that. So only names from the official lists, versions, and switches (on or off) are
/// accepted: texts such as compiler flags, own package descriptions or addresses could start a program
std::optional<wxString> GetInstallLine(const nlohmann::json& library)
{
    static const wxRegEx re_name{
        R"(^(vcpkg::[a-z0-9][a-z0-9-]*(\[[a-z0-9,-]+\])?|[a-z0-9][a-z0-9_+.-]*(~[A-Za-z0-9_-]+)?)"
        R"(( [vV0-9][vV0-9x.]*| [0-9x.*^~<>=| -]+)?)$)"};
    // A longer version can be the number of a commit, and that can be from a copy of the project that anybody made
    constexpr size_t kMaxVersion = 30;
    static const wxRegEx re_key{"^[a-z][a-z0-9_]*$"};

    const auto text_iter = library.find("text");
    if (text_iter == library.end() || !text_iter->is_string()) {
        return std::nullopt;
    }
    const wxString text = wxString::FromUTF8(text_iter->get<std::string>());
    if (!re_name.Matches(text) || text.Contains("\n") || text.AfterFirst(' ').length() > kMaxVersion ||
        library.value("special", nlohmann::json(true)) != false) {
        return std::nullopt;
    }
    wxString configs;
    if (const auto iter = library.find("configs"); iter != library.end()) {
        if (!iter->is_object() && !(iter->is_array() && iter->empty())) {
            return std::nullopt;
        }
        for (const auto& [key, value] : iter->items()) {
            if (!re_key.Matches(wxString::FromUTF8(key)) || !value.is_boolean()) {
                return std::nullopt;
            }
            configs << (configs.empty() ? "" : ", ") << wxString::FromUTF8(key) << " = "
                    << (value.get<bool>() ? "true" : "false");
        }
    }
    return "add_requires(\"" + text + "\"" + (configs.empty() ? wxString() : ", {configs = {" + configs + "}}") + ")";
}
} // namespace

namespace
{
/// Windows file names are the same with upper and lower case letters
bool Contains(const wxArrayString& sources, const wxString& source)
{
#ifdef __WXMSW__
    return sources.Index(wxFileName(source).GetFullPath(), false) != wxNOT_FOUND;
#else
    return sources.Index(source) != wxNOT_FOUND;
#endif
}
} // namespace

namespace clXmake
{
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

std::optional<std::pair<int, int>> ParseVersion(const wxString& output)
{
    static const wxRegEx re(R"(xmake v([0-9]+)\.([0-9]+))");
    long major = 0;
    long minor = 0;
    if (!re.Matches(output) || !re.GetMatch(output, 1).ToLong(&major) || !re.GetMatch(output, 2).ToLong(&minor)) {
        return std::nullopt;
    }
    return std::make_pair(static_cast<int>(major), static_cast<int>(minor));
}

wxString FindProgram(wxString* old)
{
    // The one that CodeLite installs comes first: the one of the system is often too old
    wxArrayString paths;
#ifdef __WXMSW__
    // The one of CodeLite's tools, one in the PATH, and the places of the installer of Xmake
    if (const wxString mingw = clWindowsTools::GetMingwRoot(); !mingw.empty()) {
        paths.Add(mingw + "\\share\\xmake\\xmake.exe");
        paths.Add(mingw + "\\bin\\xmake.exe");
    }
    if (const auto path = ThePlatform->Which("xmake")) {
        paths.Add(*path);
    }
    for (const auto& [variable, rest] :
         {std::pair{"USERPROFILE", "\\xmake\\xmake.exe"}, std::pair{"ProgramFiles", "\\xmake\\xmake.exe"}}) {
        if (wxString folder; ::wxGetEnv(variable, &folder)) {
            paths.Add(folder + rest);
        }
    }
#else
    paths.Add(wxGetHomeDir() + "/.local/bin/xmake");
    if (const auto path = ThePlatform->Which("xmake")) {
        paths.Add(*path);
    }
    paths.Add(wxGetHomeDir() + "/.xmake/bin/xmake");
#endif
    for (const wxString& path : paths) {
        if (!wxFileName::IsFileExecutable(path)) {
            continue;
        }
        const Program& program = GetProgramInfo(path);
        if (program.is_ok) {
            return path;
        }
        if (old && old->empty()) {
            *old = program.version;
        }
    }
    return {};
}

wxString GetTargetName(const wxString& project_name)
{
    // The program gets this name too, and a space is a trouble in a terminal
    wxString name = project_name;
    name.Trim().Trim(false);
    name.Replace(" ", "-");
    return name;
}

wxString CheckProjectName(const wxString& name)
{
    const wxString text = wxString(name).Trim().Trim(false);
    if (text.empty()) {
        return _("Give the project a name");
    }
    for (const auto& c : text) {
        if (static_cast<unsigned>(c.GetValue()) < 128 && !wxIsalnum(c) && c != ' ' && c != '-' && c != '_' &&
            c != '.' && c != '+') {
            return wxString::Format(_("The name can not contain %s"), wxString(c));
        }
    }
    if (text[0] == '.' || text[0] == '-') {
        return _("The name must start with a letter or a number");
    }
    return {};
}

wxString CreateProject(const wxString& folder, const wxString& name, Language language, wxString& error)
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

    const wxFileName src(folder + "/src", wxEmptyString);
    if (!src.DirExists()) {
        wxLogNull no_log;
        if (!src.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
            error = wxString::Format(_("The folder could not be created:\n%s"), folder);
            return {};
        }
    }

    const bool is_c = language == Language::kC;
    const wxFileName main(src.GetPath(), is_c ? "main.c" : "main.cpp");
    const wxString lua = wxString::Format(kXmakeLua, is_c ? "c17" : "c++20", GetTargetName(name), is_c ? "c" : "cpp");
    if (!FileUtils::WriteFileContent(wxFileName(folder, kProjectFile), lua) ||
        !FileUtils::WriteFileContent(wxFileName(folder, ".gitignore"), kGitIgnore) ||
        !FileUtils::WriteFileContent(main, is_c ? kMainC : kMainCxx)) {
        error = wxString::Format(_("The files could not be written in this folder:\n%s"), folder);
        return {};
    }
    return main.GetFullPath();
}

wxString GetNewVcpkgFolder() { return wxGetHomeDir() + "/.local/share/vcpkg"; }

wxString GetGlobalFolder()
{
    // As "global.directory()" of Xmake does it
    wxString folder;
    if (::wxGetEnv("XMAKE_GLOBALDIR", &folder) && !folder.empty()) {
        return folder + "/.xmake";
    }
#ifdef __WXMSW__
    // Older versions used %APPDATA%, and Xmake keeps a folder that is there already
    if (::wxGetEnv("APPDATA", &folder) && wxFileName::DirExists(folder + "/.xmake")) {
        return folder + "/.xmake";
    }
    if (::wxGetEnv("LOCALAPPDATA", &folder) && !folder.empty()) {
        return folder + "/.xmake";
    }
#endif
    return wxGetHomeDir() + "/.xmake";
}

wxString FindVcpkg()
{
    const auto is_vcpkg = [](const wxString& folder) {
#ifdef __WXMSW__
        return !folder.empty() && wxFileName::FileExists(folder + "/vcpkg.exe");
#else
        return !folder.empty() && wxFileName::IsFileExecutable(folder + "/vcpkg");
#endif
    };
    // The setting that "xmake global --vcpkg=..." writes
    wxString text;
    const wxFileName config{GetGlobalFolder() + "/xmake.conf"};
    if (config.FileExists() && FileUtils::ReadFileContent(config, text)) {
        static const wxRegEx setting{"vcpkg = \"([^\"]+)\""};
        if (setting.Matches(text) && is_vcpkg(setting.GetMatch(text, 1))) {
            return setting.GetMatch(text, 1);
        }
    }
    if (wxString folder; ::wxGetEnv("VCPKG_ROOT", &folder) && is_vcpkg(folder)) {
        return folder;
    }
    // Windows: CodeLite puts it next to its other tools, see clLibraryInstaller::GetVcpkgFolder()
    if (const wxString tools = clWindowsTools::GetToolsFolder(); !tools.empty() && is_vcpkg(tools + "/vcpkg")) {
        return tools + "/vcpkg";
    }
    return is_vcpkg(GetNewVcpkgFolder()) ? GetNewVcpkgFolder() : wxString();
}

wxString GetLibraryFilesFolder() { return clStandardPaths::Get().GetUserDataDir() + "/library-files"; }

wxArrayString GetSharedFolders()
{
    wxArrayString folders;
    if (wxFileName::DirExists(GetLibraryFilesFolder())) {
        folders.Add(GetLibraryFilesFolder());
    }
    const wxString data = GetGlobalFolder();
    if (wxFileName::DirExists(data + "/packages")) {
        folders.Add(data + "/packages");
    }
    // The list of the libraries. An Xmake that is newer than it wants to download it again, so it needs an own one then
    const wxString list = data + "/repositories/xmake-repo";
    const wxString program = FindProgram();
    if (!program.empty() && wxFileName::FileExists(list + "/updated") &&
        wxFileModificationTime(list + "/updated") >= wxFileModificationTime(program)) {
        folders.Add(list);
    }
    return folders;
}

wxArrayString GetNoteFiles()
{
    // ~/.xmake/packages/f/fmt/VERSION/HASH/references.txt
    wxArrayString files;
    std::error_code ec;
    const std::filesystem::path packages{(GetGlobalFolder() + "/packages").ToStdWstring()};
    std::filesystem::recursive_directory_iterator iter{packages, ec};
    for (; !ec && iter != std::filesystem::recursive_directory_iterator{}; iter.increment(ec)) {
        if (iter.depth() == 3) {
            iter.disable_recursion_pending();
            const auto file = iter->path() / "references.txt";
            std::error_code ignored;
            if (std::filesystem::is_regular_file(std::filesystem::symlink_status(file, ignored))) {
                files.Add(wxString::FromUTF8(file.string()));
            }
        }
    }
    return files;
}

wxString WriteInstallProject(const wxString& name, const wxArrayString& lines)
{
    // It stays there: Xmake remembers which folders use a library, and removes the ones that nobody uses when the user
    // asks for that
    const wxFileName folder{clStandardPaths::Get().GetUserDataDir() + "/xmake-install/" + name, wxEmptyString};
    const wxString text = "-- Written by CodeLite to install libraries\n" + wxJoin(lines, '\n', 0) + "\n";
    if ((!folder.DirExists() && !folder.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) ||
        !FileUtils::WriteFileContent(wxFileName(folder.GetPath(), kProjectFile), text)) {
        return {};
    }
    return folder.GetPath();
}

std::vector<wxString> GetInstallCommand(const wxString& folder, const wxString& vcpkg, Install what)
{
    using clWindowsTools::ToShellPath;
    return {clWindowsTools::GetBash(),
            ToShellPath(clStandardPaths::Get().GetDataDir() + "/cpp-libraries/install-library.sh"),
            ToShellPath(folder),
            ToShellPath(FindProgram()),
            vcpkg.empty() ? wxString("-") : ToShellPath(vcpkg),
            what == Install::kLibraries                ? "libraries"
            : what == Install::kLibrariesOfBuild       ? "build"
            : what == Install::kLibrariesAndCompletion ? "libraries+completion"
                                                       : "completion"};
}

std::optional<Info> ParseInfo(const wxString& text)
{
    using nlohmann::json;
    const json root = json::parse(text.ToStdString(wxConvUTF8), nullptr, false);
    if (!root.is_object() || !root.contains("targets")) {
        return std::nullopt;
    }
    const auto get_text = [](const json& object, const char* name) {
        const auto iter = object.find(name);
        return iter != object.end() && iter->is_string() ? wxString::FromUTF8(iter->get<std::string>()) : wxString();
    };
    const auto get_list = [](const json& object, const char* name) {
        wxArrayString result;
        // Lua has one kind of table: an empty list arrives as an empty object
        if (const auto iter = object.find(name); iter != object.end() && iter->is_array()) {
            for (const auto& item : *iter) {
                if (item.is_string()) {
                    result.Add(wxString::FromUTF8(item.get<std::string>()));
                }
            }
        }
        return result;
    };

    // Xmake writes "\" on Windows. The rest of CodeLite does too, but the drive letter and "/" can differ
    const auto get_path = [&get_text](const json& object, const char* name) {
        const wxString path = get_text(object, name);
#ifdef __WXMSW__
        return path.empty() ? path : wxFileName(path).GetFullPath();
#else
        return path;
#endif
    };

    Info info;
    if (const auto missing = root.find("missing"); missing != root.end() && missing->is_array()) {
        for (const auto& library : *missing) {
            const wxString text = library.is_object() ? get_text(library, "text") : wxString();
            if (text.empty()) {
                continue;
            }
            info.missing.Add(text);
            if (const auto line = GetInstallLine(library)) {
                info.install_lines.Add(*line);
            } else {
                info.not_shared.Add(text);
            }
        }
    }
    if (root["targets"].is_array()) {
        for (const auto& item : root["targets"]) {
            if (!item.is_object()) {
                continue;
            }
            Target target;
            target.name = get_text(item, "name");
            target.kind = get_text(item, "kind");
            target.file = get_path(item, "file");
            target.sources = get_list(item, "sources");
#ifdef __WXMSW__
            for (wxString& source : target.sources) {
                source = wxFileName(source).GetFullPath();
            }
#endif
            target.is_default = !item.contains("default") || item["default"] != false;
            info.targets.push_back(std::move(target));
        }
    }
    return info;
}

bool HasSource(const Info& info, const wxString& source)
{
    return std::any_of(info.targets.begin(), info.targets.end(), [&](const Target& target) {
        return Contains(target.sources, source);
    });
}

const Target* FindTargetToRun(const Info& info, const wxString& source)
{
    const Target* first = nullptr;
    const Target* test = nullptr; // a test that has the source
    for (const Target& target : info.targets) {
        if (target.kind != "binary" || target.file.empty()) {
            continue;
        }
        // A file that is in the program and in its tests runs the program
        const bool is_test = target.name.Lower().Contains("test");
        if (!source.empty() && Contains(target.sources, source)) {
            if (!is_test) {
                return &target;
            }
            if (!test) {
                test = &target;
            }
        }
        const bool first_is_test = first && first->name.Lower().Contains("test");
        if (!first || (first_is_test && !is_test) || (!first->is_default && target.is_default && !is_test)) {
            first = &target;
        }
    }
    return test ? test : first;
}
} // namespace clXmake
