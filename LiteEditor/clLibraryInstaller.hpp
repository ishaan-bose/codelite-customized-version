#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "Xmake/clXmake.hpp"
#include "cl_command_event.h"

#include <vector>
#include <wx/arrstr.h>
#include <wx/event.h>
#include <wx/string.h>

/// The system packages were checked, see clLibraryInstaller::GetSystemPackages()
wxDECLARE_EVENT(wxEVT_LIBRARY_SYSTEM_CHECKED, clCommandEvent);
/// A new part of the work starts. GetString() is "vcpkg" or "install"
wxDECLARE_EVENT(wxEVT_LIBRARY_INSTALL_STEP, clCommandEvent);
/// GetString() is text for the user
wxDECLARE_EVENT(wxEVT_LIBRARY_INSTALL_OUTPUT, clCommandEvent);
/// GetInt() is 1 when the library is installed
wxDECLARE_EVENT(wxEVT_LIBRARY_INSTALL_DONE, clCommandEvent);

/// Runs the scripts in Runtime/cpp-libraries for the "Add Library" window. The events go to `owner`.
/// Nothing here uses sudo: system packages are installed by the user, in a terminal
class clLibraryInstaller : public wxEvtHandler
{
public:
    struct SystemPackages {
        wxArrayString missing;
        int count = 0;       ///< how many packages are installed, with everything that they need. 0: not known
        double download = 0; ///< MB
        double disk = 0;     ///< MB
        wxString error;      ///< "no-apt": CodeLite does not know the package manager of this system
    };

    struct Job {
        wxString project; ///< the folder with xmake.lua
        wxString line;    ///< the add_requires() line of the library
        wxString vcpkg;   ///< the folder of vcpkg, or empty when it is not needed
        bool write_compile_commands = false;
    };

    explicit clLibraryInstaller(wxEvtHandler* owner);
    ~clLibraryInstaller() override;

    /// Find out which packages are missing. `missing_only`: quicker, without the sizes
    void CheckSystemPackages(const std::vector<std::string>& packages, bool missing_only = false);
    const SystemPackages& GetSystemPackages() const { return m_system; }

    /// The command for a terminal. It writes "sudo apt install ..." (or the one of this system) and waits for the user
    static wxString GetSystemInstallCommand(const std::vector<std::string>& packages);

    void Install(const Job& job);
    bool IsInstalling() const { return m_install != nullptr; }
    void Stop();

    /// The folder with the lists and the scripts
    static wxString GetFolder();
    /// The vcpkg that Xmake uses, or the place for a new one
    static wxString GetVcpkgFolder();

private:
    bool StartInstall(const wxString& folder, clXmake::Install what, size_t flags);
    static wxString GetScript(const wxString& name);
    void OnOutput(clProcessEvent& event);
    void OnTerminated(clProcessEvent& event);
    void ReadCheck();
    void ReadInstallLines(bool is_end);
    void Send(wxEventType type, const wxString& text = wxEmptyString, int value = 0);

    wxEvtHandler* m_owner = nullptr;
    IProcess* m_check = nullptr;
    wxString m_check_output;
    IProcess* m_install = nullptr;
    wxString m_install_output; ///< the last line, as long as it is not complete
    bool m_is_ok = false;
    wxString m_completion_project; ///< write compile_commands.json for this project at the end
    wxString m_vcpkg;
    SystemPackages m_system;
};
