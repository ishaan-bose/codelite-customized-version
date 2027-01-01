#pragma once

#include "AgentManager.hpp"
#include "AsyncProcess/asyncprocess.h"
#include "Debugger/clBreakpointEvents.hpp"
#include "Debugger/debuggermanager.h"
#include "LSP/LSPEvent.h"
#include "Problems/ProblemsModel.hpp"
#include "ieditor.h"
#include "json.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>
#include <wx/event.h>
#include <wx/longlong.h>
#include <wx/timer.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#undef AddJob // a macro of winspool.h, it would rename AgentTools::AddJob in some files only
#endif

/// What an agent reads before its first message: that it is in a lock, and how to use CodeLite
wxString GetStartText(const AgentProject& project);

/// Everything that CodeLite can do, as text for an agent: all options, all menus with their keys and all actions, and
/// what the agent may do of it. It is written into the home folder of the agent, see GetReferencePath()
wxString GetReference();
wxString GetReferencePath();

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
        enum class Kind { kBuild, kProgram, kStep, kInspect, kLanguage, kQuestion } kind = Kind::kBuild;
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
        size_t lines = 60;    ///< kProgram: how many lines of the end of the output the answer has
        bool is_read = false; ///< kProgram: it only reads, its output is not the one of "program-output"
        Reply reply;
        wxString what;    ///< kInspect: what to read from the debugger. kLanguage: the old name of a rename
        int asked_by = 0; ///< kQuestion: the number of the request
        int number = 0;   ///< kInspect: of the frame or the variable. kStep: how often the program had stopped before
    };
    struct DebugState {
        bool running = false;
        bool stopped = false; ///< the program waits, so its variables can be read
        int stops = 0;
    };
    using Action = std::optional<Reply> (AgentTools::*)(const Request& request);

    static const std::map<wxString, Action>& GetActions();
    static std::vector<clDebuggerBreakpoint> GetUserBreakpoints();
    static Reply Refuse(const wxString& text) { return {false, text}; }

    void OnRequest(wxThreadEvent& event);
    void Answer(const Request& request, const Reply& reply);
    /// Ask the user, but not too often. False: No, or it was not possible (`why`)
    bool Ask(const Request& request, const struct AgentQuestion& question, wxString& why);
    /// The answer of an action, also when the user needed long for a question
    void AnswerAction(const Request& request, const std::optional<Reply>& reply);
    bool MayBother(wxString& why);
    /// The same for a window. It is counted, so that an agent cannot open one after the other
    bool MayOpenWindow(wxString& why);

    // The actions. No result: the answer comes later
    std::optional<Reply> DoStatus(const Request& request);
    std::optional<Reply> DoFind(const Request& request);
    std::optional<Reply> DoSet(const Request& request);
    std::optional<Reply> DoCommand(const Request& request);
    std::optional<Reply> DoBuild(const Request& request);
    std::optional<Reply> DoBuildLog(const Request& request);
    std::optional<Reply> DoStopBuild(const Request& request);
    std::optional<Reply> DoBuildType(const Request& request);
    /// The debugger that the AI can start does not know Python
    static bool IsPython(const wxString& program);
    static wxString GetPythonHelp();
    std::optional<Reply> DoSetupProject(const Request& request);
    std::optional<Reply> DoRun(const Request& request);
    std::optional<Reply> DoStopRun(const Request& request);
    std::optional<Reply> DoDisassembly(const Request& request);
    std::optional<Reply> DoProgramOutput(const Request& request);
    std::optional<Reply> DoBreakpoint(const Request& request);
    std::optional<Reply> DoProblems(const Request& request);
    std::optional<Reply> DoEditor(const Request& request);
    std::optional<Reply> DoShow(const Request& request);
    std::optional<Reply> DoFormat(const Request& request);
    std::optional<Reply> DoDownload(const Request& request);
    std::optional<Reply> DoWarn(const Request& request);
    std::optional<Reply> DoOpenLink(const Request& request);
    std::optional<Reply> DoHelp(const Request& request);
    std::optional<Reply> DoShowWindow(const Request& request);
    std::optional<Reply> DoRequestFolder(const Request& request);
    std::optional<Reply> DoWait(const Request& request);
    // AgentToolsXmake.cpp
    std::optional<Reply> DoLibraries(const Request& request);
    std::optional<Reply> DoAddLibrary(const Request& request);
    /// What an Xmake project builds, and what is missing
    static wxString GetXmakeStatus();
    /// Open the "Add Library" window with this library. `command`: "suggest_library" or "suggest_crate"
    Reply SuggestLibrary(const Request& request, const wxString& name, const wxString& command);
    static bool IsPythonProject();
    Reply GetPythonLibraries(const Request& request);

    // AgentToolsCargo.cpp
    static wxString GetCargoStatus();
    /// "libraries" in a Rust project
    static Reply GetCrates(const Request& request);

    std::optional<Reply> StartProgram(const Request& request,
                                      const wxString& command,
                                      const wxString& folder,
                                      bool internet,
                                      const wxArrayString& secrets,
                                      const wxString& label,
                                      int minutes,
                                      const std::map<wxString, std::string>& frozen = {});
    // AgentToolsCode.cpp
    std::optional<Reply> DoInspect(const Request& request);
    std::optional<Reply> DoDebug(const Request& request);
    /// The arguments for the program in "debug [arguments]", or "" for the ones of the project
    static wxString GetDebugArguments(const wxArrayString& args);
    std::optional<Reply> DebugPython(const Request& request, const DebugState& state);
    std::optional<Reply> DoBreakpoints(const Request& request);
    std::optional<Reply> DoSymbol(const Request& request);
    std::optional<Reply> DoReferences(const Request& request);
    std::optional<Reply> DoRenameSymbol(const Request& request);
    std::optional<Reply> DoProjectFile(const Request& request);
    std::optional<Reply> DoShortcut(const Request& request);
    std::optional<Reply> DoKeymap(const Request& request);
    std::optional<Reply> DoPlugin(const Request& request);
    std::optional<Reply> DoCodeFont(const Request& request);
    DebugState GetDebugState() const;
    void BindDebugger(bool bind);
    void OnClassicStopped(wxCommandEvent& event);
    void OnClassicContinued(wxCommandEvent& event);
    void OnClassicAnswer(clCommandEvent& event);
    /// No result: it is not known yet
    std::optional<Reply> ReadDebugger(const wxString& what, int number);
    /// Answer with the place where the program stops next
    std::optional<Reply> WaitForStop(const Request& request, int stops, long long wait);
    void CheckDebugJob(int number);
    int AddLanguageJob(const Request& request);
    std::optional<Reply> NoLanguageServer(int number);
    /// The lines of the project with this word
    wxString FindInProject(const wxString& name) const;
    wxString ListPlaces(const std::vector<LSP::Location>& locations) const;
    /// <file>:<line> <name>. nullptr: see `why`
    IEditor* OpenPlace(const Request& request, int& position, wxString& why);
    void ApplyRename(int number, const std::optional<LSPEvent>& event);

    static wxString JoinFrom(const wxArrayString& args, size_t first);
    static void SendFrameCommand(const wxString& id);

    int AddJob(Job job);
    void Finish(int number, const Reply& reply);
    void ForgetOldJobs();

    void OnTimer(wxTimerEvent& event);
    void OnBuildStarted(clBuildEvent& event);
    void OnBuildEnded(clBuildEvent& event);
    void OnBuildNotStarted(clBuildEvent& event);
    void OnProcessOutput(clProcessEvent& event);
    void OnProcessEnded(clProcessEvent& event);
    void OnLockEnded(clCommandEvent& event);
    /// The end of the output and the exit code come in any order
    void FinishProgram(int number);
    void OnRunOutput(clCommandEvent& event);
    void OnIsProgramRunning(clExecuteEvent& event);
    void OnStopProgram(clExecuteEvent& event);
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
    /// The session of the "GNU gdb debugger", which is not a plugin that answers wxEVT_DBG_INSPECT
    struct {
        bool stopped = false;
        int stops = 0;
        std::map<wxString, wxString> answers;
        std::set<wxString> asked;
    } m_classic;
    wxTimer m_timer;

    // The user must not be bothered again and again
    bool m_asking = false;
    int m_refused = 0;                ///< questions that the user answered with No in a row
    long long m_quietUntil = 0;       ///< no questions before this time
    std::set<wxString> m_noes;        ///< the same question is not asked again
    std::vector<long long> m_windows; ///< when windows were opened for an agent
};
