#include "AgentLocks.hpp"

#include "AgentFiles.hpp"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "json.hpp"

#include <algorithm>
#include <chrono>
#include <wx/app.h>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/process.h>
#include <wx/regex.h>
#include <wx/utils.h>
// After the wx headers: they want winsock2.h before windows.h
#ifdef __WXMSW__
#include "../../AgentGuard/windows/WinUtil.hpp"
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

wxDEFINE_EVENT(wxEVT_AGENT_LOCK_STARTED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_AGENT_LOCK_ENDED, clCommandEvent);

using json = nlohmann::json;

namespace
{
constexpr int kTimerMs = 100;
constexpr int kTicksBetweenSigns = 20;
/// A lock that did not start after this time never will
constexpr long long kStartTimeoutMs = 120 * 1000;

json ToJson(const wxArrayString& list)
{
    json result = json::array();
    for (const wxString& text : list) {
        result.push_back(text.ToStdString(wxConvUTF8));
    }
    return result;
}

// The connections to the guards: a socket on Linux, a named pipe on Windows

#ifdef __WXMSW__
HANDLE ToHandle(intptr_t id) { return reinterpret_cast<HANDLE>(id); }

/// A new end of the pipe that waits for one guard. Only the user can open it
intptr_t MakePipe(const wxString& name, bool first)
{
    const HANDLE pipe = CreateNamedPipeW(name.wc_str(),
                                         PIPE_ACCESS_DUPLEX | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                         PIPE_TYPE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                         PIPE_UNLIMITED_INSTANCES,
                                         4096,
                                         4096,
                                         0,
                                         nullptr);
    return pipe == INVALID_HANDLE_VALUE ? -1 : reinterpret_cast<intptr_t>(pipe);
}

intptr_t ChannelAccept(intptr_t& listener, const wxString& name)
{
    if (ConnectNamedPipe(ToHandle(listener), nullptr)) {
        return -1; // it waits now
    }
    const DWORD error = GetLastError();
    if (error == ERROR_NO_DATA) {
        DisconnectNamedPipe(ToHandle(listener));
    }
    if (error != ERROR_PIPE_CONNECTED) {
        return -1;
    }
    const intptr_t connected = listener;
    listener = MakePipe(name, false);
    return connected;
}

/// Append all that arrived. False: the other side is gone
bool ChannelRead(intptr_t id, std::string& buffer)
{
    char bytes[1024];
    DWORD waiting = 0;
    DWORD n = 0;
    while (PeekNamedPipe(ToHandle(id), nullptr, 0, nullptr, &waiting, nullptr)) {
        if (waiting == 0) {
            return true;
        }
        if (!ReadFile(ToHandle(id), bytes, sizeof(bytes), &n, nullptr) || n == 0) {
            break;
        }
        buffer.append(bytes, n);
    }
    return false;
}

void ChannelSend(intptr_t id, char byte)
{
    DWORD n = 0;
    WriteFile(ToHandle(id), &byte, 1, &n, nullptr);
}

void ChannelClose(intptr_t id) { CloseHandle(ToHandle(id)); }

void DeleteStartFile(const wxString& path) { DeleteFileW(path.wc_str()); }

void Pause() { Sleep(5); }
#else
intptr_t ChannelAccept(intptr_t& listener, const wxString&)
{
    return accept4(static_cast<int>(listener), nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
}

bool ChannelRead(intptr_t id, std::string& buffer)
{
    char bytes[1024];
    ssize_t n = 0;
    while ((n = recv(static_cast<int>(id), bytes, sizeof(bytes), MSG_DONTWAIT)) > 0) {
        buffer.append(bytes, n);
    }
    return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
}

void ChannelSend(intptr_t id, char byte) { (void)!send(static_cast<int>(id), &byte, 1, MSG_NOSIGNAL | MSG_DONTWAIT); }

void ChannelClose(intptr_t id) { close(static_cast<int>(id)); }

void DeleteStartFile(const wxString& path) { unlink(path.ToStdString(wxConvUTF8).c_str()); }

void Pause() { usleep(5000); }
#endif
} // namespace

AgentLocks& AgentLocks::Get()
{
    static AgentLocks locks;
    return locks;
}

AgentLocks::AgentLocks()
    : m_timer(this)
{
    Bind(wxEVT_TIMER, &AgentLocks::OnTimer, this, m_timer.GetId());
}

AgentLocks::~AgentLocks()
{
    // The guards end their locks when their connection closes
    for (auto& [_, lock] : m_locks) {
        if (lock.fd >= 0) {
            ChannelClose(lock.fd);
        }
    }
    if (m_listener >= 0) {
        ChannelClose(m_listener);
    }
    if (!m_root.empty()) {
        wxFileName::Rmdir(m_root, wxPATH_RMDIR_RECURSIVE);
    }
}

wxString AgentLocks::GetGuard()
{
#ifdef __WXMSW__
    const wxString guard = clStandardPaths::Get().GetBinFolder() + "\\codelite-agent-guard.exe";
#else
    const wxString guard = clStandardPaths::Get().GetBinFolder() + "/codelite-agent-guard";
#endif
    return wxFileName::IsFileExecutable(guard) ? guard : wxString();
}

wxString AgentLocks::GetUpstreamProxy()
{
    wxString proxy = clConfig::Get().Read("agent/network-proxy", wxString());
    if (proxy.empty() && !::wxGetEnv("HTTPS_PROXY", &proxy)) {
        ::wxGetEnv("https_proxy", &proxy);
    }
    if (proxy.EndsWith("/")) {
        proxy.RemoveLast();
    }
    static const wxRegEx format("^http://[0-9]+[.][0-9]+[.][0-9]+[.][0-9]+:[0-9]+$");
    return format.Matches(proxy) ? proxy : wxString();
}

bool AgentLocks::IsReady(wxString& why)
{
    const wxString guard = GetGuard();
    if (guard.empty()) {
        why = _("The program codelite-agent-guard is missing. Install CodeLite again.");
        return false;
    }
    wxArrayString output;
    wxArrayString errors;
    const long code = wxExecute("\"" + guard + "\" check", output, errors, wxEXEC_SYNC | wxEXEC_NOEVENTS);
    if (code == 0) {
        return true;
    }
    const json answer = output.empty() ? json() : json::parse(output.Last().ToStdString(wxConvUTF8), nullptr, false);
    wxString missing;
    if (answer.is_object()) {
        for (const auto& name : answer.value("missing", std::vector<std::string>())) {
            missing << (missing.empty() ? "" : ", ") << name;
        }
    }
    why = missing.empty() ? _("Your system does not allow the lock of the AI agents yet.")
                          : _("AI agents need these programs: ") + missing + ".";
#ifdef __WXMSW__
    if (missing.empty() && answer.is_object()) {
        why = wxString::FromUTF8(answer.value("why", std::string()));
    }
    why << "\n\n"
        << _("AI agents on Windows need Windows 11 24H2 or newer with all updates, and Git for Windows. CodeLite "
             "brings "
             "the rest. Without them the AI stays off.");
#else
    why << "\n\n"
        << _("Open the menu Tools, Set Up This Computer, and tick \"AI agents\". The window shows the command that "
             "installs them.");
#endif
    return false;
}

#ifdef __WXMSW__
bool AgentLocks::Listen()
{
    if (m_listener >= 0) {
        return true;
    }
    if (m_root.empty()) {
        wxString base;
        if (!::wxGetEnv("LOCALAPPDATA", &base) || !AgentFiles::MakePrivateFolder(base + "\\codelite-agent")) {
            return false;
        }
        base << "\\codelite-agent";
        // Left by a CodeLite that crashed
        wxDir dir(base);
        wxString name;
        for (bool more = dir.IsOpened() && dir.GetFirst(&name, "run-*", wxDIR_DIRS); more; more = dir.GetNext(&name)) {
            long pid = 0;
            if (name.AfterLast('-').ToCLong(&pid) && !wxProcess::Exists(static_cast<int>(pid))) {
                wxFileName::Rmdir(base + "\\" + name, wxPATH_RMDIR_RECURSIVE);
            }
        }
        m_root = base + "\\run-" + (wxString() << ::wxGetProcessId());
        if (!AgentFiles::MakePrivateFolder(m_root)) {
            m_root.clear();
            return false;
        }
    }
    m_control = "\\\\.\\pipe\\codelite-agent-" + wxString(WinUtil::RandomName());
    m_listener = MakePipe(m_control, true);
    return m_listener >= 0;
}
#else
bool AgentLocks::Listen()
{
    if (m_listener >= 0) {
        return true;
    }
    if (m_root.empty()) {
        wxString base;
        if (!::wxGetEnv("XDG_RUNTIME_DIR", &base) || !wxFileName::IsDirWritable(base)) {
            base = "/tmp";
        }
        // Left by a CodeLite that crashed
        wxDir dir(base);
        wxString name;
        for (bool more = dir.IsOpened() && dir.GetFirst(&name, "codelite-agent-*", wxDIR_DIRS); more;
             more = dir.GetNext(&name)) {
            long pid = 0;
            if (name.AfterLast('-').ToCLong(&pid) && kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH) {
                wxFileName::Rmdir(base + "/" + name, wxPATH_RMDIR_RECURSIVE);
            }
        }
        m_root = base + "/codelite-agent-" + (wxString() << ::wxGetProcessId());
        if (!AgentFiles::MakePrivateFolder(m_root)) {
            m_root.clear();
            return false;
        }
    }

    m_control = m_root + "/control.sock";
    const std::string path = m_control.ToStdString(wxConvUTF8);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path)) {
        return false;
    }
    std::strcpy(address.sun_path, path.c_str());
    unlink(path.c_str());
    m_listener = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (m_listener < 0 || bind(m_listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
        listen(m_listener, 32) != 0) {
        ChannelClose(m_listener);
        m_listener = -1;
        return false;
    }
    return true;
}
#endif

std::optional<wxArrayString> AgentLocks::Prepare(const Spec& spec, wxString& id, wxString& why)
{
    const wxString guard = GetGuard();
    if (guard.empty() || !Listen()) {
        why = _("The lock for AI agents could not be prepared.");
        return std::nullopt;
    }
    id = wxString() << ++m_count;
    Lock lock;
    lock.id = id;
    lock.label = spec.label;
    lock.is_agent = spec.is_agent;
    lock.runtime = m_root + wxFileName::GetPathSeparator() + id;
    lock.prepared = ::wxGetUTCTimeMillis().GetValue();
    if (!AgentFiles::MakePrivateFolder(lock.runtime) || !AgentFiles::MakePrivateFolder(lock.runtime + "/in")) {
        why = _("The lock for AI agents could not be prepared.");
        return std::nullopt;
    }

    json object;
    object["id"] = id.ToStdString();
    object["kind"] = spec.is_agent ? "agent" : "run";
    object["command"] = ToJson(spec.command);
#ifdef __WXMSW__
    object["login"] = ToJson(spec.login);
    object["first"] = ToJson(spec.first);
    object["codelite_pid"] = static_cast<int>(::wxGetProcessId());
    if (!AgentFiles::MakePrivateFolder(lock.runtime + "/door")) {
        why = _("The lock for AI agents could not be prepared.");
        return std::nullopt;
    }
    // Windows cannot show another content of a file in the lock. Without that, the user's yes would not hold
    if (!spec.frozen.empty()) {
        why = _("A script of the project cannot be run with internet on Windows yet.");
        return std::nullopt;
    }
#endif
    object["cwd"] = spec.folder.ToStdString(wxConvUTF8);
    object["writable"] = ToJson(spec.writable);
    object["readonly"] = ToJson(spec.shared);
    object["own_folders"] = ToJson(spec.own_folders);
    object["own_writable"] = ToJson(spec.own_writable);
    object["own_scratch"] = ToJson(spec.own_scratch);
    object["home"] = spec.home.ToStdString(wxConvUTF8);
    object["network"] = spec.network == Spec::Network::kNone    ? "none"
                        : spec.network == Spec::Network::kHosts ? "hosts"
                                                                : "public";
    object["hosts"] = ToJson(spec.hosts);
    if (spec.network != Spec::Network::kNone) {
        object["upstream_proxy"] = GetUpstreamProxy().ToStdString();
    }
    object["runtime"] = lock.runtime.ToStdString(wxConvUTF8);
    object["control"] = m_control.ToStdString(wxConvUTF8);
    object["quiet"] = spec.quiet;
    object["env"] = json::object();
    for (const auto& [name, value] : spec.env) {
        object["env"][name.ToStdString(wxConvUTF8)] = value.ToStdString(wxConvUTF8);
    }
    object["snapshots"] = json::array();
    for (const auto& [path, content] : spec.frozen) {
        const std::string name = "frozen" + std::to_string(object["snapshots"].size());
        const std::string file = lock.runtime.ToStdString(wxConvUTF8) + "/" + name;
#ifdef __WXMSW__
        if (!AgentFiles::WriteInside(lock.runtime, name, content)) {
#else
        if (!AgentFiles::WriteInside(lock.runtime, name, content) || chmod(file.c_str(), 0700) != 0) {
#endif
            why = _("The lock for AI agents could not be prepared.");
            return std::nullopt;
        }
        object["snapshots"].push_back({file, path.ToStdString(wxConvUTF8)});
    }
    // The guard deletes this file before it starts anything
    if (!AgentFiles::WriteInside(
            lock.runtime, "spec.json", object.dump(-1, ' ', false, json::error_handler_t::replace))) {
        why = _("The lock for AI agents could not be prepared.");
        return std::nullopt;
    }

    wxArrayString command;
    command.Add(guard);
    command.Add("run");
    command.Add(lock.runtime + "/spec.json");
    m_locks[id] = lock;
    if (!m_timer.IsRunning()) {
        m_timer.Start(kTimerMs);
    }
    return command;
}

void AgentLocks::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    Poll();
    if (++m_ticks % kTicksBetweenSigns == 0) {
        GiveSignOfLife();
    }
}

void AgentLocks::GiveSignOfLife()
{
    for (const auto& [_, lock] : m_locks) {
        if (lock.fd >= 0) {
            ChannelSend(lock.fd, 'h');
        }
    }
}

void AgentLocks::Accept()
{
    intptr_t fd = -1;
    while (m_listener >= 0 && (fd = ChannelAccept(m_listener, m_control)) >= 0) {
        m_new.emplace_back(fd, std::string());
    }
}

void AgentLocks::Poll()
{
    Accept();
    // A new guard: its first message tells which lock it is
    for (auto iter = m_new.begin(); iter != m_new.end();) {
        auto& [fd, buffer] = *iter;
        const bool open = ChannelRead(fd, buffer);
        const json message = json::parse(buffer.substr(0, buffer.find('\n')), nullptr, false);
        const wxString id = message.is_object() ? wxString(message.value("id", std::string())) : wxString();
        if (const auto where = m_locks.find(id); where != m_locks.end() && where->second.fd < 0) {
            where->second.fd = fd;
            where->second.buffer = buffer;
            iter = m_new.erase(iter);
        } else if (!open) {
            ChannelClose(fd);
            iter = m_new.erase(iter);
        } else {
            ChannelSend(fd, 'h'); // the check from inside can take a moment
            ++iter;
        }
    }

    std::vector<wxString> ids;
    std::vector<wxString> never_started;
    for (const auto& [id, lock] : m_locks) {
        if (lock.fd >= 0) {
            ids.push_back(id);
        } else if (::wxGetUTCTimeMillis().GetValue() - lock.prepared > kStartTimeoutMs) {
            never_started.push_back(id);
        }
    }
    for (const wxString& id : never_started) {
        Remove(id, 1, _("did not start"));
    }
    for (const wxString& id : ids) {
        auto where = m_locks.find(id);
        const bool open = ChannelRead(where->second.fd, where->second.buffer);
        size_t end = 0;
        while (where != m_locks.end() && (end = where->second.buffer.find('\n')) != std::string::npos) {
            const std::string line = where->second.buffer.substr(0, end);
            where->second.buffer.erase(0, end + 1);
            OnMessage(where->second, line); // can remove the lock
            where = m_locks.find(id);
        }
        if (where != m_locks.end() && !open) {
            // The guard itself was killed. bubblewrap ends together with it
            Remove(id, 1, _("ended unexpectedly"));
        }
    }
}

void AgentLocks::OnMessage(Lock& lock, const std::string& line)
{
    const json message = json::parse(line, nullptr, false);
    if (!message.is_object()) {
        return;
    }
    const std::string event = message.value("event", std::string());
    if (event == "started") {
        lock.pid = message.value("pid", 0);
        if (lock.cancelled) {
            ChannelSend(lock.fd, 's');
            return;
        }
        clCommandEvent started{wxEVT_AGENT_LOCK_STARTED};
        started.SetString(lock.id);
        EventNotifier::Get()->AddPendingEvent(started);
    } else if (event == "ended") {
        Remove(lock.id, message.value("code", 0), wxEmptyString);
    } else if (event == "stopped") {
        clDEBUG() << "AI agent: lock" << lock.id << "stopped in" << message.value("ms", 0) << "ms" << endl;
        Remove(lock.id, 124, wxString::FromUTF8(message.value("why", std::string("stopped"))));
    }
}

void AgentLocks::Remove(const wxString& id, int code, const wxString& why)
{
    const auto where = m_locks.find(id);
    if (where == m_locks.end()) {
        return;
    }
    clCommandEvent ended{wxEVT_AGENT_LOCK_ENDED};
    ended.SetString(id);
    ended.SetInt(code);
    ended.SetFileName(why);
    if (where->second.fd >= 0) {
        ChannelClose(where->second.fd);
    }
    const wxString runtime = where->second.runtime;
    m_locks.erase(where);
    EventNotifier::Get()->AddPendingEvent(ended);
    wxFileName::Rmdir(runtime, wxPATH_RMDIR_RECURSIVE);
    if (m_locks.empty()) {
        m_timer.Stop();
    }
}

bool AgentLocks::WaitForEnd(const std::vector<wxString>& ids)
{
    for (const wxString& id : ids) {
        const auto where = m_locks.find(id);
        if (where == m_locks.end()) {
            continue;
        }
        where->second.cancelled = true;
        if (where->second.fd >= 0) {
            ChannelSend(where->second.fd, 's');
        } else {
            // It did not start yet: without this file it can not
            DeleteStartFile(where->second.runtime + "/spec.json");
        }
    }
    using Clock = std::chrono::steady_clock;
    const auto end = Clock::now() + std::chrono::seconds(5);
    const auto grace = Clock::now() + std::chrono::seconds(1);
    while (Clock::now() < end) {
        Poll();
        const bool waiting = std::ranges::any_of(ids, [&](const wxString& id) {
            const auto where = m_locks.find(id);
            // One that never connected either had no start file, or connects within a moment
            return where != m_locks.end() && (where->second.fd >= 0 || Clock::now() < grace);
        });
        if (!waiting) {
            break;
        }
        Pause();
    }
    bool ended = true;
    for (const wxString& id : ids) {
        const auto where = m_locks.find(id);
        if (where == m_locks.end()) {
            continue;
        }
        if (where->second.fd < 0) {
            m_locks.erase(where);
        } else {
            ended = false;
        }
    }
    return ended;
}

bool AgentLocks::Stop(const wxString& id) { return WaitForEnd({id}); }

bool AgentLocks::StopAll()
{
    std::vector<wxString> ids;
    for (const auto& [id, _] : m_locks) {
        ids.push_back(id);
    }
    return WaitForEnd(ids);
}

std::vector<AgentLocks::Lock> AgentLocks::GetRunning() const
{
    std::vector<Lock> result;
    for (const auto& [_, lock] : m_locks) {
        if (lock.pid > 0) {
            result.push_back(lock);
        }
    }
    return result;
}

const AgentLocks::Lock* AgentLocks::Find(const wxString& id) const
{
    const auto where = m_locks.find(id);
    return where == m_locks.end() ? nullptr : &where->second;
}
