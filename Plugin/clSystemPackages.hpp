#pragma once

#include "codelite_exports.h"

#include <vector>
#include <wx/string.h>

/// The package manager of this Linux: Ubuntu and Debian (apt), Fedora (dnf), Arch (pacman), openSUSE (zypper), and the
/// systems that are made from them. On Windows it is the pacman of MSYS2, which needs no password. CodeLite never runs
/// these commands: it shows them, and the user starts them
namespace clSystemPackages
{
enum class Manager { kNone, kApt, kDnf, kZypper, kPacman, kMsys2 };

WXDLLIMPEXP_SDK Manager GetManager();

/// Which one is it? `os_release` is the text of /etc/os-release, and `programs` are the package managers that are there
WXDLLIMPEXP_SDK Manager FindManager(const wxString& os_release, const std::vector<wxString>& programs);

/// How the lists in Runtime/cpp-libraries and Runtime/rust-libraries call it: "apt", "rpm", "pacman", "msys2", or ""
/// for others
WXDLLIMPEXP_SDK wxString GetFamily(Manager manager = GetManager());

/// The name of the system for the user, for example "Ubuntu" or "Fedora Linux"
WXDLLIMPEXP_SDK wxString GetSystemName();

/// The start of the command: "sudo apt install". Empty for an unknown system
WXDLLIMPEXP_SDK wxString GetInstallPrefix(Manager manager = GetManager());

/// The command that installs programs. They are named as they are called: "gdb", "clangd", "curl"..., and "c++", "cc"
/// (the compilers), "python3", "debugpy". Empty for an unknown system
WXDLLIMPEXP_SDK wxString GetInstallCommand(const std::vector<wxString>& programs, Manager manager = GetManager());

/// "Install it with:" and the command, or a text without a command for an unknown system
WXDLLIMPEXP_SDK wxString GetInstallHint(const std::vector<wxString>& programs);
} // namespace clSystemPackages
