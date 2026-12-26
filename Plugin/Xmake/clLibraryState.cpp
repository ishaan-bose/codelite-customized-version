#include "clLibraryState.hpp"

#include "Platform/Platform.hpp"
#include "clXmake.hpp"
#include "cl_standard_paths.h"
#include "file_logger.h"

#include <algorithm>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/utils.h>

namespace
{
wxString ToWx(const std::string& text) { return wxString::FromUTF8(text); }

/// Is this package of Ubuntu installed? dpkg keeps a list of the files of each one
bool IsSystemPackageInstalled(const std::string& name)
{
    const wxString file = "/var/lib/dpkg/info/" + ToWx(name);
    return wxFileExists(file + ".list") || !wxFindFirstFile(file + ":*.list").empty();
}

bool HasSystemPackages(const clCppLibrary& library)
{
    // The system of another computer has other names. Then the "Add Library" window tells what to do
    return std::ranges::all_of(library.GetSystemPackages(), IsSystemPackageInstalled);
}
} // namespace

const clLibraryCatalog& clLibraryState::GetCatalog()
{
    static const clLibraryCatalog catalog = [] {
        const auto to_path = [](const wxString& path) { return std::filesystem::path(path.ToStdString(wxConvUTF8)); };
        clLibraryCatalog result;
        const std::string error =
            result.Load(to_path(clStandardPaths::Get().GetDataDir() + "/cpp-libraries"),
                        to_path(clStandardPaths::Get().GetUserDataDir() + "/cpp-libraries.json"));
        if (!error.empty()) {
            clWARNING() << "The list of C++ libraries has a mistake:" << ToWx(error) << endl;
        }
        return result;
    }();
    return catalog;
}

bool clLibraryState::IsPackageInstalled(const std::string& package)
{
    if (package.empty()) {
        return false;
    }
    if (package.starts_with("vcpkg::")) {
        const std::string name = package.substr(7, package.find('[') - 7);
        const wxString vcpkg = clXmake::FindVcpkg();
        return !vcpkg.empty() && wxDirExists(vcpkg + "/installed/x64-linux/share/" + ToWx(name));
    }
    // Xmake keeps a package in ~/.xmake/packages/f/fmt/VERSION/HASH/manifest.txt
    const wxString folder =
        wxGetHomeDir() + "/.xmake/packages/" + wxString(wxTolower(wxUniChar(package[0]))) + "/" + ToWx(package);
    return wxDirExists(folder) && !wxDir::FindFirst(folder, "manifest.txt").empty();
}

bool clLibraryState::IsInstalled(const clCppLibrary& library, const wxString& project)
{
    wxUnusedVar(project);
    if (library.install == clCppLibrary::Install::kNone) {
        return true;
    }
    if (library.GetSource() == clCppLibrary::Source::kSystem) {
        return HasSystemPackages(library);
    }
    return IsPackageInstalled(library.package);
}

clLibraryState::Download clLibraryState::GetDownload(const clCppLibrary& library, const wxString& project)
{
    Download result;
    result.is_system = !HasSystemPackages(library);
    const auto add = [&](double mb) {
        if (mb < 0) {
            ++result.unknown;
        } else {
            result.mb += mb;
        }
    };

    const auto source = library.GetSource();
    if (source != clCppLibrary::Source::kSystem && !IsInstalled(library, project)) {
        // The same sizes as in the "Add Library" window: these two are downloaded only once
        if (!wxDirExists(wxGetHomeDir() + "/.xmake/repositories/xmake-repo")) {
            add(45);
        }
        if (source == clCppLibrary::Source::kVcpkg &&
            !wxFileName::IsFileExecutable(clXmake::FindVcpkg() + "/vcpkg")) {
            add(90);
        }
    }
    const auto downloads = GetCatalog().GetDownloads(library);
    if (!downloads.empty()) {
        result.from = ToWx(downloads[0].from);
    }
    for (const auto& download : downloads) {
        if (!IsPackageInstalled(download.package) && !(download.tool && ThePlatform->Which(ToWx(download.package)))) {
            add(download.mb);
        }
    }
    result.is_nothing = !result.is_system && result.mb == 0 && result.unknown == 0;
    return result;
}
