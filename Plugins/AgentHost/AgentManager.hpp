#pragma once

#include "AgentDescription.hpp"
#include "AgentDoor.hpp"
#include "AgentLocks.hpp"
#include "AgentPoints.hpp"
#include "AgentProject.hpp"
#include "clProcessLock.hpp"
#include "clWorkspaceEvent.hpp"
#include "cl_command_event.h"

#include <map>
#include <memory>
#include <optional>
#include <wx/event.h>
#include <wx/timer.h>

/// Something happened that the activity list shows. GetFileName() is the kind ("site", "program", ...), GetString() the
/// text
wxDECLARE_EVENT(wxEVT_AGENT_ACTIVITY, clCommandEvent);
/// Force Stop: all the locks have ended. The pages of the agents show what can be done now
wxDECLARE_EVENT(wxEVT_AGENT_STOPPED, clCommandEvent);
/// AI was switched on or off for the project, or its rights changed
wxDECLARE_EVENT(wxEVT_AGENT_PROJECT_CHANGED, clCommandEvent);

/// Decides what the AI agents may do in the open workspace: starts them in their lock, ends them, and starts the
/// programs of the user in a lock while AI is on for the project (see clProcessLock). While AI is off, it does nothing.
class AgentManager : public wxEvtHandler, public clProcessLock
{
public:
    enum class Conversation { kContinue, kAfterStop, kNew };

    static AgentManager* Get();

    AgentManager();
    ~AgentManager() override;

    /// The switch of the user for the whole program. Off until the user wants AI: then there is nothing of the AI to
    /// see, except the menu with this switch
    bool IsAiOn() const { return m_aiOn; }
    void SetAiOn(bool on);

    /// Is AI on, is a local workspace open, and is AI on for it?
    bool IsOn() const { return m_aiOn && m_project.enabled; }
    bool IsAgentRunning() const;
    /// Can agents be used here at all? Otherwise `why` is one sentence
    bool CanUse(wxString& why) const;
    const AgentProject& GetProject() const { return m_project; }
    /// Only from windows that the user operates
    void SetProject(const AgentProject& project);

    /// The command that starts an agent in its lock. `prompt` is its first message (can be empty)
    std::optional<wxArrayString> PrepareAgent(const AgentDescription& agent,
                                              Conversation conversation,
                                              const wxString& folder,
                                              const wxString& prompt,
                                              wxString& lock_id,
                                              wxString& why);
    /// The command that runs `command` (a shell command) in the run lock for the AI
    std::optional<wxArrayString> PrepareRun(const wxString& command,
                                            const wxString& folder,
                                            bool internet,
                                            const wxArrayString& secrets,
                                            const wxString& label,
                                            const std::map<wxString, std::string>& frozen,
                                            wxString& lock_id,
                                            wxString& why);

    /// End everything: the agents, and the programs in the locks
    void StopAll();
    /// The user saw the changes, or went back to a safe point
    void SetChecked();
    void SavePoint(const wxString& label);
    bool IsSavingPoint() const { return m_points.IsSaving(); }
    /// An agent begins to work on something: the next Undo goes back to now
    void OnTaskStarted();

    /// While the AI builds: the build gets no internet unless the user allowed it
    void SetBuildOfAgent(bool on) { m_buildOfAgent = on; }
    bool IsBuildOfAgent() const { return m_buildOfAgent; }

    void Log(const wxString& kind, const wxString& text);

    /// Replace the secrets of the project in a text for the AI
    wxString HideSecrets(wxString text) const;
    /// The permitted folder that holds `path` (links are followed), or nothing. `real` becomes the real path
    bool ResolveInside(const wxString& path, const wxString& folder, wxString& real) const;

    AgentDoor* GetDoor(const wxString& lock_id);

    // clProcessLock
    bool MayStart(Purpose purpose) override;
    bool Wrap(wxArrayString& args, const wxString& working_directory, Purpose purpose, wxString& why) override;
    wxString GetHomeOfBuilds() const override;
    wxArrayString GetLibraryFolders() const override;
    /// The program of the active project of a CodeLite workspace, as a command for a shell. Without
    /// `command_line` only its path, without quotes and arguments
    static wxString GetProjectProgram(wxString& folder, bool command_line = true);

private:
    wxString GetRunHome() const;
    /// Folders in the home folder that builds can only read: the libraries and tools of Rust, and those of Xmake
    static wxArrayString GetRustFolders();
    static wxArrayString GetPythonFolders();
    static wxArrayString GetXmakeFolders();
    AgentLocks::Spec MakeRunSpec(const wxString& label, const wxString& folder) const;
    /// The variables that the user or CodeLite set for this program
    std::map<wxString, wxString> GetRunEnvironment() const;
#ifdef __WXMSW__
    /// The compiler, Python and other tools that the AI must find in the lock
    wxArrayString GetToolPrograms() const;
    /// Let the lock read the folders of these tools
    void ShareToolFolders(wxArrayString& shared) const;
#endif
    /// What has to be shared so that `program` can start in a lock
    static wxArrayString GetProgramFolders(const wxString& program);
    wxString GetStartCommand() const;
    bool AskAboutStart(Purpose purpose);

    void OnWorkspaceLoaded(clWorkspaceEvent& event);
    void OnWorkspaceClosed(clWorkspaceEvent& event);
    void OnLockStarted(clCommandEvent& event);
    void OnLockEnded(clCommandEvent& event);
    void OnPointSaved(clCommandEvent& event);
    void OnTimer(wxTimerEvent& event);
    void LoadProject();
    void RestartLanguageServers();
    /// End all the locks. False: a program did not end
    bool EndLocks();
    /// Tell the pages of the agents that the locks have ended
    void SendStopped(bool ended);
    void ReadGateLog(const AgentLocks::Lock& lock);
    void ReadPrograms(const AgentLocks::Lock& lock);

    bool m_aiOn = false;
    AgentProject m_project;
    AgentPoints m_points;
    std::map<wxString, std::unique_ptr<AgentDoor>> m_doors; // by the id of the lock
    std::map<wxString, wxString> m_startEnvironment;        // of CodeLite
    std::map<wxString, size_t> m_gateLogSize;
    std::map<wxString, std::map<int, wxString>> m_programs;
    std::map<wxString, wxString> m_lastSites;
    wxTimer m_timer;
    int m_ticks = 0;
    bool m_buildOfAgent = false;
    bool m_asking = false;
};
