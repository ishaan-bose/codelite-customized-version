#pragma once

#include "cl_command_event.h"

#include <cstdint>
#include <map>
#include <optional>
#include <vector>
#include <wx/arrstr.h>
#include <wx/event.h>
#include <wx/timer.h>

/// A lock started. GetString() is its id
wxDECLARE_EVENT(wxEVT_AGENT_LOCK_STARTED, clCommandEvent);
/// All programs of a lock have ended. GetString() is its id, GetInt() the exit code, GetFileName() the reason if it was
/// stopped (empty: the program ended by itself)
wxDECLARE_EVENT(wxEVT_AGENT_LOCK_ENDED, clCommandEvent);

/// Starts programs in locks through codelite-agent-guard (see AgentGuard/README.md) and ends them. Each guard is
/// connected to this object with a socket. If the socket closes, or if no sign of life comes for some seconds because
/// CodeLite hangs, the guard ends its lock.
class AgentLocks : public wxEvtHandler
{
public:
    /// What codelite-agent-guard gets, see ReadSpec() there
    struct Spec {
        bool is_agent = false;
        wxString label; ///< for the activity list
        wxArrayString command;
        /// Only Windows agents: the login and the try to continue, started before `command` (there is no shell script)
        wxArrayString login;
        wxArrayString first;
        wxString folder;
        wxArrayString writable;
        wxArrayString shared;
        wxArrayString own_folders;
        wxArrayString own_writable;
        /// Files in own_folders that a program wants to write. In the lock, the text is thrown away
        wxArrayString own_scratch;
        wxString home;
        std::map<wxString, wxString> env;
        /// Files that have this content in the lock, whatever the agent does with them now: the user agreed to it
        std::map<wxString, std::string> frozen;
        enum class Network { kNone, kHosts, kPublic } network = Network::kNone;
        wxArrayString hosts;
        bool quiet = true;
    };

    struct Lock {
        wxString id;
        wxString label;
        bool is_agent = false;
        wxString runtime; ///< its private folder. The files in "in" are visible in the lock
        intptr_t fd = -1; ///< the connection to its guard
        int pid = 0;      ///< process 1 of the lock
        bool cancelled = false;
        long long prepared = 0; ///< when, in milliseconds
        std::string buffer;
    };

    static AgentLocks& Get();

    /// Is everything there to start a lock? Otherwise `why` tells the user what to do
    bool IsReady(wxString& why);

    /// Prepare a lock. The result is the command that starts it, or nullopt (see `why`)
    std::optional<wxArrayString> Prepare(const Spec& spec, wxString& id, wxString& why);

    /// End one lock, or all of them, and wait until Linux ended every program. Returns false if one did not answer
    bool Stop(const wxString& id);
    bool StopAll();

    /// Also called by code that waits for something without handling events
    void GiveSignOfLife();

    std::vector<Lock> GetRunning() const;
    const Lock* Find(const wxString& id) const;

    /// The proxy that the network of the user needs, from the settings or the environment. Usually empty
    static wxString GetUpstreamProxy();
    static wxString GetGuard();

private:
    AgentLocks();
    ~AgentLocks() override;
    bool Listen();
    void OnTimer(wxTimerEvent& event);
    void Poll();
    void Accept();
    void OnMessage(Lock& lock, const std::string& line);
    bool WaitForEnd(const std::vector<wxString>& ids);
    void Remove(const wxString& id, int code, const wxString& why);

    wxTimer m_timer;
    int m_ticks = 0;
    wxString m_root;
    intptr_t m_listener = -1;
    wxString m_control; ///< the address of the socket or pipe on which the guards connect
    int m_count = 0;
    std::map<wxString, Lock> m_locks;
    std::vector<std::pair<intptr_t, std::string>> m_new; // connections that did not tell their id yet
};
