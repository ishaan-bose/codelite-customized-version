#include "clLibraryState.hpp"

#include "Platform/Platform.hpp"
#include "clSystemPackages.hpp"
#include "clXmake.hpp"
#include "clXmakeProject.hpp"
#include "cl_standard_paths.h"
#include "file_logger.h"
#include "fileutils.h"

#include <algorithm>
#include <map>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/time.h>
#include <wx/utils.h>

namespace
{
wxString ToWx(const std::string& text) { return wxString::FromUTF8(text); }

/// The answer of rpm, kept for some seconds: this is asked again and again while the user types
bool IsRpmInstalled(const wxString& name)
{
    struct Answer {
        bool is_installed = false;
        wxLongLong time;
    };
    static std::map<wxString, Answer> answers;
    Answer& answer = answers[name];
    const wxLongLong now = wxGetUTCTimeMillis();
    if (!answer.is_installed && now - answer.time > 10000) {
        const wxString file = name.StartsWith("/") ? name : wxString();
        wxArrayString output;
        wxArrayString errors;
        answer.is_installed =
            (!file.empty() && wxFileExists(file)) ||
            ::wxExecute("rpm -q --whatprovides \"" + name + "\"", output, errors, wxEXEC_SYNC | wxEXEC_NOEVENTS) == 0;
        answer.time = now;
    }
    return answer.is_installed;
}

/// Is this package of the system installed?
bool IsSystemPackageInstalled(const std::string& name)
{
    const wxString family = clSystemPackages::GetFamily();
    if (family == "rpm") {
        return IsRpmInstalled(ToWx(name));
    }
    if (family == "pacman") {
        // A folder like fmt-11.0.2-1
        return !wxFindFirstFile("/var/lib/pacman/local/" + ToWx(name) + "-[0-9]*", wxDIR).empty();
    }
    // dpkg keeps a list of the files of each package
    const wxString file = "/var/lib/dpkg/info/" + ToWx(name);
    return wxFileExists(file + ".list") || !wxFindFirstFile(file + ":*.list").empty();
}

/// The manifest has a line such as "        asio = true," for each switch
bool HasConfigs(const wxString& manifest, const clCppLibrary::Configs& configs)
{
    wxString text;
    if (!FileUtils::ReadFileContent(manifest, text)) {
        return false;
    }
    text = text.Mid(std::max(text.Find("\n    configs = {"), 0));
    text.Truncate(std::max(text.Find("\n    }"), 0));
    text << ",";
    text.Replace("\n", ",\n"); // the last line has no comma
    return std::ranges::all_of(configs, [&](const auto& item) {
        const auto* list = std::get_if<std::string>(&item.second);
        const wxString value =
            list ? "\"" + ToWx(*list) + "\"" : wxString(std::get<bool>(item.second) ? "true" : "false");
        return text.Contains(" " + ToWx(item.first) + " = " + value + ",");
    });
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
        const std::string error = result.Load(to_path(clStandardPaths::Get().GetDataDir() + "/cpp-libraries"),
                                              to_path(clStandardPaths::Get().GetUserDataDir() + "/cpp-libraries.json"));
        result.UseSystem(to_path(clStandardPaths::Get().GetDataDir() + "/cpp-libraries"),
                         clSystemPackages::GetFamily().ToStdString());
        if (!error.empty()) {
            clWARNING() << "The list of C++ libraries has a mistake:" << ToWx(error) << endl;
        }
        return result;
    }();
    return catalog;
}

bool clLibraryState::IsPackageInstalled(const std::string& package, const clCppLibrary::Configs& configs)
{
    if (package.empty()) {
        return false;
    }
    if (package.starts_with("vcpkg::")) {
        const std::string name = package.substr(7, package.find('[') - 7);
        const wxString vcpkg = clXmake::FindVcpkg();
#ifdef __WXMSW__
        const wxString triplet = "x64-mingw-static"; // see install-library.sh
#else
        const wxString triplet = "x64-linux";
#endif
        return !vcpkg.empty() && wxDirExists(vcpkg + "/installed/" + triplet + "/share/" + ToWx(name));
    }
    // Xmake keeps a package in ~/.xmake/packages/f/fmt/VERSION/HASH/manifest.txt
    const wxString folder =
        clXmake::GetGlobalFolder() + "/packages/" + wxString(wxTolower(wxUniChar(package[0]))) + "/" + ToWx(package);
    if (!wxDirExists(folder)) {
        return false;
    }
    if (configs.empty()) {
        return !wxDir::FindFirst(folder, "manifest.txt").empty();
    }
    // Each combination of switches is a copy of its own
    wxArrayString manifests;
    wxDir::GetAllFiles(folder, &manifests, "manifest.txt");
    return std::ranges::any_of(manifests, [&](const wxString& file) { return HasConfigs(file, configs); });
}

bool clLibraryState::IsInstalled(const clCppLibrary& library, const wxString& project)
{
    if (library.install == clCppLibrary::Install::kNone) {
        return true;
    }
    if (library.GetSource() == clCppLibrary::Source::kSystem) {
        return HasSystemPackages(library);
    }
    if (library.GetSource() == clCppLibrary::Source::kCopy) {
        return !project.empty() && wxDirExists(project + "/" + ToWx(library.GetCopyFolder()));
    }
    // Xmake knows better than the folders: after a change of xmake.lua the package may have to be built again
    return !clXmakeProject::Get().IsMissing(project, library.package) &&
           IsPackageInstalled(library.package, library.configs);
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
    if (source != clCppLibrary::Source::kSystem && source != clCppLibrary::Source::kCopy &&
        !IsInstalled(library, project)) {
        // The same sizes as in the "Add Library" window: these two are downloaded only once
        if (!wxDirExists(clXmake::GetGlobalFolder() + "/repositories/xmake-repo")) {
            add(45);
        }
        if (source == clCppLibrary::Source::kVcpkg && clXmake::FindVcpkg().empty()) {
            add(90);
        }
    }
    const auto downloads = GetCatalog().GetDownloads(library);
    if (!downloads.empty()) {
        result.from = ToWx(downloads[0].from);
    }
    for (const auto& download : downloads) {
        const bool is_there =
            &download == &downloads[0] ? IsInstalled(library, project) : IsPackageInstalled(download.package);
        if (!is_there && !(download.tool && ThePlatform->Which(ToWx(download.package)))) {
            add(download.mb);
        }
    }
    result.is_nothing = !result.is_system && result.mb == 0 && result.unknown == 0;
    return result;
}
