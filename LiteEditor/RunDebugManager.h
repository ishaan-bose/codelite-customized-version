#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "RunConfigurationDlg.h"
#include "RunDebug/SourceScan.hpp"
#include "cl_command_event.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <map>
#include <wx/event.h>
#include <wx/filename.h>
#include <wx/timer.h>
#include <wx/weakref.h>

class clEditor;

/// Sent (with ProcessEvent) by an editor when its "run" icon is clicked. GetFileName() and GetLineNumber() are set
wxDECLARE_EVENT(wxEVT_EDITOR_RUN_ICON_CLICKED, clEditorEvent);

/// Builds, runs and debugs the current C, C++, Rust or Python file, without a project. Also owns the "run" icon next to
/// main() and the tests of Rust and the commands that were added for the debugger
class RunDebugManager : public wxEvtHandler
{
public:
    enum class Action { BUILD, RUN, DEBUG };

    RunDebugManager();
    ~RunDebugManager() override;

    /// Does `action` work on the current file? The file must have a language that we can run, and one of these is true:
    /// - there is no workspace
    /// - the workspace is a folder without a program (or a build command)
    /// - run and debug only: the file is a program (or any Python file) that is in no project of the workspace
    /// - the user selected "Current file" in the run configurations
    bool IsCurrentFileMode(Action action) const;

    /// Is a single file being compiled?
    bool IsBuilding() const { return m_process != nullptr; }

    /// Start an action on the current file. Return false when this is not the current file mode: the caller should
    /// continue with the project
    bool Start(Action action);

    /// In a Python project with no code file in front, for example pyproject.toml: open main.py, so that F5 and
    /// Ctrl+F5 start it
    void OpenPythonMain();

    /// The tests of the Python project that is open. False: no Python project is open
    bool RunAllTests();

private:
    struct Session;
    /// `test`: start only this test of the file (Rust)
    bool DoStart(clEditor* editor, Action action, const wxString& test = wxEmptyString);
    /// Empty: there is no compiler
    wxArrayString GetCompileCommand(const Session& session, wxString* toolchain) const;
    /// When this file is a part of a Cargo project that is not open, it does not build alone: offer to open the project
    bool OfferProject(const wxString& filename);
    void StartTest(clEditor* editor, const wxString& test, bool debug);
    void DoRun();
    void DoDebug();
    bool HasBreakpoints(const wxString& filename) const;
    wxString GetWorkingDirectory() const;

    void Load();
    void Save() const;
    RunConfiguration GetConfiguration(const wxString& filename) const;

    void UpdateRunIcon(clEditor* editor);
    void UpdateRunIconOfActiveEditor();

    // commands
    void OnRunConfigurations(wxCommandEvent& event);
    /// When this file is a part of the open Xmake or Cargo project: run this command for the project
    bool StartProjectOfFile(const char* command);
    void OnRunFile(wxCommandEvent& event);
    /// Build the current C or C++ file with the run time checks of the compiler, and run it
    void OnRunSafetyChecks(wxCommandEvent& event);
    void OnDebugFile(wxCommandEvent& event);
    void OnLogpoint(wxCommandEvent& event);
    void OnHitCount(wxCommandEvent& event);
    void OnToggleStepMyCode(wxCommandEvent& event);
    void OnToggleInlineValues(wxCommandEvent& event);
    void SetStepMyCodeOnly(bool b);
    void SetInlineValues(bool b);

    // events
    void OnBuildOutput(clProcessEvent& event);
    void OnBuildTerminated(clProcessEvent& event);
    void OnIsBuildInProgress(clBuildEvent& event);
    void OnStopBuild(clBuildEvent& event);
    void OnRunIconClicked(clEditorEvent& event);
    void OnFileLoaded(clCommandEvent& event);
    void OnPathMoved(clFileSystemEvent& event);
    void OnActiveEditorChanged(wxCommandEvent& event);

    /// Send the last lines of the program that runs, when they changed
    void OnCheckRunOutput(wxTimerEvent& event);
    void SendRunOutput();

    // the file that is being built or run
    struct Session {
        wxString filename;
        wxString executable;
        wxString python;
        wxString test;
        SourceScan::Language language = SourceScan::Language::NONE;
        Action action = Action::RUN;
        RunConfiguration config;
        bool safety_checks = false;
    };

    Session m_session;
    IProcess* m_process = nullptr;
    wxWeakRef<TerminalHost> m_run_terminal; // the terminal of the last program
    std::map<wxString, wxWeakRef<TerminalHost>> m_run_terminals; // by file name
    wxString m_run_output;
    wxTimer m_run_timer;
    bool m_use_current_file = false;
    wxString m_offered_project;
    bool m_safetyChecks = false;                           // for the next start
    std::map<wxString, RunConfiguration> m_configurations; // by file name
};
