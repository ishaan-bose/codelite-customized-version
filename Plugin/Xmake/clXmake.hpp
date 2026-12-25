#pragma once

#include "codelite_exports.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <wx/arrstr.h>
#include <wx/string.h>

/// Xmake is the build system and package manager of the projects that CodeLite recommends for C and C++.
/// A project is a folder with a file "xmake.lua" at its top. This file has no windows, see also clXmakeProject.
namespace clXmake
{
/// The version that CodeLite installs
constexpr const char* kVersion = "3.1.3";
constexpr const char* kProjectFile = "xmake.lua";

enum class Language { kCxx, kC };

/// One program or library of a project
struct Target {
    wxString name;
    wxString kind; // binary, static, shared, phony...
    wxString file; // full path of the program
    bool is_default = true;
    wxArrayString sources; // full paths
};

/// What Xmake knows about a project
struct Info {
    std::vector<Target> targets;
    wxArrayString missing; // the libraries that are not on this computer, as they are written in xmake.lua
};

/// Is there an xmake.lua at the top of this folder?
WXDLLIMPEXP_SDK bool IsProject(const wxString& folder);

/// The nearest folder with an xmake.lua: the folder of `path` or one above it, but never above `top`. Can be empty
WXDLLIMPEXP_SDK wxString FindProject(const wxString& path, const wxString& top = wxEmptyString);

/// The full path of an Xmake that is new enough, or an empty text. `old` gets the version of one that is too old
WXDLLIMPEXP_SDK wxString FindProgram(wxString* old = nullptr);

/// The version in the output of "xmake --version"
WXDLLIMPEXP_SDK std::optional<std::pair<int, int>> ParseVersion(const wxString& output);

/// The name of the target and of the program for a project name
WXDLLIMPEXP_SDK wxString GetTargetName(const wxString& project_name);

/// Why this can not be the name of a project. Empty: it can
WXDLLIMPEXP_SDK wxString CheckProjectName(const wxString& name);

/// Create the folder with xmake.lua, a first program and .gitignore. An existing folder must be empty. Returns the
/// full path of the first source file. Empty: it failed, and `error` is a message for the user
WXDLLIMPEXP_SDK wxString CreateProject(const wxString& folder,
                                       const wxString& name,
                                       Language language,
                                       wxString& error);

/// Read the file that the script of clXmakeProject writes
WXDLLIMPEXP_SDK std::optional<Info> ParseInfo(const wxString& json);

/// The program to start: the one that `source` is a part of, or the first one. nullptr: there is no program
WXDLLIMPEXP_SDK const Target* FindTargetToRun(const Info& info, const wxString& source);

/// Is this file in one of the targets?
WXDLLIMPEXP_SDK bool HasSource(const Info& info, const wxString& source);
} // namespace clXmake
