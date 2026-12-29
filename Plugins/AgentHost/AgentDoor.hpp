#pragma once

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <wx/event.h>
#include <wx/string.h>

/// An agent asks for something. GetString() is the name of its lock, GetInt() the number of the request,
/// GetPayload<std::string>() the request itself (JSON). Answer with AgentDoor::Answer()
wxDECLARE_EVENT(wxEVT_AGENT_REQUEST, wxThreadEvent);

/// The only door out of the lock of an agent: a socket on which the program codelite-tools asks CodeLite for something.
/// This class reads the requests and sends the answers. It decides nothing. It has a thread of its own and hard limits,
/// so that an agent that sends too much slows down only itself.
class AgentDoor
{
public:
    /// `folder` is the folder of the lock that the agent sees as /run/codelite. On Windows there is no socket: the
    /// requests and answers are files in this folder, see codelite-tools.cpp
    AgentDoor(wxEvtHandler* owner, const wxString& folder, const wxString& lock_id);
    ~AgentDoor();
    AgentDoor(const AgentDoor&) = delete;
    AgentDoor& operator=(const AgentDoor&) = delete;

    bool IsOk() const { return m_ok; }
    /// Send the answer and close the connection. Does nothing when the agent is gone
    void Answer(int request, bool ok, const std::string& text);

private:
    static constexpr size_t kMaxRequest = 64 * 1024;
    static constexpr size_t kMaxConnections = 8;
    static constexpr int kMaxPerSecond = 20;

    struct Connection {
        int fd = -1;
#ifdef __WXMSW__
        std::wstring name; ///< the request file, without its ending
#endif
        std::string buffer;
        bool waiting = false; ///< the request is complete, CodeLite works on it
    };

    void Run();

    wxEvtHandler* m_owner;
    wxString m_id;
    bool m_ok = false;
#ifdef __WXMSW__
    std::wstring m_folder;
    void* m_pin = nullptr; ///< keeps the folder from being renamed or replaced
#else
    int m_listener = -1;
#endif
    std::atomic<bool> m_end{false};
    std::mutex m_mutex; ///< for m_connections
    std::map<int, Connection> m_connections;
    int m_count = 0;
    std::thread m_thread;
};
