#pragma once

#include "codelite_exports.h"

#include <wx/arrstr.h>
#include <wx/string.h>

/// Where the tools are on Windows, and how the shell scripts of CodeLite are started. On Linux and macOS, the shells
/// are the ones of the system, and paths stay as they are.
///
/// CodeLite sets up its own MSYS2 in the "msys64" folder of GetToolsFolder(). An MSYS2 that the user has already is
/// used when that one is not there.
namespace clWindowsTools
{
/// %LOCALAPPDATA%\CodeLite\tools. Compilers and make fail with spaces and special letters in a path, so then it is
/// C:\CodeLiteTools. Empty on other systems
WXDLLIMPEXP_CL wxString GetToolsFolder();

/// The same, for a given value of %LOCALAPPDATA%
WXDLLIMPEXP_CL wxString GetToolsFolderFor(const wxString& local_app_data);

/// The MSYS2 of CodeLite, or else the one of the user. Empty: there is none, or this is not Windows
WXDLLIMPEXP_CL wxString GetMsysRoot();

/// The folder of the MSYS2 that has bin\g++.exe (ucrt64, then mingw64). Empty: no g++
WXDLLIMPEXP_CL wxString GetMingwRoot();

/// The folders with the tools that CodeLite adds to its PATH: the compiler first, then the Unix tools
WXDLLIMPEXP_CL wxArrayString GetPathFolders();

/// Add GetPathFolders() to the PATH of CodeLite, so the builds, the debugger, the terminals and the programs of the
/// user find the tools and their DLL files. The compiler goes before the PATH of Windows, the Unix tools after it: they
/// have programs with the names of Windows programs, like find and sort
WXDLLIMPEXP_CL void AddToPath();

/// The program that runs a POSIX shell script: /bin/sh, or bash.exe on Windows. Never the bash.exe of Windows itself,
/// which starts Linux (WSL)
WXDLLIMPEXP_CL wxString GetSh();

/// /bin/bash, or bash.exe on Windows
WXDLLIMPEXP_CL wxString GetBash();

/// A path as an argument of a shell script: bash and its tools want "/" also on Windows
WXDLLIMPEXP_CL wxString ToShellPath(const wxString& path);

/// Keep the console window of this process open after it ended, until a key is pressed. Does nothing on Linux
WXDLLIMPEXP_CL void HoldConsole(long pid);

/// The first lines of a script of CodeLite: the Unix tools and the compiler in the PATH. Does nothing on Linux
inline constexpr const char* kScriptPath = "[ -n \"$WINDIR\" ] && PATH=\"/ucrt64/bin:/usr/bin:$PATH\"\n";
} // namespace clWindowsTools
