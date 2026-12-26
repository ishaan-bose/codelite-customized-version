#pragma once

#include "clLibraryCatalog.hpp"
#include "codelite_exports.h"

#include <string>
#include <wx/string.h>

/// Which C and C++ libraries are on this computer already, and what the others would download. It only looks at
/// files, asks rpm on Fedora and openSUSE, and never uses the internet
namespace clLibraryState
{
/// The list of the libraries. It is read when it is needed for the first time
WXDLLIMPEXP_SDK const clLibraryCatalog& GetCatalog();

/// Is this package of Xmake or vcpkg on this computer? For example "fmt" or "vcpkg::muparser". With `configs`: is there
/// a copy with these switches?
WXDLLIMPEXP_SDK bool IsPackageInstalled(const std::string& package, const clCppLibrary::Configs& configs = {});

/// Is the library itself on this computer, so that a project can use it? `project`: the folder with xmake.lua
WXDLLIMPEXP_SDK bool IsInstalled(const clCppLibrary& library, const wxString& project);

/// Everything that a click on "Download and Add" would download
struct Download {
    double mb = 0;           ///< only the known sizes
    int unknown = 0;         ///< the number of downloads without a known size
    wxString from;           ///< the server of the library itself. Can be empty
    bool is_system = false;  ///< packages of the Linux system are missing, and these need the password of the user
    bool is_nothing = false; ///< everything is there
};
WXDLLIMPEXP_SDK Download GetDownload(const clCppLibrary& library, const wxString& project);
} // namespace clLibraryState
