// The actions of codelite-tools for Xmake projects and their libraries. Nothing here installs a library: the user does
// it in the "Add Library" window

#include "../../AgentGuard/Rules.hpp"
#include "AgentLibraries.hpp"
#include "AgentTools.hpp"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "Python/clPython.hpp"
#include "Rust/clCargoProject.hpp"
#include "Rust/clCrates.hpp"
#include "Xmake/clXmake.hpp"
#include "Xmake/clXmakeProject.hpp"
#include "clLibraryCatalog.hpp"
#include "clProcessLock.hpp"
#include "clSystemPackages.hpp"
#include "cl_standard_paths.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <wx/frame.h>
#include <wx/utils.h>
#include <wx/xrc/xmlres.h>

namespace
{
constexpr size_t kMaxFound = 12;

std::filesystem::path ToPath(const wxString& path) { return path.ToStdString(wxConvUTF8); }

/// The same list as in the "Add Library" window
const clLibraryCatalog& GetCatalog()
{
    static const clLibraryCatalog catalog = []() {
        clLibraryCatalog result;
        result.Load(ToPath(clStandardPaths::Get().GetDataDir() + "/cpp-libraries"),
                    ToPath(clStandardPaths::Get().GetUserDataDir() + "/cpp-libraries.json"));
        result.UseSystem(ToPath(clStandardPaths::Get().GetDataDir() + "/cpp-libraries"),
                         clSystemPackages::GetFamily().ToStdString());
        return result;
    }();
    return catalog;
}

/// The version in the .pc file of a library of the system. On other systems than Ubuntu they are found with it
std::string FindPkgConfig(const std::string& name)
{
    for (const char* folder : {"/usr/lib64/pkgconfig", "/usr/lib/pkgconfig", "/usr/share/pkgconfig"}) {
        std::ifstream file{std::filesystem::path(folder) / (name + ".pc")};
        for (std::string line; std::getline(file, line);) {
            if (line.starts_with("Version:")) {
                const size_t start = line.find_first_not_of(" \t", 8);
                return start == std::string::npos ? "unknown version" : line.substr(start);
            }
        }
    }
    return {};
}

struct Installed {
    AgentLibraries::List xmake;
    AgentLibraries::List vcpkg;
    AgentLibraries::List system;

    /// The version, or nothing when it is not installed
    std::string Find(const clCppLibrary& library) const
    {
        const auto find = [](const AgentLibraries::List& list, const std::string& name) {
            const auto where = list.find(name);
            return where == list.end() || where->second.empty() ? std::string() : *where->second.rbegin();
        };
        switch (library.GetSource()) {
        case clCppLibrary::Source::kXmake:
            return library.package.empty() ? std::string() : find(xmake, library.GetAlias());
        case clCppLibrary::Source::kVcpkg:
            return find(vcpkg, library.GetAlias());
        case clCppLibrary::Source::kSystem:
            if (!library.system.empty()) {
                return library.package.starts_with("pkgconfig::") ? FindPkgConfig(library.GetAlias()) : std::string();
            }
            return library.system_packages.empty() ? std::string() : find(system, library.system_packages.front());
        case clCppLibrary::Source::kCopy:
            break; // its files are in the project
        }
        return {};
    }
};

Installed ReadInstalled()
{
    const wxString vcpkg = clXmake::FindVcpkg() + "/installed/vcpkg/";
    Installed result;
    result.xmake =
        AgentLibraries::ReadXmake(ToPath(clProcessLock::GetRealPath(clXmake::GetGlobalFolder() + "/packages")));
    result.vcpkg = AgentLibraries::ReadStatusFile(ToPath(vcpkg + "status"));
    AgentLibraries::ReadStatusFolder(ToPath(vcpkg + "updates"), result.vcpkg);
    result.system = AgentLibraries::ReadStatusFile("/var/lib/dpkg/status");
    return result;
}

wxString ToWx(const std::string& text) { return wxString::FromUTF8(text); }

wxString Describe(const clCppLibrary& library, const Installed& installed)
{
    wxString text;
    text << "\"" << ToWx(library.name) << "\": " << ToWx(library.description);
    if (!library.headers.empty()) {
        text << ". #include <" << ToWx(library.headers.front()) << ">";
    }
    if (library.install == clCppLibrary::Install::kNone) {
        text << " (part of the compiler or of the system)";
    } else if (library.install == clCppLibrary::Install::kByHand) {
        text << " (the user has to install it by hand)";
    } else if (const std::string version = installed.Find(library); !version.empty()) {
        text << " (installed: " << ToWx(version) << ")";
    }
    return text;
}

bool IsRust() { return clCargoProject::Get().IsOpen() && !clXmakeProject::Get().IsOpen(); }
} // namespace

wxString AgentTools::GetXmakeStatus()
{
    wxString text =
        "This is an Xmake project (xmake.lua). CodeLite builds, cleans and runs it by itself, so do not set a "
        "command. New files in the folders that xmake.lua names are found by themselves. More: "
        "codelite-tools help xmake\n";
    const auto& info = clXmakeProject::Get().GetInfo();
    if (!info) {
        text << "xmake targets: not known yet, they are read when the project is built\n";
        return text;
    }
    for (const auto& target : info->targets) {
        text << "xmake target " << target.name << ": " << target.kind << ", " << target.sources.size() << " files"
             << (target.is_default ? "" : ", not built by default") << (target.file.empty() ? "" : ", ") << target.file
             << "\n";
    }
    for (const wxString& library : info->missing) {
        text << "library that is not installed yet: " << library << "\n";
    }
    return text;
}

std::optional<AgentTools::Reply> AgentTools::DoLibraries(const Request& request)
{
    if (IsRust()) {
        return GetCrates(request);
    }
    if (IsPythonProject()) {
        return GetPythonLibraries(request);
    }
    const wxString action = request.args.size() > 1 ? request.args[1] : wxString();
    if (action == "installed" && request.args.size() == 2) {
        const Installed installed = ReadInstalled();
        wxString text;
        const auto add = [&text](const std::string& name, const std::set<std::string>& versions, const char* from) {
            text << ToWx(name);
            for (const auto& version : versions) {
                text << " " << ToWx(version);
            }
            text << " (" << from << ")\n";
        };
        for (const auto& [name, versions] : installed.xmake) {
            add(name, versions, "Xmake");
        }
        for (const auto& [name, versions] : installed.vcpkg) {
            add(name, versions, "vcpkg");
        }
        // The system has thousands of packages: only the ones that the "Add Library" window knows
        std::set<std::string> shown;
        for (const auto& library : GetCatalog().GetLibraries()) {
            if (library.GetSource() == clCppLibrary::Source::kSystem && !library.system_packages.empty()) {
                if (!library.system.empty()) {
                    const std::string version = installed.Find(library);
                    if (!version.empty() && shown.insert(library.GetAlias()).second) {
                        add(library.GetAlias(), {version}, "system");
                    }
                    continue;
                }
                const std::string& name = library.system_packages.front();
                const auto where = installed.system.find(name);
                if (where != installed.system.end() && shown.insert(name).second) {
                    add(name, where->second, "system");
                }
            }
        }
        return Reply{true, text.empty() ? wxString("No libraries are installed yet.") : text};
    }
    if (action == "find" && request.args.size() > 2) {
        const auto found = GetCatalog().Search(JoinFrom(request.args, 2).ToStdString(wxConvUTF8));
        if (found.empty()) {
            return Reply{true, "Nothing found in the list of CodeLite. Try one other word."};
        }
        const Installed installed = ReadInstalled();
        wxString text;
        for (size_t i = 0; i < std::min(found.size(), kMaxFound); ++i) {
            text << Describe(*found[i], installed) << "\n";
        }
        if (found.size() > kMaxFound) {
            text << "(" << found.size() - kMaxFound << " more, use more words)\n";
        }
        text << "To suggest one to the user: codelite-tools add-library \"<name>\" \"<reason>\"\n";
        return Reply{true, text};
    }
    return Refuse("Use: codelite-tools libraries find <words>, or: codelite-tools libraries installed");
}

std::optional<AgentTools::Reply> AgentTools::DoAddLibrary(const Request& request)
{
    const wxString name = request.args.size() > 1 ? request.args[1] : wxString();
    if (name.empty()) {
        return Refuse("Use: codelite-tools add-library \"<name>\" \"<reason>\"");
    }
    if (IsRust()) {
        return clCrates::IsValidName(name.ToStdString(wxConvUTF8))
                   ? SuggestLibrary(request, name, "suggest_crate")
                   : Refuse("This is not a name of crates.io. Use only the name, without a version.");
    }
    if (IsPythonProject()) {
        return clPython::IsValidName(name.ToStdString(wxConvUTF8))
                   ? SuggestLibrary(request, name, "add_pypi")
                   : Refuse("This is not a name of pypi.org. Use only the name, without a version.");
    }
    if (!clXmakeProject::Get().IsOpen()) {
        return Refuse("This works only in an Xmake project (a folder with xmake.lua) or a Rust project (Cargo.toml). "
                      "See: codelite-tools help "
                      "install-packages");
    }
    // The complete name, or the name of the package
    const auto& libraries = GetCatalog().GetLibraries();
    auto library = std::ranges::find_if(
        libraries, [&name](const clCppLibrary& entry) { return ToWx(entry.name).CmpNoCase(name) == 0; });
    if (library == libraries.end()) {
        library = std::ranges::find_if(libraries, [&name](const clCppLibrary& entry) {
            return !entry.package.empty() &&
                   (ToWx(entry.package).CmpNoCase(name) == 0 || ToWx(entry.GetAlias()).CmpNoCase(name) == 0);
        });
    }
    if (library == libraries.end()) {
        return Refuse("The list of CodeLite has no library with this name. Search for it: codelite-tools libraries "
                      "find <words>");
    }
    if (library->install == clCppLibrary::Install::kNone) {
        return Refuse("Nothing to add: this is a part of the compiler or of the system. " + ToWx(library->note));
    }
    if (library->install == clCppLibrary::Install::kByHand) {
        return Refuse("CodeLite cannot install this library. Tell the user what to do: " + ToWx(library->note));
    }
    return SuggestLibrary(request, ToWx(library->name), "suggest_library");
}

bool AgentTools::IsPythonProject()
{
    const auto& workspace = clFileSystemWorkspace::Get();
    return workspace.IsOpen() && !clXmakeProject::Get().IsOpen() && clPython::IsProject(workspace.GetDir());
}

AgentTools::Reply AgentTools::GetPythonLibraries(const Request& request)
{
    const wxString action = request.args.size() > 1 ? request.args[1] : wxString();
    if (action == "installed" && request.args.size() == 2) {
        wxString text;
        for (const auto& [name, version] : clPython::ReadInstalled(clFileSystemWorkspace::Get().GetDir())) {
            text << wxString::FromUTF8(name) << " " << wxString::FromUTF8(version) << "\n";
        }
        return {true, text.empty() ? wxString("The environment of this project has no libraries yet.") : text};
    }
    if (action == "find") {
        return Refuse(
            "For Python, CodeLite has no list of its own: the libraries are the ones of pypi.org. Suggest one "
            "with its exact name: codelite-tools add-library \"<name>\" \"<reason>\". The user sees its "
            "description, version and size before anything happens.");
    }
    return Refuse("Use: codelite-tools libraries installed");
}

AgentTools::Reply AgentTools::SuggestLibrary(const Request& request, const wxString& name, const wxString& command)
{
    // The user can be about to press the button for another library
    const wxWindow* window = wxWindow::FindWindowByName("AddLibraryDlg");
    const wxWindow* python = wxWindow::FindWindowByName("AddPythonDlg");
    if ((window != nullptr && window->IsShown()) || (python != nullptr && python->IsShown())) {
        return Refuse(
            "The Add Library window is already open. Wait until the user closed it, or tell the user the name "
            "of the library in the chat.");
    }
    wxString why;
    if (!MayOpenWindow(why)) {
        return Refuse(why);
    }
    wxCommandEvent event(wxEVT_MENU, wxXmlResource::GetXRCID(command));
    event.SetString(name);
    event.SetEventObject(EventNotifier::Get()->TopFrame());
    EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
    const wxString reason =
        wxString::FromUTF8(AgentRules::MakeVisible(JoinFrom(request.args, 2).Left(300).ToStdString(wxConvUTF8), false));
    if (!reason.empty()) {
        clGetManager()->SetStatusMessage(_("The AI says: ") + reason, 30);
    }
    return {true,
            "The Add Library window is open, with this library selected (if it exists). Nothing is installed: the user "
            "decides, and the window then adds it to xmake.lua, Cargo.toml or pyproject.toml, so do not add it "
            "yourself. Tell the user "
            "in the chat "
            "why you suggest it, and go on when the user says that it is installed."};
}
