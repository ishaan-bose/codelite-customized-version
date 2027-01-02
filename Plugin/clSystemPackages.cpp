#include "clSystemPackages.hpp"

#include "Platform/Platform.hpp"
#include "fileutils.h"

#include <algorithm>
#include <map>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/tokenzr.h>

namespace
{
using clSystemPackages::Manager;

const wxString kOsRelease = "/etc/os-release";

struct Known {
    Manager manager;
    const char* program;
    const char* install;
    const char* family;
    std::vector<wxString> systems; ///< ID or ID_LIKE in os-release
};

const std::vector<Known>& GetKnown()
{
    static const std::vector<Known> known = {
        {Manager::kApt, "apt-get", "sudo apt install", "apt", {"ubuntu", "debian"}},
        {Manager::kDnf, "dnf", "sudo dnf install", "rpm", {"fedora", "rhel", "centos"}},
        {Manager::kZypper, "zypper", "sudo zypper install", "rpm", {"suse", "opensuse"}},
        {Manager::kPacman, "pacman", "sudo pacman -S --needed", "pacman", {"arch"}},
        // Windows only, see GetManager(): its program is "pacman" too
        {Manager::kMsys2, "", "pacman -S --needed", "msys2", {}},
    };
    return known;
}

const Known* Find(Manager manager)
{
    const auto where = std::ranges::find(GetKnown(), manager, &Known::manager);
    return where == GetKnown().end() ? nullptr : &*where;
}

/// The value of a line like: ID_LIKE="ubuntu debian"
wxString GetValue(const wxString& os_release, const wxString& name)
{
    for (wxString line : ::wxStringTokenize(os_release, "\r\n", wxTOKEN_STRTOK)) {
        wxString value;
        if (line.StartsWith(name + "=", &value)) {
            value.Replace("\"", "");
            value.Replace("'", "");
            return value.Trim().Trim(false);
        }
    }
    return {};
}

wxString ReadOsRelease()
{
    wxString text;
    if (wxFileName::FileExists(kOsRelease)) {
        FileUtils::ReadFileContent(wxFileName(kOsRelease), text);
    }
    return text;
}

/// Only what is not the same everywhere
wxString GetPackages(const wxString& program, Manager manager)
{
    if (manager == Manager::kMsys2) {
        // The programs for the user are those of MinGW, the Unix tools are those of MSYS2
        static const std::map<wxString, wxString> mingw = {{"c++", "gcc"},
                                                           {"cc", "gcc"},
                                                           {"make", "make"},
                                                           {"clangd", "clang-tools-extra"},
                                                           {"clang-tidy", "clang-tools-extra"},
                                                           {"gdb", "gdb"},
                                                           {"git", "git"},
                                                           {"python3", "python"},
                                                           {"debugpy", "python-debugpy"}};
        const auto where = mingw.find(program);
        return where == mingw.end() ? program : "mingw-w64-ucrt-x86_64-" + where->second;
    }

    struct Names {
        const char* apt;
        const char* dnf;
        const char* zypper;
        const char* pacman;
    };
    static const std::map<wxString, Names> names = {
        {"c++", {"build-essential", "gcc-c++ make", "gcc-c++ make", "base-devel"}},
        {"cc", {"build-essential", "gcc make", "gcc make", "base-devel"}},
        {"make", {"build-essential", "make", "make", "base-devel"}},
        {"clangd", {"clangd", "clang-tools-extra", "clang-tools", "clang"}},
        {"clang-tidy", {"clang-tidy", "clang-tools-extra", "clang-tools", "clang"}},
        {"python3", {"python3", "python3", "python3", "python"}},
        {"debugpy", {"python3-debugpy", "", "python3-debugpy", "python-debugpy"}},
    };
    const auto where = names.find(program);
    if (where == names.end()) {
        return program;
    }
    switch (manager) {
    case Manager::kDnf:
        return where->second.dnf;
    case Manager::kZypper:
        return where->second.zypper;
    case Manager::kPacman:
        return where->second.pacman;
    default:
        return where->second.apt;
    }
}
} // namespace

Manager clSystemPackages::FindManager(const wxString& os_release, const std::vector<wxString>& programs)
{
    const auto has = [&](const Known& known) {
        return std::ranges::find(programs, wxString(known.program)) != programs.end();
    };
    // The system itself comes first: for example Fedora has a package "apt"
    const wxString ids = GetValue(os_release, "ID") + " " + GetValue(os_release, "ID_LIKE");
    for (const wxString& id : ::wxStringTokenize(ids, " ", wxTOKEN_STRTOK)) {
        for (const Known& known : GetKnown()) {
            if (has(known) && std::ranges::any_of(known.systems, [&](const wxString& name) {
                    return id == name || id.StartsWith(name + "-"); // opensuse-tumbleweed
                })) {
                return known.manager;
            }
        }
    }
    const auto where = std::ranges::find_if(GetKnown(), has);
    return where == GetKnown().end() ? Manager::kNone : where->manager;
}

Manager clSystemPackages::GetManager()
{
    static const Manager manager = [] {
#ifdef __WXGTK__
        std::vector<wxString> programs;
        for (const Known& known : GetKnown()) {
            if (ThePlatform->Which(known.program)) {
                programs.push_back(known.program);
            }
        }
        return FindManager(ReadOsRelease(), programs);
#elif defined(__WXMSW__)
        return Manager::kMsys2;
#else
        return Manager::kNone;
#endif
    }();
    return manager;
}

wxString clSystemPackages::GetFamily(Manager manager)
{
    const Known* known = Find(manager);
    return known ? wxString(known->family) : wxString();
}

wxString clSystemPackages::GetSystemName()
{
    static const wxString name = GetValue(ReadOsRelease(), "NAME");
    return name.empty() ? _("your system") : name;
}

wxString clSystemPackages::GetInstallPrefix(Manager manager)
{
    const Known* known = Find(manager);
    return known ? wxString(known->install) : wxString();
}

wxString clSystemPackages::GetInstallCommand(const std::vector<wxString>& programs, Manager manager)
{
    wxString command = GetInstallPrefix(manager);
    if (command.empty()) {
        return {};
    }
    wxArrayString packages;
    for (const wxString& program : programs) {
        for (const wxString& package : ::wxStringTokenize(GetPackages(program, manager), " ", wxTOKEN_STRTOK)) {
            if (packages.Index(package) == wxNOT_FOUND) {
                packages.Add(package);
            }
        }
    }
    if (packages.empty()) {
        return {}; // the system has no package for it
    }
    for (const wxString& package : packages) {
        command << " " << package;
    }
    return command;
}

wxString clSystemPackages::GetInstallHint(const std::vector<wxString>& programs)
{
    const wxString command = GetInstallCommand(programs);
    return command.empty() ? _("Install it with the software manager of your system.")
                           : _("Install it with:") + "\n\n" + command;
}
