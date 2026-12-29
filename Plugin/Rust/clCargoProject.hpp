#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "clCargo.hpp"
#include "clFileSystemEvent.h"
#include "clWorkspaceEvent.hpp"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <optional>
#include <wx/event.h>
#include <wx/timer.h>

/// The open folder workspace, when it is a Cargo project. It gives the workspace what the user did not fill in: the
/// commands to build and to test, and the program to start.
///
/// The Rust tools run code of a project, also when they only read it. So nothing of a project that CodeLite did not
/// create starts before the user trusts it: not Cargo, and not rust-analyzer (see RustAnalyzer.hpp).
class WXDLLIMPEXP_SDK clCargoProject : public wxEvtHandler
{
public:
    static clCargoProject& Get();
    void Initialise();

    /// Is the open folder workspace a Cargo project?
    bool IsOpen() const;
    /// The same, and the user did not enter an own build command / an own program in the settings of the workspace
    bool HasBuildCommand() const;
    bool HasProgram() const;

    wxString GetFolder() const;
    /// What Cargo knows about the project. Empty: it was not read yet
    const std::optional<clCargo::Info>& GetInfo() const { return m_info; }
    /// The libraries that a build has to download first. Empty when the project was not read yet
    const wxArrayString& GetMissing() const { return m_missing; }

    /// The Cargo.toml of the package that the active file belongs to. Without such a file, the one of the project
    wxString GetProjectFile() const;

    /// The program to start. Empty: it is not known, or the project has only a library
    wxString GetProgram() const;
    /// The arguments for the program, when it runs one test. Otherwise the ones of the workspace are used
    const std::optional<wxString>& GetProgramArguments() const { return m_arguments; }

    /// The next build builds only the program of the active file, and GetProgram() returns that program, also when the
    /// user goes to another file before the end of the build
    void PrepareStart();
    /// The next build ("tests") runs only this test. For `debug`, it only builds it, and GetProgram() can start it
    void PrepareTest(const wxString& filename, const wxString& test, bool debug);

    /// The commands that Build() has
    static bool IsCommand(const wxString& target);
    /// "build", "clean", "tests" or "clippy". It ends with wxEVT_BUILD_ENDED or wxEVT_BUILD_NOT_STARTED
    void Build(const wxString& target);
    /// The project is read before the build. This is a part of the build for the user
    bool IsPreparingBuild() const { return !m_waiting_target.empty(); }
    void StopPreparing();
    /// Did the last build work? The text of the output does not always tell it
    bool IsLastBuildOk() const;
    /// Is this project building? Still true in the events at the end of the build
    bool IsBuilding() const { return m_is_building; }
    /// Only in the events at the end of a build: a build of this project ended, and it did not work
    bool IsBuildFailed() const { return m_is_building && !IsLastBuildOk(); }

    /// Does this file belong to the project?
    bool HasSource(const wxString& filename) const;

    /// Read the project again. Without Cargo, and for a project that nobody trusts yet, this does nothing
    void Update();

    // Trust

    /// The user made this project, or wants to run its code. It sends wxEVT_CARGO_TRUSTED
    static void Trust(const wxString& folder);
    /// Is this folder, or one above it, trusted?
    static bool IsTrusted(const wxString& folder);
    /// May the Rust tools start here? True when it is trusted, or when there is nothing of a project that they run
    static bool MayStartTools(const wxString& folder);
    /// Ask in the message bar. Only once for each folder, until CodeLite is closed or the project is opened again
    /// `text`: the question, when it is not about a Rust project
    void AskTrust(const wxString& folder, const wxString& text = wxEmptyString);

private:
    clCargoProject();
    ~clCargoProject() override = default;

    void Read();
    void ReadEnded();
    void StartBuild(const wxString& target);
    void NotStarted();
    /// Ask in a window, because the user wants to build now
    bool ConfirmTrust();
    /// Ask before the libraries that are missing are downloaded
    bool ConfirmDownload();
    std::vector<wxString> GetCommand(const wxString& action) const;
    bool WriteScript() const;
    wxString GetDataFolder() const;
    bool IsRelease() const;
    bool IsStale() const;

    void OnReadOutput(clProcessEvent& event);
    void OnReadTerminated(clProcessEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnWorkspaceLoaded(clWorkspaceEvent& event);
    void OnWorkspaceClosed(clWorkspaceEvent& event);
    void OnFileSaved(clCommandEvent& event);
    void OnFilesChanged(clFileSystemEvent& event);
    void OnBuildEnded(clBuildEvent& event);
    void OnSetupDone(clCommandEvent& event);
    void OnTrustButton(wxCommandEvent& event);

    struct Test {
        wxString filename;
        wxString name; // empty: all the tests of the file
        bool debug = false;
    };

    std::optional<clCargo::Info> m_info;
    IProcess* m_process = nullptr;
    wxTimer m_timer;              // waits a moment after a change, because changes often come in groups
    bool m_is_stale = true;       // something changed after the last time that the project was read
    time_t m_read_time = 0;       // the time of Cargo.toml when it was read
    time_t m_lock_time = 0;       // the same for Cargo.lock
    wxString m_info_text;         // the text of m_info
    wxArrayString m_missing;      // the libraries that are not on this computer
    bool m_is_incomplete = false; // the last time, it could not be read, or libraries were missing
    wxString m_accepted;          // the user agreed to this download
    wxString m_waiting_target;    // build this when the project was read
    bool m_is_building = false;

    // What the next build is for. StartBuild() uses them up
    std::optional<wxString> m_start_source;
    std::optional<Test> m_test;
    // What GetProgram() returns after that build
    std::optional<clCargo::Target> m_target;
    bool m_is_test_program = false;
    std::optional<wxString> m_arguments;

    wxString m_asked_folder;     // the question in the message bar is about this one
    wxArrayString m_no_question; // the user already saw the question
};

/// Rust was installed, or a part of it
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_CARGO_SETUP_DONE, clCommandEvent);
/// The user trusts a folder (GetFileName()): the Rust tools may start there
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_CARGO_TRUSTED, clCommandEvent);
