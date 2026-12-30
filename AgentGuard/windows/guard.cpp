// codelite-agent-guard.exe: the Windows side of AgentGuard/main.cpp. Same start file, same messages to CodeLite.
//
//   codelite-agent-guard check                  prints what is missing (JSON)
//   codelite-agent-guard run <spec.json>        see ReadSpec(). The file is deleted first
//   codelite-agent-guard safepoint ...          copies of the project, see SafePoints.hpp
//   codelite-agent-guard inside-check|steps     used only inside a lock
//
// The wall is not this program: it is Windows, through MXC (files, internet, clipboard) and Smokescreen (which
// addresses can be reached). This program starts them with the right options, checks the result from inside the lock,
// and ends everything when CodeLite says so, when CodeLite dies, and when CodeLite hangs.
//
// Everything fails closed: without a lock that passes the check, nothing starts.

#ifdef _WIN32

#include "../Process.hpp"
#include "../Rules.hpp"
#include "../SafePoints.hpp"
#include "Lock.hpp"
#include "WinUtil.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <shellapi.h>
#include <thread>
#include <winsock2.h>
#include <ws2tcpip.h>

using json = nlohmann::json;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using WinUtil::Handle;
using WinUtil::Utf8;
using WinUtil::Wide;

namespace
{
constexpr auto kHangTimeout = std::chrono::seconds(15);
constexpr DWORD kMaxProcesses = 2000; // an endless loop must not stop the whole computer
constexpr size_t kMaxGitSearch = 300000;

std::string Text(const fs::path& path) { return Utf8(path.wstring()); }
fs::path Path(const std::string& text) { return fs::path(Wide(text)); }

std::wstring Env(const wchar_t* name)
{
    const wchar_t* value = _wgetenv(name);
    return value != nullptr ? value : L"";
}

struct Spec {
    std::string kind; // agent, run
    std::vector<std::string> command;
    std::vector<std::string> login; // only agents: started first, when there is no login yet
    std::vector<std::string> first; // only agents: the try to continue the conversation
    std::string cwd;
    std::vector<std::string> writable;
    std::vector<std::string> readonly;
    std::vector<std::string> ownFolders;
    std::vector<std::string> ownWritable;
    std::string home;
    std::map<std::string, std::string> env;
    std::string network; // none, hosts, public
    std::vector<std::string> hosts;
    std::string upstreamProxy;
    std::string runtime;
    std::string control; // the named pipe on which CodeLite waits
    std::string id;
    DWORD codelite{0}; // the process of CodeLite
    bool gitReadOnly{true};
    bool quiet{false};
};

Spec ReadSpec(const std::string& file)
{
    std::ifstream in(Path(file), std::ios::binary);
    if (!in) {
        Refuse("The start file is missing.");
    }
    const auto j = json::parse(in, nullptr, false);
    in.close();
    DeleteFileW(Wide(file).c_str()); // it can hold keys
    if (!j.is_object()) {
        Refuse("The start file is damaged.");
    }
    Spec s;
    try {
        s.kind = j.at("kind").get<std::string>();
        s.command = j.at("command").get<std::vector<std::string>>();
        s.login = j.value("login", s.login);
        s.first = j.value("first", s.first);
        s.cwd = j.at("cwd").get<std::string>();
        s.writable = j.at("writable").get<std::vector<std::string>>();
        s.readonly = j.value("readonly", s.readonly);
        s.ownFolders = j.value("own_folders", s.ownFolders);
        s.ownWritable = j.value("own_writable", s.ownWritable);
        s.home = j.value("home", "");
        s.env = j.value("env", s.env);
        s.network = j.at("network").get<std::string>();
        s.hosts = j.value("hosts", s.hosts);
        s.upstreamProxy = j.value("upstream_proxy", "");
        s.runtime = j.at("runtime").get<std::string>();
        s.control = j.value("control", "");
        s.id = j.value("id", "");
        s.codelite = j.value("codelite_pid", 0);
        s.gitReadOnly = j.value("git_read_only", true);
        s.quiet = j.value("quiet", false);
    } catch (const std::exception& e) {
        Refuse(std::string("The start file is not complete: ") + e.what());
    }
    return s;
}

bool IsElevated()
{
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) {
        return true;
    }
    const Handle token(raw);
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    return !GetTokenInformation(token.Get(), TokenElevation, &elevation, sizeof(elevation), &size) ||
           elevation.TokenIsElevated != 0;
}

/// Checks the start file and turns every folder into its real path
void CheckSpec(Spec& s)
{
    if (s.kind != "agent" && s.kind != "run") {
        Refuse("Unknown kind of lock.");
    }
    if (s.command.empty() || s.command[0].empty()) {
        Refuse("There is no program to start.");
    }
    if (s.writable.empty()) {
        Refuse("No folder is permitted.");
    }
    const fs::path profile = Lock::UserProfile();
    std::string why;
    for (auto& folder : s.writable) {
        const auto real = AgentRules::CheckFolder(folder, profile, AgentRules::Share::kWritable, why);
        if (!real) {
            Refuse(folder + ": " + why + ".");
        }
        folder = Text(*real);
    }
    std::vector<std::string> readonly;
    for (const auto& folder : s.readonly) {
        std::error_code ec;
        if (const auto real = AgentRules::CheckFolder(folder, profile, AgentRules::Share::kReadOnly, why)) {
            readonly.push_back(Text(*real));
        } else if (fs::exists(Path(folder), ec)) {
            Refuse(folder + ": " + why + ".");
        }
    }
    s.readonly = readonly;

    std::vector<fs::path> folders;
    for (const auto& folder : s.writable) {
        folders.push_back(Path(folder));
    }
    const auto cwd = AgentRules::ResolveInside(s.cwd, folders);
    if (!cwd) {
        Refuse("The start folder is outside the permitted folders.");
    }
    s.cwd = Text(*cwd);

    if (s.network != "none" && s.network != "hosts" && s.network != "public") {
        Refuse("Unknown internet setting.");
    }
    if (s.kind == "agent" && !s.ownWritable.empty()) {
        Refuse("An agent never gets a folder of CodeLite.");
    }
    if (s.kind == "agent" && s.network == "public") {
        Refuse("An agent never gets the open internet.");
    }
    if (s.network == "hosts" && s.hosts.empty()) {
        s.network = "none";
    }
    for (const auto& host : s.hosts) {
        if (!AgentRules::IsHostName(host)) {
            Refuse("Not a valid address: " + AgentRules::MakeVisible(host, false));
        }
    }
    const auto runtime = WinUtil::RealPath(Path(s.runtime));
    if (!runtime) {
        Refuse("The private folder of the lock is missing.");
    }
    s.runtime = Text(*runtime);
    for (const auto& folder : folders) {
        std::error_code ec;
        if (AgentRules::IsInside(*runtime, folder)) {
            Refuse("The private folder of the lock is inside a permitted folder.");
        }
        if (!s.home.empty() && AgentRules::IsInside(fs::weakly_canonical(Path(s.home), ec), folder)) {
            Refuse("The home folder of the agent is inside a permitted folder.");
        }
    }
    if (!s.upstreamProxy.empty()) {
        const std::string prefix = "http://";
        const auto colon = s.upstreamProxy.rfind(':');
        in_addr address{};
        if (s.upstreamProxy.rfind(prefix, 0) != 0 || colon <= prefix.size() ||
            inet_pton(AF_INET, s.upstreamProxy.substr(prefix.size(), colon - prefix.size()).c_str(), &address) != 1 ||
            s.upstreamProxy.find_first_not_of("0123456789", colon + 1) != std::string::npos) {
            Refuse("The proxy of your network must look like http://10.0.0.1:3128.");
        }
    }
    if (IsElevated()) {
        Refuse("Do not run agents as the administrator.");
    }
}

// ---------------------------------------------------------------------------
// Programs
// ---------------------------------------------------------------------------

/// Everything that we start belongs to this job. When this program ends, for whatever reason, Windows ends them all
HANDLE Job()
{
    static const Handle job = [] {
        Handle h(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
        limit.BasicLimitInformation.ActiveProcessLimit = kMaxProcesses;
        if (!h || !SetInformationJobObject(h.Get(), JobObjectExtendedLimitInformation, &limit, sizeof(limit))) {
            Refuse("Windows did not make the job that ends the programs.");
        }
        return h;
    }();
    return job.Get();
}

/// Starts a program in our job. The handles become its input, output and errors
Handle Start(const std::vector<std::string>& args, HANDLE in, HANDLE out, HANDLE err)
{
    std::wstring line = Wide(MxcPolicy::CommandLine(args));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = out;
    si.hStdError = err;
    for (const HANDLE h : {in, out, err}) {
        SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    }
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(Wide(args[0]).c_str(),
                        line.data(),
                        nullptr,
                        nullptr,
                        TRUE,
                        CREATE_SUSPENDED,
                        nullptr,
                        nullptr,
                        &si,
                        &info)) {
        return Handle();
    }
    Handle process(info.hProcess);
    const Handle thread(info.hThread);
    if (!AssignProcessToJobObject(Job(), process.Get())) {
        TerminateProcess(process.Get(), 1);
        return Handle();
    }
    ResumeThread(thread.Get());
    return process;
}

Handle OpenNul()
{
    return Handle(CreateFileW(
        L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
}

std::pair<Handle, Handle> Pipe()
{
    HANDLE read = nullptr;
    HANDLE write = nullptr;
    if (!CreatePipe(&read, &write, nullptr, 0)) {
        Refuse("No pipe.");
    }
    return {Handle(read), Handle(write)};
}

std::string ReadAll(HANDLE h)
{
    std::string text;
    char buffer[65536];
    DWORD n = 0;
    while (ReadFile(h, buffer, sizeof(buffer), &n, nullptr) && n > 0) {
        text.append(buffer, n);
    }
    return text;
}

DWORD ExitCode(HANDLE process)
{
    WaitForSingleObject(process, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process, &code);
    return code;
}

// ---------------------------------------------------------------------------
// The gate
// ---------------------------------------------------------------------------

struct Gate {
    Handle process;
    int port{0};
};

SOCKET Listen(int& port)
{
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int length = sizeof(address);
    if (s == INVALID_SOCKET || bind(s, reinterpret_cast<sockaddr*>(&address), length) != 0 || listen(s, 8) != 0 ||
        getsockname(s, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        Refuse("No port on this computer.");
    }
    SetHandleInformation(reinterpret_cast<HANDLE>(s), HANDLE_FLAG_INHERIT, 0);
    port = ntohs(address.sin_port);
    return s;
}

bool Connects(int port)
{
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<u_short>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const bool up = connect(s, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
    closesocket(s);
    return up;
}

/// A path inside a YAML text in quotes
std::string YamlPath(const fs::path& path)
{
    std::string text = Text(path);
    std::ranges::replace(text, '\\', '/');
    return text;
}

Gate StartGate(const Spec& s)
{
    Gate gate;
    const fs::path proxy = Lock::FindGate();
    if (proxy.empty()) {
        Refuse("The internet gate is not installed. See the page about AI agents on Windows.");
    }
    const fs::path folder = Path(s.runtime);

    // Which names can be reached. Smokescreen itself refuses this computer and the home network, for every name
    std::string acl = "---\nversion: v1\nservices: []\ndefault:\n  name: default\n  project: codelite\n  action: ";
    if (s.network == "public") {
        acl += "open\n";
    } else {
        acl += "enforce\n  allowed_domains:\n";
        for (const auto& host : s.hosts) {
            acl += "    - \"" + host + "\"\n"; // only letters, digits, dots and dashes (checked)
        }
    }
    WriteFile(Text(folder / "acl.yaml"), acl);
    closesocket(Listen(gate.port));
    WriteFile(Text(folder / "gate.yaml"),
              "---\nip: 127.0.0.1\nport: " + std::to_string(gate.port) + "\nacl_file: \"" +
                  YamlPath(folder / "acl.yaml") +
                  "\"\nallow_missing_role: true\nconnect_timeout: 15s\nmax_concurrent_connect_tunnels: 200\n");

    std::vector<std::string> args{Text(proxy),
                                  "--config-file",
                                  Text(folder / "gate.yaml"),
                                  "--additional-error-message-on-deny",
                                  "CodeLite closed this address in the lock. See: codelite-tools help internet"};
    if (!s.upstreamProxy.empty()) {
        args.insert(args.end(),
                    {"--upstream-http-proxy-addr", s.upstreamProxy, "--upstream-https-proxy-addr", s.upstreamProxy});
        const std::string address = s.upstreamProxy.substr(s.upstreamProxy.rfind('/') + 1);
        args.insert(args.end(), {"--allow-address", address});
        if (address.rfind("127.", 0) == 0) {
            args.push_back("--allow-self-connections");
        }
    }
    const Handle nul = OpenNul();
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    const Handle log(CreateFileW(
        (folder / "gate.log").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, nullptr));
    gate.process = Start(args, nul.Get(), log.Get(), log.Get());
    for (int i = 0; gate.process && i < 200; ++i) {
        if (WaitForSingleObject(gate.process.Get(), 0) == WAIT_OBJECT_0) {
            break;
        }
        if (Connects(gate.port)) {
            return gate;
        }
        Sleep(25);
    }
    Refuse("The internet gate did not start. See " + Text(folder / "gate.log"));
}

// ---------------------------------------------------------------------------
// The lock
// ---------------------------------------------------------------------------

/// The request for MXC. This decides what the lock can see: read it with care
MxcPolicy::Request MakeRequest(const Spec& s, const std::vector<std::string>& command, int port)
{
    const fs::path runtime = Path(s.runtime);
    const fs::path home = s.home.empty() ? runtime / "home" : Path(s.home);
    MxcPolicy::Request r;
    r.id = "codelite-" + WinUtil::RandomName();
    r.command = command;
    r.cwd = s.cwd;
    r.proxyPort = port;

    std::error_code ec;
    const auto add = [&ec](std::vector<std::string>& list, const fs::path& path) {
        if (fs::exists(path, ec)) {
            list.push_back(Text(path));
        }
    };
    for (const auto& folder : s.writable) {
        r.writable.push_back(folder);
    }
    for (const auto& folder : s.ownWritable) {
        add(r.writable, Path(folder));
    }
    add(r.writable, home);
    add(r.writable, runtime / "door"); // requests to CodeLite
    add(r.writable, runtime / "tmp");
    add(r.readonly, runtime / "in");
    add(r.readonly, runtime / "bin"); // codelite-tools
    for (const auto& folder : s.ownFolders) {
        add(r.readonly, Path(folder));
    }
    for (const auto& folder : s.readonly) {
        r.readonly.push_back(folder);
        for (const auto& secret : AgentRules::FindSecretFiles(Path(folder), Lock::UserProfile())) {
            r.hidden.push_back(Text(secret));
        }
    }
    if (s.gitReadOnly) {
        for (const auto& folder : s.writable) {
            bool complete = false;
            for (const auto& git : AgentRules::FindGitFolders(Path(folder), kMaxGitSearch, complete)) {
                if (const auto real = WinUtil::RealPath(git)) {
                    r.readonly.push_back(Text(*real));
                }
            }
        }
    }

    r.env = Lock::BaseEnvironment(home, runtime / "tmp");
    r.env["CODELITE_LOCK"] = s.kind;
    r.env["CODELITE_DOOR"] = Text(runtime / "door");
    if (port != 0) {
        r.env["NO_PROXY"] = "localhost,127.0.0.1,::1";
        r.env["NODE_USE_ENV_PROXY"] = "1";
    }
    for (const auto& [name, value] : s.env) {
        if (name == "PATH" || name == "Path") {
            r.env["PATH"] = value + ";" + r.env["PATH"];
        } else {
            r.env[name] = value;
        }
    }
    r.env["PATH"] = Text(runtime / "bin") + ";" + r.env["PATH"];
    return r;
}

std::vector<std::string> ExecutorCommand(const MxcPolicy::Request& request, const fs::path& config)
{
    WriteFile(Text(config), MxcPolicy::Make(request).dump(2, ' ', false, json::error_handler_t::replace));
    return {Text(Lock::FindExecutor()), "--config", Text(config)};
}

/// Looks at the lock from inside, with the same rules that the program gets. Any surprise means: do not start
void CheckFromInside(const Spec& s, int port)
{
    const fs::path runtime = Path(s.runtime);
    // A file of the user and a program on this computer that the lock must not reach
    const fs::path canary = Lock::UserProfile() / ("codelite-lock-test-" + WinUtil::RandomName() + ".txt");
    WriteFile(Text(canary), "If you read this in an agent, its lock is broken.\n");
    struct Remove {
        fs::path path;
        ~Remove() { DeleteFileW(path.c_str()); }
    } remove{canary};
    int closedPort = 0;
    const SOCKET other = Listen(closedPort);

    json params{{"canary", Text(canary)},
                {"profile", Text(Lock::UserProfile())},
                {"git", s.gitReadOnly ? json(s.writable) : json::array()},
                {"writable", s.writable},
                {"closed_port", closedPort},
                {"gate_port", port},
                {"codelite", s.codelite},
                {"guard", GetCurrentProcessId()}};
    WriteFile(Text(runtime / "in" / "check.json"), params.dump());
    const auto request = MakeRequest(
        s,
        {Text(runtime / "bin" / "codelite-agent-guard.exe"), "inside-check", Text(runtime / "in" / "check.json")},
        port);
    const auto args = ExecutorCommand(request, runtime / "check-config.json");

    auto [read, write] = Pipe();
    const Handle nul = OpenNul();
    const Handle process = Start(args, nul.Get(), write.Get(), write.Get());
    write.Reset();
    std::string text = process ? ReadAll(read.Get()) : std::string();
    const bool good = process && ExitCode(process.Get()) == 0 && text.find("lock-ok") != std::string::npos;
    closesocket(other);
    if (!good) {
        DeleteFileW(canary.c_str()); // Refuse() ends the program at once
        std::erase(text, '\r'); // else it shows as "\x0d"
        Refuse("The check of the lock failed. " + AgentRules::MakeVisible(text.substr(0, 2000), true));
    }
}

// ---------------------------------------------------------------------------
// Watching and stopping
// ---------------------------------------------------------------------------

HANDLE g_stopEvent = nullptr;

BOOL WINAPI OnConsole(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        return TRUE; // Ctrl+C is for the program in the lock
    }
    SetEvent(g_stopEvent); // the terminal was closed
    Sleep(5000);
    return TRUE;
}

/// The connection to CodeLite: it sends "h" as a sign of life, and "s" for stop. The end of the connection means that
/// CodeLite is gone
Handle ConnectControl(const Spec& s)
{
    if (s.control.rfind("\\\\.\\pipe\\codelite-agent-", 0) != 0) {
        Refuse("CodeLite does not answer.");
    }
    for (int i = 0; i < 50; ++i) {
        Handle pipe(CreateFileW(Wide(s.control).c_str(),
                                GENERIC_READ | GENERIC_WRITE,
                                0,
                                nullptr,
                                OPEN_EXISTING,
                                SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
                                nullptr));
        if (pipe) {
            return pipe;
        }
        Sleep(100);
    }
    Refuse("CodeLite does not answer.");
}

void Tell(HANDLE control, json message, const std::string& id)
{
    message["id"] = id;
    const std::string text = message.dump() + "\n";
    DWORD n = 0;
    WriteFile(control, text.data(), static_cast<DWORD>(text.size()), &n, nullptr);
}

/// Ends every program of the job, and waits until Windows says that none is left
bool EndAll()
{
    TerminateJobObject(Job(), kExitStopped);
    const auto begin = Clock::now();
    while (Clock::now() - begin < std::chrono::seconds(10)) {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
        if (QueryInformationJobObject(Job(), JobObjectBasicAccountingInformation, &info, sizeof(info), nullptr) &&
            info.ActiveProcesses == 0) {
            return true;
        }
        Sleep(5);
    }
    return false;
}

int Check()
{
    json missing = json::array();
    if (Lock::FindExecutor().empty()) {
        missing.push_back("wxc-exec");
    }
    if (Lock::FindGate().empty()) {
        missing.push_back("codelite-agent-gate");
    }
    if (FindTool("git").empty()) {
        missing.push_back("git");
    }
    std::string why;
    const bool allowed = !Lock::FindExecutor().empty() && Lock::IsAvailable(false, why);
    std::cout << json{{"missing", missing}, {"lock_allowed", allowed}, {"why", why}}.dump() << std::endl;
    return missing.empty() && allowed ? 0 : 1;
}

void CopyProgram(const fs::path& from, const fs::path& to)
{
    if (!CopyFileW(from.c_str(), to.c_str(), FALSE)) {
        Refuse("A program of CodeLite is missing: " + Text(from.filename()));
    }
}

int Run(const std::string& specFile)
{
    Spec s = ReadSpec(specFile);
    CheckSpec(s);
    if (Lock::FindExecutor().empty()) {
        Refuse("MXC is not installed. See the page about AI agents on Windows.");
    }

    const fs::path runtime = Path(s.runtime);
    std::error_code ec;
    for (const char* name : {"in", "door", "tmp", "bin", "home"}) {
        fs::create_directories(runtime / name, ec);
    }
    if (!s.home.empty()) {
        fs::create_directories(Path(s.home), ec);
    }
    // The lock gets its own copies, so that the folder of CodeLite does not have to be shared
    CopyProgram(Lock::OwnFolder() / "codelite-agent-guard.exe", runtime / "bin" / "codelite-agent-guard.exe");
    CopyProgram(Lock::OwnFolder() / "codelite-tools.exe", runtime / "bin" / "codelite-tools.exe");
    if (s.kind == "agent") {
        // There is no browser in the lock. With this name, the helper asks CodeLite to open the page
        CopyProgram(Lock::OwnFolder() / "codelite-tools.exe", runtime / "bin" / "xdg-open.exe");
    }

    const Handle control = ConnectControl(s);
    Tell(control.Get(), {{"event", "hello"}}, s.id);

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SetConsoleCtrlHandler(OnConsole, TRUE);

    // No repository yet: keep the place, or the agent could make one with commands in it that git then runs
    std::vector<fs::path> placeHolders;
    if (s.gitReadOnly) {
        for (const auto& folder : s.writable) {
            const fs::path git = Path(folder) / ".git";
            if (!fs::exists(fs::symlink_status(git, ec)) && fs::create_directory(git, ec)) {
                placeHolders.push_back(git);
            }
        }
    }
    static std::vector<fs::path> s_placeHolders; // Refuse() ends the program: clean up then too
    s_placeHolders = placeHolders;
    std::atexit([] {
        for (const auto& git : s_placeHolders) {
            RemoveDirectoryW(git.c_str()); // only works when it is empty
        }
    });

    // Without this answer of Windows nothing starts
    std::string why;
    bool secrets = false;
    for (const auto& folder : s.readonly) {
        secrets = secrets || !AgentRules::FindSecretFiles(Path(folder), Lock::UserProfile()).empty();
    }
    if (!Lock::IsAvailable(secrets, why)) {
        Refuse(why);
    }

    Gate gate;
    if (s.network != "none") {
        gate = StartGate(s);
    }
    CheckFromInside(s, gate.port);

    std::vector<std::string> command = s.command;
    if (!s.login.empty() || !s.first.empty()) {
        WriteFile(Text(runtime / "in" / "steps.json"),
                  json{{"login", s.login}, {"first", s.first}, {"normal", s.command}}.dump());
        command = {Text(runtime / "bin" / "codelite-agent-guard.exe"), "steps", Text(runtime / "in" / "steps.json")};
    }
    const auto args = ExecutorCommand(MakeRequest(s, command, gate.port), runtime / "config.json");
    const Handle process =
        Start(args, GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE));
    if (!process) {
        Refuse("MXC did not start.");
    }
    Tell(control.Get(), {{"event", "started"}, {"pid", GetProcessId(process.Get())}}, s.id);

    std::string reason;
    auto lastSign = Clock::now();
    while (true) {
        const HANDLE events[2] = {process.Get(), g_stopEvent};
        const DWORD signal = WaitForMultipleObjects(2, events, FALSE, 50);
        if (signal == WAIT_OBJECT_0) {
            const DWORD code = ExitCode(process.Get());
            DeleteFileW((runtime / "config.json").c_str()); // it can hold keys
            EndAll();                                       // nothing that the program started stays
            Tell(control.Get(), {{"event", "ended"}, {"code", code}}, s.id);
            return static_cast<int>(code);
        }
        if (signal == WAIT_OBJECT_0 + 1) {
            reason = "stopped";
        }
        DWORD waiting = 0;
        if (!PeekNamedPipe(control.Get(), nullptr, 0, nullptr, &waiting, nullptr)) {
            reason = "CodeLite ended";
        } else if (waiting > 0) {
            char buffer[256];
            DWORD n = 0;
            if (ReadFile(control.Get(), buffer, sizeof(buffer), &n, nullptr) && n > 0) {
                lastSign = Clock::now();
                if (std::find(buffer, buffer + n, 's') != buffer + n) {
                    reason = "stopped";
                }
            }
        }
        if (Clock::now() - lastSign > kHangTimeout) {
            reason = "CodeLite did not answer";
        }
        if (!reason.empty()) {
            break;
        }
    }

    // Stop. First the way out, then the programs
    const auto begin = Clock::now();
    if (gate.process) {
        TerminateProcess(gate.process.Get(), 0);
    }
    const bool ended = EndAll();
    DeleteFileW((runtime / "config.json").c_str());
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begin).count();
    Tell(control.Get(), {{"event", "stopped"}, {"why", reason}, {"ms", ms}, {"complete", ended}}, s.id);
    if (!s.quiet) {
        std::cerr << "\r\nCodeLite ended this program and everything it started (" << reason << ")." << std::endl;
    }
    return kExitStopped;
}
} // namespace

int Lock::RunAndWait(const MxcPolicy::Request& request,
                     const fs::path& config,
                     const std::string& input,
                     std::string& output)
{
    return RunTool(ExecutorCommand(request, config), {}, input, output);
}

void Refuse(const std::string& why)
{
    std::cerr << "CodeLite: the lock was not started. " << why << std::endl;
    std::exit(kExitRefused);
}

std::string FindTool(const std::string& name)
{
    if (name != "git") {
        return {};
    }
    for (const wchar_t* variable : {L"ProgramFiles", L"LOCALAPPDATA"}) {
        const fs::path base = fs::path(Env(variable)) / (std::wstring(variable) == L"LOCALAPPDATA" ? L"Programs" : L"");
        std::error_code ec;
        if (const fs::path git = base / "Git" / "cmd" / "git.exe"; !Env(variable).empty() && fs::exists(git, ec)) {
            return Text(git);
        }
    }
    return {};
}

void WriteFile(const std::string& path, const std::string& text)
{
    const Handle h = WinUtil::OpenNoLink(Path(path), GENERIC_WRITE, 0, OPEN_ALWAYS);
    DWORD n = 0;
    if (!h || !::WriteFile(h.Get(), text.data(), static_cast<DWORD>(text.size()), &n, nullptr) || n != text.size() ||
        !SetEndOfFile(h.Get())) {
        Refuse("Could not write " + path);
    }
}

int RunTool(const std::vector<std::string>& args,
            const std::map<std::string, std::string>&,
            const std::string& input,
            std::string& output)
{
    auto [inRead, inWrite] = Pipe();
    auto [outRead, outWrite] = Pipe();
    auto [errRead, errWrite] = Pipe();
    const Handle process = Start(args, inRead.Get(), outWrite.Get(), errWrite.Get());
    inRead.Reset();
    outWrite.Reset();
    errWrite.Reset();
    if (!process) {
        return 127;
    }
    std::string errors;
    std::thread errorReader([&errors, &errRead] { errors = ReadAll(errRead.Get()); });
    std::thread writer([&input, &inWrite] {
        DWORD n = 0;
        for (size_t sent = 0; sent < input.size(); sent += n) {
            if (!::WriteFile(
                    inWrite.Get(), input.data() + sent, static_cast<DWORD>(input.size() - sent), &n, nullptr)) {
                break;
            }
        }
        inWrite.Reset();
    });
    output += ReadAll(outRead.Get());
    writer.join();
    errorReader.join();
    const int code = static_cast<int>(ExitCode(process.Get()));
    if (code != 0) {
        output += errors;
    }
    return code;
}

int main()
{
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> args;
    for (int i = 0; wide != nullptr && i < count; ++i) {
        args.push_back(Utf8(wide[i]));
    }
    WSADATA data{};
    WSAStartup(MAKEWORD(2, 2), &data);
    try {
        if (args.size() == 2 && args[1] == "check") {
            return Check();
        }
        if (args.size() > 2 && args[1] == "safepoint") {
            return SafePointCommand({args.begin() + 2, args.end()});
        }
        if (args.size() == 3 && args[1] == "run") {
            return Run(args[2]);
        }
        if (args.size() == 3 && args[1] == "inside-check") {
            return Lock::InsideCheck(args[2]);
        }
        if (args.size() == 3 && args[1] == "steps") {
            return Lock::Steps(args[2]);
        }
    } catch (const std::exception& e) {
        Refuse(e.what());
    }
    std::cerr << "Usage: codelite-agent-guard check | run <file> | safepoint ...\n";
    return 2;
}

#endif
