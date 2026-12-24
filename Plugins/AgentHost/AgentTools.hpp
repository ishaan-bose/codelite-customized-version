#pragma once

#include "AgentManager.hpp"
#include "AsyncProcess/asyncprocess.h"
#include "Problems/ProblemsModel.hpp"
#include "json.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>
#include <wx/event.h>
#include <wx/longlong.h>
#include <wx/timer.h>

/// What an agent reads before its first message: that it is in a lock, and how to use CodeLite
wxString GetStartText(const AgentProject& project);

/// The actions that an agent can use through the program codelite-tools. An action that is not in the list here, a
/// setting that is not in settings.json and a command that is not in commands.json are refused: a new feature of
/// CodeLite is closed for agents until somebody adds it.
class AgentTools : public wxEvtHandler
{
public:
    explicit AgentTools(AgentManager* manager);
    ~AgentTools() override;

private:
    struct Reply {
        bool ok = true;
        wxString text;
    };
    struct Request {
        wxString lock_id;
        int number = 0;
        wxString folder; ///< where the agent called it
        wxArrayString args;
    };
    /// Something that takes longer than one answer: a build, a download, a run
    struct Job {
        enum class Kind { kBuild, kProgram } kind = Kind::kBuild;
        Request request;     ///< who waits for the answer
        bool waiting = true; ///< somebody waits
        bool done = false;
        bool started = false; ///< the build began
        long long since = 0;  ///< when the agent began to wait, in milliseconds
        long long limit = 0;  ///< when the job is ended
        IProcess* process = nullptr;
        wxString lock_id;        ///< of the program
        std::optional<int> code; ///< the exit code of the program, from its lock
        long long ended = 0;     ///< when its output ended
        wxString output;
        Reply reply;
    };
    using Action = std::optional<Reply> (AgentTools::*)(const Request& request);

    static const std::map<wxString, Action>& GetActions();
    static Reply Refuse(const wxString& text) { return {false, text}; }

    void OnRequest(wxThreadEvent& event);
    void Answer(const Request& request, const Reply& reply);
    /// Ask the user, but not too often. False: No, or it was not possible (`why`)
    bool Ask(const Request& request, const struct AgentQuestion& question, wxString& why);
    bool MayBother(wxString& why);

    // The actions. No result: the answer comes later
    std::optional<Reply> DoStatus(const Request& request);
    std::optional<Reply> DoFind(const Request& request);
    std::optional<Reply> DoSet(const Request& request);
    std::optional<Reply> DoCommand(const Request& request);
    std::optional<Reply> DoBuild(const Request& request);
    std::optional<Reply> DoBuildLog(const Request& request);
    std::optional<Reply> DoStopBuild(const Request& request);
    std::optional<Reply> DoBuildType(const Request& request);
    std::optional<Reply> DoSetupProject(const Request& request);
    std::optional<Reply> DoRun(const Request& request);
    std::optional<Reply> DoStopRun(const Request& request);
    std::optional<Reply> DoProgramOutput(const Request& request);
    std::optional<Reply> DoBreakpoint(const Request& request);
    std::optional<Reply> DoProblems(const Request& request);
    std::optional<Reply> DoEditor(const Request& request);
    std::optional<Reply> DoShow(const Request& request);
    std::optional<Reply> DoFormat(const Request& request);
    std::optional<Reply> DoDownload(const Request& request);
    std::optional<Reply> DoWarn(const Request& request);
    std::optional<Reply> DoHelp(const Request& request);
    std::optional<Reply> DoShowWindow(const Request& request);
    std::optional<Reply> DoRequestFolder(const Request& request);
    std::optional<Reply> DoWait(const Request& request);

    std::optional<Reply> StartProgram(const Request& request,
                                      const wxString& command,
                                      const wxString& folder,
                                      bool internet,
                                      const wxArrayString& secrets,
                                      const wxString& label,
                                      int minutes,
                                      const std::map<wxString, std::string>& frozen = {});
    int AddJob(Job job);
    void Finish(int number, const Reply& reply);
    void ForgetOldJobs();

    void OnTimer(wxTimerEvent& event);
    void OnBuildStarted(clBuildEvent& event);
    void OnBuildEnded(clBuildEvent& event);
    void OnProcessOutput(clProcessEvent& event);
    void OnProcessEnded(clProcessEvent& event);
    void OnLockEnded(clCommandEvent& event);
    /// The end of the output and the exit code come in any order
    void FinishProgram(int number);
    void OnRunOutput(clCommandEvent& event);
    void OnDiagnostics(wxCommandEvent& event);
    void OnAgentStopped(clCommandEvent& event);
    void OnProjectChanged(clCommandEvent& event);

    AgentManager* m_manager;
    nlohmann::json m_settings; ///< short name -> name in the Settings window
    nlohmann::json m_commands; ///< short name -> id of the menu entry
    std::map<int, Job> m_jobs;
    int m_jobCount = 0;
    int m_buildJob = 0; ///< the build that an agent started, or 0
    wxString m_runOutput;
    ProblemsModel m_problems;
    wxTimer m_timer;

    // The user must not be bothered again and again
    bool m_asking = false;
    int m_refused = 0;                ///< questions that the user answered with No in a row
    long long m_quietUntil = 0;       ///< no questions before this time
    std::set<wxString> m_noes;        ///< the same question is not asked again
    std::vector<long long> m_windows; ///< when windows were opened for an agent
};
