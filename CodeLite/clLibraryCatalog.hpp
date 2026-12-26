#pragma once

#include "codelite_exports.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

/// One C or C++ library that the "Add Library" window offers. It comes from Runtime/cpp-libraries/cpp-libraries.json:
/// everything that is special about a library is written there, and not in the code
struct WXDLLIMPEXP_CL clCppLibrary {
    enum class Install {
        kAuto,   ///< CodeLite can install it
        kNone,   ///< part of the compiler or of the system
        kByHand, ///< the user has to do it
    };

    enum class Source {
        kXmake,
        kVcpkg,
        kSystem, ///< the package manager of the Linux system
    };

    std::string name;
    std::string description;
    std::string category;
    std::vector<std::string> headers;     ///< what stands between < > after #include
    std::vector<std::string> header_dirs; ///< folders that belong to this library only, for example "SFML/"
    Install install = Install::kByHand;
    std::string package;                      ///< for add_requires(), for example "fmt" or "vcpkg::muparser"
    std::vector<std::string> system_packages; ///< packages that must be there first, see UseSystem()
    std::string system;                       ///< "rpm" or "pacman". Empty: the names are the ones of Ubuntu
    bool system_copy = false;                 ///< use the copy of the system, and do not build another one
    std::vector<std::string> links;           ///< for add_syslinks()
    std::string note;
    int tier = 3;         ///< 1: very well known, 3: rarely used
    std::string only_for; ///< "linux", "windows", or empty
    std::string homepage;

    Source GetSource() const;
    /// The packages of the system, also the few programs that vcpkg itself needs
    std::vector<std::string> GetSystemPackages() const;
    /// The name for add_packages(): the package without "vcpkg::"
    std::string GetAlias() const;
};

/// The list of the libraries, and how big their downloads are
class WXDLLIMPEXP_CL clLibraryCatalog
{
public:
    struct Download {
        std::string package;
        std::string from;  ///< the server, may be empty
        double mb = -1;    ///< below 0: not known
        bool tool = false; ///< a program that is only needed to build, for example cmake
    };

    /// Read `folder`/cpp-libraries.json and `folder`/download-sizes.json. Libraries from `user_file` (it may not exist)
    /// are added, and replace the ones with the same name. Returns an empty string, or what is wrong
    std::string Load(const std::filesystem::path& folder, const std::filesystem::path& user_file = {});

    /// The list has the package names of Ubuntu. Change them with `folder`/system-packages.json into the ones of
    /// another system: "rpm" (Fedora, openSUSE) or "pacman" (Arch). A library of which the name is not known is then
    /// installed by hand. Call it once, after Load()
    void UseSystem(const std::filesystem::path& folder, const std::string& system);

    const std::vector<clCppLibrary>& GetLibraries() const { return m_libraries; }

    /// The libraries that fit to the words of the user, the best ones first. No text: all, the well known ones first
    std::vector<const clCppLibrary*> Search(const std::string& text) const;

    /// The libraries that have this header, for example "fmt/core.h", the well known ones first
    std::vector<const clCppLibrary*> FindByHeader(const std::string& header) const;

    /// What is downloaded for this library: itself first, then everything that it needs. Packages of the Linux system
    /// are not in it
    std::vector<Download> GetDownloads(const clCppLibrary& library) const;

private:
    struct Size {
        double mb = -1;
        std::string from;
        bool tool = false;
        std::vector<std::string> needs;
    };

    std::string LoadLibraries(const std::filesystem::path& file);

    std::vector<clCppLibrary> m_libraries;
    std::map<std::string, Size> m_sizes;
};
