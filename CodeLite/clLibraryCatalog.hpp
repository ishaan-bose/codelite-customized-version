#pragma once

#include "codelite_exports.h"

#include <filesystem>
#include <map>
#include <string>
#include <variant>
#include <vector>

/// One C or C++ library that the "Add Library" window offers. It comes from Runtime/cpp-libraries/cpp-libraries.json:
/// everything that is special about a library is written there, and not in the code
struct WXDLLIMPEXP_CL clCppLibrary {
    /// The switches of a package: on or off, or a list with commas such as "s3,sqs"
    using Configs = std::map<std::string, std::variant<bool, std::string>>;

    /// Something that the user can switch on, for example one window system of Dear ImGui
    struct Part {
        std::string name;
        std::vector<std::string> headers; ///< a missing header switches the part on
        bool is_default = false;
        Configs configs;
        std::vector<std::string> target_lines;
        std::vector<std::string> system_packages;
        std::vector<std::string> needs; ///< more packages that are downloaded
    };

    enum class Install {
        kAuto,   ///< CodeLite can install it
        kNone,   ///< part of the compiler or of the system
        kByHand, ///< the user has to do it
    };

    enum class Source {
        kXmake,
        kVcpkg,
        kSystem, ///< the package manager of the Linux system
        kCopy,   ///< files that are copied into the project
    };

    std::string name;
    std::string description;
    std::string category;
    std::vector<std::string> headers;     ///< what stands between < > after #include
    std::vector<std::string> header_dirs; ///< folders that belong to this library only, for example "SFML/"
    Install install = Install::kByHand;
    /// For add_requires(), for example "fmt" or "vcpkg::muparser". Empty: no package manager is needed
    std::string package;
    Configs configs;
    std::vector<Part> parts;
    std::vector<std::string> needs; ///< more packages that are downloaded because of the switches
    /// More lines for the target. The first one tells if a project uses the library, see clXmakeFile::HasLibrary()
    std::vector<std::string> target_lines;
    std::vector<std::string> part_lines; ///< those of target_lines that come from ticked parts: all of them are needed
    /// Lines above the targets, for example the description of a package that Xmake does not know. The first one is
    /// the call that is searched in xmake.lua, for example package("tensorflow-c")
    std::vector<std::string> root_lines;
    /// CodeLite copies the files of the library into this folder in "libs" of the project. See
    /// clLibraryCatalog::GetCopy()
    std::string copy;
    std::vector<std::string> system_packages; ///< packages that must be there first, see UseSystem()
    std::string system;                       ///< "rpm", "pacman" or "msys2". Empty: the names are the ones of Ubuntu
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
    /// The same library with these parts switched on. The numbers are positions in `parts`
    clCppLibrary WithParts(const std::vector<size_t>& chosen) const;
    /// The parts to begin with. `header`: the header that is missing, or empty
    std::vector<size_t> GetFirstParts(const std::string& header) const;
    /// The folder of a library that is copied, for example "libs/ctpl"
    std::string GetCopyFolder() const { return "libs/" + copy; }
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

    /// One file of a library that is copied into the project
    struct CopiedFile {
        std::string url;
        std::string path; ///< in the folder of the library
        std::string sha256;
    };

    /// The files of a library that is copied, always the same version
    struct Copy {
        std::vector<CopiedFile> files;
        double mb = 0;
        std::string from;
    };

    /// Read `folder`/cpp-libraries.json, `folder`/download-sizes.json and `folder`/copied-files.json. Libraries from
    /// `user_file` (it may not exist) are added, and replace the ones with the same name. Returns an empty string, or
    /// what is wrong
    std::string Load(const std::filesystem::path& folder, const std::filesystem::path& user_file = {});

    /// Take the ready versions of `folder`/linux-libraries.json ("apt", "rpm", "pacman") or of
    /// `folder`/windows-libraries.json ("msys2", Windows). The list has the package names of Ubuntu: for "rpm" (Fedora,
    /// openSUSE), "pacman" (Arch) and "msys2" they are changed with `folder`/system-packages.json, and a library of
    /// which the name is not known is then installed by hand. Call it once, after Load()
    void UseSystem(const std::filesystem::path& folder, const std::string& system);

    const std::vector<clCppLibrary>& GetLibraries() const { return m_libraries; }

    /// The libraries that fit to the words of the user, the best ones first. No text: all, the well known ones first
    std::vector<const clCppLibrary*> Search(const std::string& text) const;

    /// The libraries that have this header, for example "fmt/core.h", the well known ones first
    std::vector<const clCppLibrary*> FindByHeader(const std::string& header) const;

    /// What is downloaded for this library: itself first, then everything that it needs. Packages of the Linux system
    /// are not in it
    std::vector<Download> GetDownloads(const clCppLibrary& library) const;

    /// nullptr: CodeLite does not know the files of this library
    const Copy* GetCopy(const clCppLibrary& library) const;

private:
    struct Size {
        double mb = -1;
        std::string from;
        bool tool = false;
        std::vector<std::string> needs;
    };

    std::string LoadLibraries(const std::filesystem::path& file);
    std::string LoadCopies(const std::filesystem::path& file);

    std::vector<clCppLibrary> m_libraries;
    std::map<std::string, Size> m_sizes;
    std::map<std::string, Copy> m_copies;
};
