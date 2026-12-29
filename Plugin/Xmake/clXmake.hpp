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
    /// The lines for WriteInstallProject() that install them. `not_shared`: those of `missing` that have no line,
    /// because only the xmake.lua of the project itself can install them
    wxArrayString install_lines;
    wxArrayString not_shared;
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

// All projects share one copy of each library, in ~/.xmake and in the folder of vcpkg. When the AI is on for a project,
// its builds run in a lock (see clProcessLock), and there these folders can only be read. So the user installs
// libraries outside of the lock, but never with the xmake.lua of the project: an AI can have written it, and it is a
// program. CodeLite writes a small one of its own, which has only the names of the libraries.

/// The folder ".xmake" of Xmake, with the downloaded libraries. On Windows it is in %LOCALAPPDATA%, not in the home
/// folder
WXDLLIMPEXP_SDK wxString GetGlobalFolder();

/// The folder of the vcpkg that Xmake uses, or an empty text
WXDLLIMPEXP_SDK wxString FindVcpkg();
/// The place where CodeLite installs vcpkg when there is none
WXDLLIMPEXP_SDK wxString GetNewVcpkgFolder();

/// The files of small libraries, before they are copied into a project
WXDLLIMPEXP_SDK wxString GetLibraryFilesFolder();

/// The folders of Xmake with the shared libraries, and GetLibraryFilesFolder(): only those that exist and that a build
/// can use without changing them
WXDLLIMPEXP_SDK wxArrayString GetSharedFolders();
/// Xmake writes into these files of the shared libraries which project uses them. It stops when it can not
WXDLLIMPEXP_SDK wxArrayString GetNoteFiles();

/// Write an xmake.lua with these add_requires() lines, and return its folder. `name`: each user of it has an own one
WXDLLIMPEXP_SDK wxString WriteInstallProject(const wxString& name, const wxArrayString& lines);

enum class Install {
    kLibraries,              ///< install the libraries of the project
    kLibrariesOfBuild,       ///< the same, as the first part of a build
    kLibrariesAndCompletion, ///< the same, and write compile_commands.json
    kCompletion,             ///< only write compile_commands.json
};
/// The command that installs the libraries of the project in `folder`. `vcpkg`: its folder, or empty when no library
/// needs it. A folder without a vcpkg gets one. After success there is a file kInstalledFile in `folder`
WXDLLIMPEXP_SDK std::vector<wxString> GetInstallCommand(const wxString& folder, const wxString& vcpkg, Install what);
constexpr const char* kInstalledFile = ".xmake/codelite-installed";

/// The program to start: the one that `source` is a part of, or the first one. nullptr: there is no program
WXDLLIMPEXP_SDK const Target* FindTargetToRun(const Info& info, const wxString& source);

/// Is this file in one of the targets?
WXDLLIMPEXP_SDK bool HasSource(const Info& info, const wxString& source);
} // namespace clXmake
