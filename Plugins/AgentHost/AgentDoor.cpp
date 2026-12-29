#include "AgentDoor.hpp"

#include "json.hpp"

#ifdef __WXMSW__

#include "../../AgentGuard/windows/WinUtil.hpp"

#include <chrono>

wxDEFINE_EVENT(wxEVT_AGENT_REQUEST, wxThreadEvent);

using json = nlohmann::json;
using WinUtil::Handle;

AgentDoor::AgentDoor(wxEvtHandler* owner, const wxString& folder, const wxString& lock_id)
    : m_owner(owner)
    , m_id(lock_id)
    , m_folder(folder.ToStdWstring())
{
    Handle pin = WinUtil::OpenNoLink(m_folder, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE);
    if (pin) {
        m_pin = pin.Release();
        m_ok = true;
        m_thread = std::thread(&AgentDoor::Run, this);
    }
}

AgentDoor::~AgentDoor()
{
    m_end = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
    if (m_pin != nullptr) {
        CloseHandle(m_pin);
    }
}

void AgentDoor::Answer(int request, bool ok, const std::string& text)
{
    std::wstring name;
    {
        const std::lock_guard guard(m_mutex);
        const auto where = m_connections.find(request);
        if (where == m_connections.end()) {
            return;
        }
        name = where->second.name;
        m_connections.erase(where);
    }
    const std::string line =
        json{{"ok", ok}, {"text", text}}.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
    // The agent can write in this folder too: only a new file is written, so a link that it left there fails
    const std::wstring part = name + L".reply";
    {
        const Handle file = WinUtil::OpenNoLink(part, GENERIC_WRITE, 0, CREATE_NEW);
        DWORD n = 0;
        if (!file || !WriteFile(file.Get(), line.data(), static_cast<DWORD>(line.size()), &n, nullptr)) {
            return;
        }
    }
    MoveFileW(part.c_str(), (name + L".answer").c_str());
}

void AgentDoor::Run()
{
    using Clock = std::chrono::steady_clock;
    auto second = Clock::now();
    int requests = 0;
    while (!m_end) {
        Sleep(50);
        if (Clock::now() - second > std::chrono::seconds(1)) {
            second = Clock::now();
            requests = 0;
        }
        WIN32_FIND_DATAW found{};
        const HANDLE search = FindFirstFileW((m_folder + L"\\*.request").c_str(), &found);
        if (search == INVALID_HANDLE_VALUE) {
            continue;
        }
        do {
            {
                const std::lock_guard guard(m_mutex);
                if (m_connections.size() >= kMaxConnections || requests >= kMaxPerSecond) {
                    break; // the others wait outside
                }
            }
            const std::wstring file = m_folder + L"\\" + found.cFileName;
            std::string text;
            {
                const Handle in = WinUtil::OpenNoLink(file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE);
                char buffer[8192];
                DWORD n = 0;
                while (in && GetFileType(in.Get()) == FILE_TYPE_DISK && text.size() <= kMaxRequest &&
                       ReadFile(in.Get(), buffer, sizeof(buffer), &n, nullptr) && n > 0) {
                    text.append(buffer, n);
                }
            }
            ++requests;
            if (!DeleteFileW(file.c_str())) {
                continue; // it would be read again and again
            }
            const size_t end = text.find('\n');
            int id = 0;
            {
                const std::lock_guard guard(m_mutex);
                id = ++m_count;
                m_connections[id] = Connection{-1, file.substr(0, file.rfind(L'.')), {}, true};
            }
            if (end == std::string::npos || text.size() > kMaxRequest) {
                Answer(id, false, "The request is too long"); // else the program waits for ever
                continue;
            }
            auto* event = new wxThreadEvent(wxEVT_AGENT_REQUEST);
            event->SetString(m_id.Clone());
            event->SetInt(id);
            event->SetPayload(text.substr(0, end));
            m_owner->QueueEvent(event);
        } while (!m_end && FindNextFileW(search, &found));
        FindClose(search);
    }
}

#else
#include <cerrno>
#include <chrono>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

wxDEFINE_EVENT(wxEVT_AGENT_REQUEST, wxThreadEvent);

using json = nlohmann::json;

namespace
{
void SendAnswer(int fd, bool ok, const std::string& text)
{
    const std::string line =
        json{{"ok", ok}, {"text", text}}.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
    // An agent that does not read must not block us
    timeval limit{2, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
    for (size_t done = 0; done < line.size();) {
        const ssize_t n = send(fd, line.data() + done, line.size() - done, MSG_NOSIGNAL);
        if (n <= 0) {
            break;
        }
        done += n;
    }
}
} // namespace

AgentDoor::AgentDoor(wxEvtHandler* owner, const wxString& folder, const wxString& lock_id)
    : m_owner(owner)
    , m_id(lock_id)
{
    const std::string path = (folder + "/door.sock").ToStdString(wxConvUTF8);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path)) {
        return;
    }
    std::strcpy(address.sun_path, path.c_str());
    m_listener = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (m_listener >= 0 && (bind(m_listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
                            listen(m_listener, kMaxConnections) != 0)) {
        close(m_listener);
        m_listener = -1;
    }
    if (m_listener >= 0) {
        m_ok = true;
        m_thread = std::thread(&AgentDoor::Run, this);
    }
}

AgentDoor::~AgentDoor()
{
    m_end = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
    for (const auto& [_, connection] : m_connections) {
        close(connection.fd);
    }
    if (m_listener >= 0) {
        close(m_listener);
    }
}

void AgentDoor::Answer(int request, bool ok, const std::string& text)
{
    int fd = -1;
    {
        const std::lock_guard guard(m_mutex);
        const auto where = m_connections.find(request);
        if (where == m_connections.end()) {
            return;
        }
        fd = where->second.fd;
        m_connections.erase(where);
    }
    SendAnswer(fd, ok, text);
    close(fd);
}

void AgentDoor::Run()
{
    using Clock = std::chrono::steady_clock;
    auto second = Clock::now();
    int requests = 0;
    while (!m_end) {
        if (Clock::now() - second > std::chrono::seconds(1)) {
            second = Clock::now();
            requests = 0;
        }
        std::vector<pollfd> fds;
        std::vector<int> ids;
        {
            const std::lock_guard guard(m_mutex);
            if (m_connections.size() < kMaxConnections && requests < kMaxPerSecond) {
                fds.push_back({m_listener, POLLIN, 0}); // otherwise the others wait outside
                ids.push_back(0);
            }
            for (const auto& [id, connection] : m_connections) {
                fds.push_back({connection.fd, static_cast<short>(connection.waiting ? 0 : POLLIN), 0});
                ids.push_back(id);
            }
        }
        poll(fds.data(), fds.size(), 100);

        for (size_t i = 0; i < fds.size(); ++i) {
            if (fds[i].revents == 0) {
                continue;
            }
            if (ids[i] == 0) {
                const int fd = accept4(m_listener, nullptr, nullptr, SOCK_CLOEXEC);
                if (fd >= 0) {
                    ++requests;
                    const std::lock_guard guard(m_mutex);
                    m_connections[++m_count] = Connection{fd, {}, false};
                }
                continue;
            }

            const std::lock_guard guard(m_mutex);
            const auto where = m_connections.find(ids[i]);
            if (where == m_connections.end()) {
                continue; // answered meanwhile
            }
            Connection& connection = where->second;
            char buffer[8192];
            const ssize_t n = connection.waiting ? 0 : recv(connection.fd, buffer, sizeof(buffer), MSG_DONTWAIT);
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
                continue;
            }
            if (n > 0) {
                connection.buffer.append(buffer, n);
            }
            if (n <= 0 || connection.buffer.size() > kMaxRequest) {
                close(connection.fd); // the program ended, or it sends too much
                m_connections.erase(where);
                continue;
            }
            const size_t end = connection.buffer.find('\n');
            if (end != std::string::npos) {
                connection.waiting = true;
                auto* event = new wxThreadEvent(wxEVT_AGENT_REQUEST);
                event->SetString(m_id.Clone());
                event->SetInt(where->first);
                event->SetPayload(connection.buffer.substr(0, end));
                connection.buffer.clear();
                m_owner->QueueEvent(event);
            }
        }
    }
}

#endif
