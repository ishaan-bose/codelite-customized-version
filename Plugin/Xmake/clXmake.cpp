#include "clXmake.hpp"

#include "Platform/Platform.hpp"
#include "clProcessLock.hpp"
#include "fileutils.h"
#include "procutils.h"

#include <algorithm>
#include <assistant/common/json.hpp>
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
    const wxString output = ProcUtils::SafeExecuteCommand(
        "/bin/sh -c \"XMAKE_COLORTERM=nocolor " + clProcessLock::Quote(path) + " --version </dev/null 2>/dev/null\"");
    if (const auto version = clXmake::ParseVersion(output)) {
        program.version = wxString::Format("%d.%d", version->first, version->second);
        program.is_ok = version->first >= kMinMajorVersion;
    }
    return program;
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
    paths.Add(wxGetHomeDir() + "/.local/bin/xmake");
    if (const auto path = ThePlatform->Which("xmake")) {
        paths.Add(*path);
    }
    paths.Add(wxGetHomeDir() + "/.xmake/bin/xmake");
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

    Info info;
    info.missing = get_list(root, "missing");
    if (root["targets"].is_array()) {
        for (const auto& item : root["targets"]) {
            if (!item.is_object()) {
                continue;
            }
            Target target;
            target.name = get_text(item, "name");
            target.kind = get_text(item, "kind");
            target.file = get_text(item, "file");
            target.sources = get_list(item, "sources");
            target.is_default = !item.contains("default") || item["default"] != false;
            info.targets.push_back(std::move(target));
        }
    }
    return info;
}

bool HasSource(const Info& info, const wxString& source)
{
    return std::any_of(info.targets.begin(), info.targets.end(), [&](const Target& target) {
        return target.sources.Index(source) != wxNOT_FOUND;
    });
}

const Target* FindTargetToRun(const Info& info, const wxString& source)
{
    const Target* first = nullptr;
    for (const Target& target : info.targets) {
        if (target.kind != "binary" || target.file.empty()) {
            continue;
        }
        if (!source.empty() && target.sources.Index(source) != wxNOT_FOUND) {
            return &target;
        }
        if (!first || (!first->is_default && target.is_default)) {
            first = &target;
        }
    }
    return first;
}
} // namespace clXmake
