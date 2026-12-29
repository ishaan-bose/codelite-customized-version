#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "clFileSystemEvent.h"
#include "clWorkspaceEvent.hpp"
#include "clXmake.hpp"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <optional>
#include <wx/event.h>
#include <wx/timer.h>

/// The open folder workspace, when it is an Xmake project. It gives the workspace what the user did not fill in: the
/// commands to build, and the program to start. It also keeps compile_commands.json up to date for clangd.
///
/// Reading a project runs the code in its xmake.lua. So a project that CodeLite did not create is only read after a
/// question, or when the user builds it. Reading never uses the internet, and libraries are only downloaded after a
/// question.
class WXDLLIMPEXP_SDK clXmakeProject : public wxEvtHandler
{
public:
    static clXmakeProject& Get();
    void Initialise();

    /// Is the open folder workspace an Xmake project?
    bool IsOpen() const;
    /// The same, and the user did not enter an own build command / an own program in the settings of the workspace
    bool HasBuildCommand() const;
    bool HasProgram() const;

    /// The targets and the missing libraries. Empty: the project was not read yet
    const std::optional<clXmake::Info>& GetInfo() const { return m_info; }

    /// Did Xmake say that it has to download or build this package before the project in `folder` can be built? A copy
    /// of the package on this computer is not enough: each combination of settings in xmake.lua needs its own build
    bool IsMissing(const wxString& folder, const std::string& package) const;

    /// The program to start. Empty: it is not known, or the project has only libraries
    wxString GetProgram() const;
    /// The files that all programs of the project are built into
    wxArrayString GetPrograms() const;

    /// Build ("build") or clean ("clean") the project. It ends with wxEVT_BUILD_ENDED or wxEVT_BUILD_NOT_STARTED
    void Build(const wxString& target);
    /// The project is read before the build. This is a part of the build for the user
    bool IsPreparingBuild() const { return !m_waiting_target.empty(); }
    void StopPreparing();
    /// Did the last build work? The text of the output does not always tell it
    bool IsLastBuildOk() const;
    /// Only in the events at the end of a build: a build of this project ended, and it did not work
    bool IsBuildFailed() const { return m_is_building && !IsLastBuildOk(); }

    /// Does this file belong to a target of the project?
    bool HasSource(const wxString& filename) const;

    /// Read the project again. Without an Xmake, and for a project that nobody trusts yet, this does nothing
    void Update();
    /// The user made this project, or wants to run its code
    static void Trust(const wxString& folder);

    /// Ask before the code of a project runs that the user never trusted. True: it is trusted now
    static bool ConfirmTrust(wxWindow* parent, const wxString& folder);

private:
    clXmakeProject();
    ~clXmakeProject() override = default;

    void Read();
    void ReadEnded();
    void StartBuild(const wxString& target);
    void NotStarted();
    bool WriteScripts() const;
    wxString GetFolder() const;
    wxString GetMode() const;
    void ReportNewFiles();
    bool IsStale() const;

    void OnReadOutput(clProcessEvent& event);
    void OnReadTerminated(clProcessEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnWorkspaceLoaded(clWorkspaceEvent& event);
    void OnWorkspaceClosed(clWorkspaceEvent& event);
    void OnFileSaved(clCommandEvent& event);
    void OnFilesCreated(clFileSystemEvent& event);
    void OnFilesChanged(clFileSystemEvent& event);
    void OnBuildEnded(clBuildEvent& event);
    void OnSetupDone(clCommandEvent& event);
    void OnReadButton(wxCommandEvent& event);

    static bool IsTrusted(const wxString& folder);

    std::optional<clXmake::Info> m_info;
    IProcess* m_process = nullptr;
    wxTimer m_timer;        // waits a moment after a change, because changes often come in groups
    bool m_is_stale = true; // something changed after the last time that the project was read
    wxString m_read_mode;   // the mode of m_info
    time_t m_read_time = 0; // the time of xmake.lua when it was read
    time_t m_compile_commands_time = 0;
    wxString m_waiting_target; // build this when the project was read
    bool m_is_building = false;
    wxString m_accepted; // the libraries that the user wanted to download
    wxArrayString m_new_files;
};

/// The user asked for a build, but it did not start. For example, a question was answered with "Cancel"
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_BUILD_NOT_STARTED, clBuildEvent);
/// Xmake was installed
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_XMAKE_SETUP_DONE, clCommandEvent);
