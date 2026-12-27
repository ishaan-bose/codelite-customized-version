// codelite-agent-guard: starts a program in a lock, and ends it.
//
//   codelite-agent-guard check                  prints which of the needed tools are missing (JSON)
//   codelite-agent-guard run <spec.json>        see ReadSpec() for the content of the file. The file is deleted first
//   codelite-agent-guard safepoint ...          copies of the project, see SafePoints.hpp
//
// The wall is not this program: it is Linux, through bubblewrap (files, processes, network) and Smokescreen (which
// addresses can be reached). This program only starts them with the right options, checks the result from inside the
// lock, and ends everything when CodeLite says so, when CodeLite dies, and when CodeLite hangs.

#include "Process.hpp"
#include "Rules.hpp"
#include "SafePoints.hpp"
#include "json.hpp"

#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <map>
#include <netinet/in.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

using json = nlohmann::json;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock; // does not count the time that the computer sleeps

namespace
{
constexpr int kProxyPort = 3128; // inside the lock, which has a network of its own
constexpr auto kHangTimeout = std::chrono::seconds(15);
constexpr size_t kMaxGitSearch = 300000;

fs::path OwnFolder() { return fs::canonical("/proc/self/exe").parent_path(); }

/// The gate (Smokescreen) is installed beside this program, or by scripts/install-agent-tools.sh
std::string FindGate()
{
    for (const fs::path& path : {OwnFolder() / "codelite-agent-gate",
                                 fs::path("/usr/local/bin/codelite-agent-gate"),
                                 fs::path("/usr/bin/codelite-agent-gate")}) {
        if (access(path.c_str(), X_OK) == 0) {
            return path;
        }
    }
    return {};
}

struct Spec {
    std::string kind; // agent, run
    std::vector<std::string> command;
    std::string cwd;
    std::vector<std::string> writable;
    std::vector<std::string> readonly;    // shared by the user
    std::vector<std::string> ownFolders;  // read-only folders of CodeLite itself (language server settings, tools)
    std::vector<std::string> ownWritable; // folders of CodeLite itself for the results of a build. Not for agents
    // Files in ownFolders that programs insist on writing. In the lock, the text goes to a file that is thrown away
    std::vector<std::string> ownScratch;
    std::vector<std::pair<std::string, std::string>> snapshots; // file to show -> place in the lock, read-only
    std::string home; // a folder that becomes the home folder of the lock. Empty: a new one
    std::map<std::string, std::string> env;
    std::string network; // none, hosts, public
    std::vector<std::string> hosts;
    std::string upstreamProxy; // http://host:port, for a computer that reaches the internet only through a proxy
    std::string runtime;       // a private folder of this lock. The files in its folder "in" are visible in the lock
    std::string control;       // the socket on which CodeLite waits
    std::string id;            // the name of this lock, for CodeLite
    bool gitReadOnly{true};
    bool quiet{false};

    fs::path userHome;
};

Spec ReadSpec(const std::string& path)
{
    struct stat st {
    };
    if (lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077) != 0) {
        Refuse("The start file is missing, or others can read it.");
    }
    std::ifstream in(path);
    const auto j = json::parse(in, nullptr, false);
    in.close();
    unlink(path.c_str()); // it can hold keys
    if (!j.is_object()) {
        Refuse("The start file is damaged.");
    }

    Spec s;
    try {
        s.kind = j.at("kind").get<std::string>();
        s.command = j.at("command").get<std::vector<std::string>>();
        s.cwd = j.at("cwd").get<std::string>();
        s.writable = j.at("writable").get<std::vector<std::string>>();
        s.readonly = j.value("readonly", s.readonly);
        s.ownFolders = j.value("own_folders", s.ownFolders);
        s.ownWritable = j.value("own_writable", s.ownWritable);
        s.ownScratch = j.value("own_scratch", s.ownScratch);
        s.snapshots = j.value("snapshots", s.snapshots);
        s.home = j.value("home", "");
        s.env = j.value("env", s.env);
        s.network = j.at("network").get<std::string>();
        s.hosts = j.value("hosts", s.hosts);
        s.upstreamProxy = j.value("upstream_proxy", "");
        s.runtime = j.at("runtime").get<std::string>();
        s.control = j.value("control", s.runtime + "/control.sock");
        s.id = j.value("id", "");
        s.gitReadOnly = j.value("git_read_only", true);
        s.quiet = j.value("quiet", false);
    } catch (const std::exception& e) {
        Refuse(std::string("The start file is not complete: ") + e.what());
    }
    const char* home = getenv("HOME");
    s.userHome = home != nullptr ? home : "";
    return s;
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
    std::string why;
    for (auto& folder : s.writable) {
        const auto real = AgentRules::CheckFolder(folder, s.userHome, AgentRules::Share::kWritable, why);
        if (!real) {
            Refuse(folder + ": " + why + ".");
        }
        folder = real->string();
    }
    std::vector<std::string> readonly;
    for (const auto& folder : s.readonly) {
        // A shared folder that was removed is no reason to stop
        if (const auto real = AgentRules::CheckFolder(folder, s.userHome, AgentRules::Share::kReadOnly, why)) {
            readonly.push_back(real->string());
            if (real->string() != folder && access(folder.c_str(), F_OK) == 0) {
                readonly.push_back(folder); // the same thing under the name that programs use
            }
        } else if (access(folder.c_str(), F_OK) == 0) {
            Refuse(folder + ": " + why + ".");
        }
    }
    s.readonly = readonly;

    std::vector<fs::path> folders(s.writable.begin(), s.writable.end());
    const auto cwd = AgentRules::ResolveInside(s.cwd, folders);
    if (!cwd) {
        Refuse("The start folder is outside the permitted folders.");
    }
    s.cwd = cwd->string();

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

    struct stat st {
    };
    if (lstat(s.runtime.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != getuid() ||
        (st.st_mode & 077) != 0) {
        Refuse("The private folder of the lock is missing, or others can read it.");
    }
    for (const auto& folder : folders) {
        if (AgentRules::IsInside(fs::canonical(s.runtime), folder)) {
            Refuse("The private folder of the lock is inside a permitted folder.");
        }
        if (!s.home.empty() && AgentRules::IsInside(fs::weakly_canonical(s.home), folder)) {
            Refuse("The home folder of the agent is inside a permitted folder.");
        }
    }
    if (!s.upstreamProxy.empty()) {
        const std::string prefix = "http://";
        sockaddr_in address{};
        const auto colon = s.upstreamProxy.rfind(':');
        if (s.upstreamProxy.rfind(prefix, 0) != 0 || colon <= prefix.size() ||
            inet_pton(AF_INET,
                      s.upstreamProxy.substr(prefix.size(), colon - prefix.size()).c_str(),
                      &address.sin_addr) != 1 ||
            s.upstreamProxy.find_first_not_of("0123456789", colon + 1) != std::string::npos) {
            Refuse("The proxy of your network must look like http://10.0.0.1:3128.");
        }
    }
    if (geteuid() == 0 && getenv("CODELITE_AGENT_ALLOW_ROOT") == nullptr) {
        Refuse("Do not run agents as the administrator (root).");
    }
}

// ---------------------------------------------------------------------------
// The gate
// ---------------------------------------------------------------------------

struct Gate {
    pid_t proxy{-1};
    pid_t bridge{-1};
    std::string socket;
};

int FreePort()
{
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(address);
    int port = 0;
    if (bind(fd, reinterpret_cast<sockaddr*>(&address), length) == 0 &&
        getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) == 0) {
        port = ntohs(address.sin_port);
    }
    close(fd);
    return port;
}

Gate StartGate(const Spec& s)
{
    Gate gate;
    const std::string proxy = FindGate();
    const std::string socat = FindTool("socat");
    if (proxy.empty() || socat.empty()) {
        Refuse("The internet gate is not installed. Use Tools > Set Up This Computer in CodeLite.");
    }
    const fs::path folder(s.runtime);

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
    WriteFile(folder / "acl.yaml", acl);

    const int port = FreePort();
    std::string config = "---\nip: 127.0.0.1\nport: " + std::to_string(port) + "\nacl_file: \"" +
                         (folder / "acl.yaml").string() + "\"\nallow_missing_role: true\nconnect_timeout: 15s\n" +
                         "max_concurrent_connect_tunnels: 200\n";
    WriteFile(folder / "gate.yaml", config);

    std::vector<std::string> args{proxy,
                                  "--config-file",
                                  (folder / "gate.yaml").string(),
                                  "--additional-error-message-on-deny",
                                  "CodeLite closed this address in the lock. See: codelite-tools help internet"};
    std::map<std::string, std::string> env{{"PATH", "/usr/bin:/bin"}};
    if (!s.upstreamProxy.empty()) {
        args.insert(args.end(),
                    {"--upstream-http-proxy-addr", s.upstreamProxy, "--upstream-https-proxy-addr", s.upstreamProxy});
        // The gate refuses the own computer and the home network. The proxy that the user entered is the one exception
        const std::string address = s.upstreamProxy.substr(s.upstreamProxy.rfind('/') + 1);
        args.insert(args.end(), {"--allow-address", address});
        if (address.rfind("127.", 0) == 0) {
            args.push_back("--allow-self-connections");
        }
    }

    const int null = OpenNull();
    const int log = open((folder / "gate.log").c_str(), O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
    gate.proxy = Start(args, env, {{null, 0}, {log, 1}, {log, 2}});

    gate.socket = (folder / "in" / "gate.sock").string();
    gate.bridge =
        Start({socat, "UNIX-LISTEN:" + gate.socket + ",fork,mode=600", "TCP:127.0.0.1:" + std::to_string(port)},
              env,
              {{null, 0}, {null, 1}, {null, 2}});
    close(log);

    // Wait until both answer. If they never do, nothing gets out: the lock has no other way
    for (int i = 0; i < 200; ++i) {
        const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        const bool up = connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
        close(fd);
        if (up && access(gate.socket.c_str(), F_OK) == 0) {
            close(null);
            return gate;
        }
        if (waitpid(gate.proxy, nullptr, WNOHANG) == gate.proxy) {
            break;
        }
        usleep(25 * 1000);
    }
    Refuse("The internet gate did not start. See " + (folder / "gate.log").string());
}

// ---------------------------------------------------------------------------
// The lock
// ---------------------------------------------------------------------------

/// The options for bubblewrap. This is the list that decides what the lock can see: read it with care
std::vector<std::string> LockOptions(const Spec& s, const std::string& emptyFolder, const std::string& emptyFile)
{
    std::vector<std::string> o{
        FindTool("bwrap"),
        "--unshare-all",     // own users, processes, network, messages, host name
        "--die-with-parent", // no lock without this program
        "--cap-drop",
        "ALL",
        "--hostname",
        "codelite",
    };
    const auto add = [&o](std::initializer_list<std::string> args) { o.insert(o.end(), args); };

    AddSystemFolders(o);
    add({"--tmpfs",
         "/run",
         "--tmpfs",
         "/var",
         "--symlink",
         "../run",
         "/var/run",
         "--symlink",
         "../tmp",
         "/var/tmp",
         "--size",
         "4294967296",
         "--tmpfs",
         "/tmp"});

    // The home folder: never the real one
    const std::string home = s.userHome.string();
    if (s.home.empty()) {
        add({"--size", "1073741824", "--tmpfs", home});
    } else {
        add({"--bind", s.home, home});
    }

    // First the read-only folders, then the permitted ones, so that a project inside a shared folder stays writable
    for (const auto& folder : s.readonly) {
        add({"--ro-bind", folder, folder});
        for (const auto& secret : AgentRules::FindSecretFiles(folder, home)) {
            add({"--ro-bind", emptyFile, secret.string()});
        }
    }
    for (const auto& folder : s.ownFolders) {
        add({"--ro-bind-try", folder, folder});
    }
    if (!s.ownScratch.empty()) {
        // Never the real file: other programs outside of the lock read it. It is empty at each start
        const fs::path scratch = fs::path(s.runtime) / "scratch.txt";
        WriteFile(scratch, "");
        for (const auto& file : s.ownScratch) {
            struct stat st {
            };
            const bool inside = std::ranges::any_of(
                s.ownFolders, [&](const std::string& folder) { return AgentRules::IsInside(file, folder); });
            if (inside && lstat(file.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
                add({"--bind", scratch.string(), file});
            }
        }
    }
    for (const auto& folder : s.ownWritable) {
        add({"--bind-try", folder, folder});
    }
    for (const auto& folder : s.writable) {
        add({"--bind", folder, folder});
    }
    if (s.gitReadOnly) {
        for (const auto& folder : s.writable) {
            bool complete = false;
            for (const auto& git : AgentRules::FindGitFolders(folder, kMaxGitSearch, complete)) {
                std::error_code ec;
                const fs::path real = fs::canonical(git, ec);
                if (!ec) {
                    add({"--ro-bind", real.string(), real.string()});
                }
            }
            // No repository yet: keep the place, or the agent could make one with commands in it that git then runs
            if (const fs::path git = fs::path(folder) / ".git"; access(git.c_str(), F_OK) != 0) {
                add({"--ro-bind", emptyFolder, git.string()});
            }
        }
    }
    for (const auto& [file, place] : s.snapshots) {
        add({"--ro-bind", file, place});
    }

    // The two doors out of the lock (door.sock, gate.sock) and the helper programs
    add({"--ro-bind", (fs::path(s.runtime) / "in").string(), "/run/codelite"});
    if (const fs::path tools = OwnFolder() / "codelite-tools"; access(tools.c_str(), X_OK) == 0) {
        add({"--dir", "/run/codelite-bin", "--ro-bind", tools.string(), "/run/codelite-bin/codelite-tools"});
        if (s.kind == "agent") {
            // There is no browser in the lock. With this name, the helper asks CodeLite to open the page
            add({"--ro-bind", tools.string(), "/run/codelite-bin/xdg-open"});
        }
    }
    add({"--chdir", s.cwd, "--remount-ro", "/run"});
    return o;
}

std::map<std::string, std::string> LockEnvironment(const Spec& s)
{
    // Nothing is copied from the user's environment, except these harmless ones
    std::map<std::string, std::string> env{
        {"HOME", s.userHome.string()},
        {"PATH", "/run/codelite-bin:/usr/local/bin:/usr/bin:/bin:/usr/local/sbin:/usr/sbin:/sbin"},
        {"SHELL", "/bin/bash"},
        {"TMPDIR", "/tmp"},
        {"CODELITE_LOCK", s.kind},
    };
    for (const char* name :
         {"LANG", "LC_ALL", "LC_CTYPE", "LANGUAGE", "TERM", "COLORTERM", "TZ", "USER", "LOGNAME", "COLUMNS", "LINES"}) {
        if (const char* value = getenv(name)) {
            env[name] = value;
        }
    }
    if (s.network != "none") {
        const std::string proxy = "http://127.0.0.1:" + std::to_string(kProxyPort);
        for (const char* name : {"HTTPS_PROXY", "HTTP_PROXY", "https_proxy", "http_proxy", "ALL_PROXY", "all_proxy"}) {
            env[name] = proxy;
        }
        env["NO_PROXY"] = env["no_proxy"] = "localhost,127.0.0.1,::1";
        env["NODE_USE_ENV_PROXY"] = "1";
    }
    for (const auto& [name, value] : s.env) {
        env[name] = value;
    }
    return env;
}

/// Runs inside the lock: connects the private network of the lock with the gate, then starts the real program
std::vector<std::string> InsideCommand(const Spec& s, const std::vector<std::string>& command)
{
    if (s.network == "none") {
        std::vector<std::string> result{"--"};
        result.insert(result.end(), command.begin(), command.end());
        return result;
    }
    const std::string port = std::to_string(kProxyPort);
    std::vector<std::string> result{"--",
                                    "/bin/sh",
                                    "-c",
                                    "socat TCP-LISTEN:" + port +
                                        ",bind=127.0.0.1,fork,reuseaddr UNIX-CONNECT:/run/codelite/gate.sock "
                                        "</dev/null >/dev/null 2>&1 & "
                                        "for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do "
                                        "grep -q ':0" +
                                        [] {
                                            char hex[8];
                                            std::snprintf(hex, sizeof(hex), "%X", kProxyPort);
                                            return std::string(hex);
                                        }() +
                                        " ' /proc/net/tcp && break; sleep 0.05; done; exec \"$@\"",
                                    "sh"};
    result.insert(result.end(), command.begin(), command.end());
    return result;
}

/// Looks at the lock from inside, with the same options that the program gets. Any surprise means: do not start
void CheckFromInside(const Spec& s, const std::vector<std::string>& options, const std::string& canary)
{
    std::string script = "fail() { echo \"$1\"; exit 1; }\n"
                         "[ -e \"$1\" ] && fail 'A file outside the permitted folders is visible.'\n"
                         "[ \"$(ls /sys/class/net 2>/dev/null)\" ] && fail 'The network of the computer is visible.'\n"
                         "[ \"$(tail -n +3 /proc/net/dev | grep -vc ' *lo:')\" = 0 ] || "
                         "fail 'The network of the computer is visible.'\n"
                         "( : > /usr/codelite-test ) 2>/dev/null && fail 'The system can be changed.'\n"
                         "[ \"$(ls -A /run | grep -vxc -e codelite -e codelite-bin)\" = 0 ] || "
                         "fail 'Services of the computer are visible.'\n"
                         "shift\n";
    std::vector<std::string> folders;
    if (s.gitReadOnly) {
        script += "for f in \"$@\"; do ( : > \"$f/.git/codelite-test\" ) 2>/dev/null && "
                  "fail 'The .git folder can be changed.'; done\n";
        folders = s.writable;
    }
    script += "exit 0\n";

    std::vector<std::string> args = options;
    args.insert(args.end(), {"--", "/bin/sh", "-c", script, "sh", canary});
    args.insert(args.end(), folders.begin(), folders.end());

    int out[2];
    if (pipe2(out, O_CLOEXEC) != 0) {
        Refuse("No pipe.");
    }
    const int null = OpenNull();
    const pid_t pid = Start(args, {{"PATH", "/usr/bin:/bin"}}, {{null, 0}, {out[1], 1}, {out[1], 2}});
    close(out[1]);
    close(null);
    std::string text;
    char buffer[1024];
    ssize_t n = 0;
    while ((n = read(out[0], buffer, sizeof(buffer))) > 0) {
        text.append(buffer, n);
    }
    close(out[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        if (text.find("setting up uid map") != std::string::npos || text.find("No permissions") != std::string::npos ||
            text.find("Operation not permitted") != std::string::npos) {
            text += "Your system does not allow bubblewrap yet. Use Tools > Set Up This Computer in CodeLite.";
        }
        Refuse(text.empty() ? "The check of the lock failed." : text);
    }
}

// ---------------------------------------------------------------------------
// Watching and stopping
// ---------------------------------------------------------------------------

int g_signalPipe[2] = {-1, -1};

void OnSignal(int sig)
{
    const int saved = errno;
    const char c = static_cast<char>(sig);
    (void)!write(g_signalPipe[1], &c, 1);
    errno = saved;
}

/// The connection to CodeLite: it sends "h" as a sign of life, and "s" for stop. The end of the connection means that
/// CodeLite is gone
int ConnectControl(const Spec& s)
{
    const std::string& path = s.control;
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path)) {
        Refuse("The path of the private folder is too long.");
    }
    std::strcpy(address.sun_path, path.c_str());
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        Refuse("CodeLite does not answer.");
    }
    return fd;
}

void Tell(int control, json message, const std::string& id)
{
    message["id"] = id;
    const std::string text = message.dump() + "\n";
    (void)!send(control, text.data(), text.size(), MSG_NOSIGNAL | MSG_DONTWAIT);
}

void Kill(pid_t pid)
{
    if (pid > 0) {
        kill(pid, SIGKILL);
    }
}

/// The process 1 of the lock, as the computer sees it. When it is killed, Linux ends every program of the lock
pid_t ReadLockPid(int fd)
{
    std::string text;
    char buffer[512];
    ssize_t n = 0;
    while (text.find('}') == std::string::npos && (n = read(fd, buffer, sizeof(buffer))) > 0) {
        text.append(buffer, n);
    }
    const auto j = json::parse(text, nullptr, false);
    return j.is_object() ? j.value("child-pid", -1) : -1;
}

/// True when the process is gone, or only its entry is left (then all programs of the lock have ended before)
bool HasEnded(pid_t pid)
{
    std::ifstream in("/proc/" + std::to_string(pid) + "/stat");
    std::string text;
    if (!std::getline(in, text)) {
        return true;
    }
    const auto end = text.rfind(')');
    return end == std::string::npos || end + 2 >= text.size() || text[end + 2] == 'Z' || text[end + 2] == 'X';
}

void LimitProcesses()
{
    // At most 4000 more processes than the user has now, so that an endless loop does not stop the whole computer
    size_t count = 0;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/proc", ec)) {
        const std::string name = entry.path().filename();
        struct stat st {
        };
        if (std::isdigit(static_cast<unsigned char>(name[0])) && stat(entry.path().c_str(), &st) == 0 &&
            st.st_uid == getuid()) {
            for (const auto& task : fs::directory_iterator(entry.path() / "task", ec)) {
                (void)task;
                ++count;
            }
        }
    }
    rlimit limit{};
    if (getrlimit(RLIMIT_NPROC, &limit) == 0) {
        const rlim_t wanted = count + 4000;
        if (limit.rlim_max == RLIM_INFINITY || wanted < limit.rlim_max) {
            limit.rlim_cur = limit.rlim_max = wanted;
            setrlimit(RLIMIT_NPROC, &limit);
        }
    }
}

int Check()
{
    json missing = json::array();
    for (const char* name : {"bwrap", "socat", "git"}) {
        if (FindTool(name).empty()) {
            missing.push_back(name);
        }
    }
    if (FindGate().empty()) {
        missing.push_back("codelite-agent-gate");
    }
    bool allowed = false;
    if (!FindTool("bwrap").empty()) {
        const int null = OpenNull();
        int status = 1;
        const pid_t pid =
            Start({FindTool("bwrap"), "--unshare-all", "--ro-bind", "/", "/", "--proc", "/proc", "--", "/bin/true"},
                  {},
                  {{null, 0}, {null, 1}, {null, 2}});
        waitpid(pid, &status, 0);
        allowed = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
    std::cout << json{{"missing", missing}, {"lock_allowed", allowed}}.dump() << std::endl;
    return missing.empty() && allowed ? 0 : 1;
}

int Run(const std::string& specFile)
{
    Spec s = ReadSpec(specFile);
    CheckSpec(s);
    if (FindTool("bwrap").empty()) {
        Refuse("bubblewrap is not installed. Use Tools > Set Up This Computer in CodeLite.");
    }
    prctl(PR_SET_DUMPABLE, 0); // keys are in our memory

    const fs::path runtime(s.runtime);
    fs::create_directories(runtime / "in");
    fs::create_directories(runtime / "empty");
    WriteFile(runtime / "nothing", "");
    if (!s.home.empty()) {
        fs::create_directories(s.home);
        fs::permissions(s.home, fs::perms::owner_all);
    }

    const int control = ConnectControl(s);
    Tell(control, {{"event", "hello"}}, s.id);

    // Several locks can run for one project. The last one removes the empty .git folder that we made as a place holder
    std::vector<std::pair<int, fs::path>> placeHolders;
    if (s.gitReadOnly) {
        for (const auto& folder : s.writable) {
            const fs::path git = fs::path(folder) / ".git";
            std::error_code ec;
            if (!fs::exists(fs::symlink_status(git, ec)) || (fs::is_directory(git, ec) && fs::is_empty(git, ec))) {
                const std::string name = "git-" + std::to_string(std::hash<std::string>{}(folder)) + ".lock";
                const int fd = open((runtime.parent_path() / name).c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
                flock(fd, LOCK_SH);
                fs::create_directory(git, ec);
                placeHolders.emplace_back(fd, git);
            }
        }
    }
    const auto cleanUp = [&placeHolders] {
        for (const auto& [fd, git] : placeHolders) {
            if (flock(fd, LOCK_EX | LOCK_NB) == 0) {
                rmdir(git.c_str()); // only works when it is empty
            }
            close(fd);
        }
    };

    if (pipe2(g_signalPipe, O_CLOEXEC | O_NONBLOCK) != 0) {
        Refuse("No pipe.");
    }
    signal(SIGINT, SIG_IGN); // Ctrl+C is for the program in the lock
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGHUP, OnSignal); // the terminal was closed
    signal(SIGTERM, OnSignal);
    signal(SIGCHLD, OnSignal);

    const auto options = LockOptions(s, (runtime / "empty").string(), (runtime / "nothing").string());

    // A file that must not be visible in the lock
    const fs::path canary = s.userHome / (".codelite-lock-test-" + std::to_string(getpid()));
    WriteFile(canary, "If you read this in an agent, its lock is broken.\n");
    struct Remove {
        fs::path path;
        ~Remove() { unlink(path.c_str()); }
    };
    {
        Remove remove{canary};
        CheckFromInside(s, options, canary.string());
    }

    Gate gate;
    if (s.network != "none") {
        gate = StartGate(s);
    }

    int info[2];
    if (pipe2(info, O_CLOEXEC) != 0) {
        Refuse("No pipe.");
    }
    LimitProcesses();
    std::vector<std::string> args = options;
    args.insert(args.end(), {"--info-fd", "3"});
    const auto inside = InsideCommand(s, s.command);
    args.insert(args.end(), inside.begin(), inside.end());
    const pid_t bwrap = Start(args, LockEnvironment(s), {{info[1], 3}});
    close(info[1]);
    const pid_t lockPid = ReadLockPid(info[0]);
    close(info[0]);
    Tell(control, {{"event", "started"}, {"pid", lockPid}}, s.id);

    std::string why;
    int status = 0;
    auto lastSign = Clock::now();
    while (true) {
        pollfd fds[2] = {{control, POLLIN, 0}, {g_signalPipe[0], POLLIN, 0}};
        poll(fds, 2, 1000);
        char buffer[256];
        if (fds[1].revents & POLLIN) {
            const ssize_t n = read(g_signalPipe[0], buffer, sizeof(buffer));
            for (ssize_t i = 0; i < n; ++i) {
                if (buffer[i] == SIGHUP || buffer[i] == SIGTERM) {
                    why = "stopped";
                }
            }
        }
        // Without the gate the program has no internet, but it can go on
        if (waitpid(bwrap, &status, WNOHANG) == bwrap) {
            const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            Tell(control, {{"event", "ended"}, {"code", code}}, s.id);
            cleanUp();
            return code;
        }
        if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            const ssize_t n = recv(control, buffer, sizeof(buffer), MSG_DONTWAIT);
            if (n <= 0 && !(n < 0 && (errno == EAGAIN || errno == EINTR))) {
                why = "CodeLite ended";
            } else if (n > 0) {
                lastSign = Clock::now();
                if (std::find(buffer, buffer + n, 's') != buffer + n) {
                    why = "stopped";
                }
            }
        }
        if (Clock::now() - lastSign > kHangTimeout) {
            why = "CodeLite did not answer";
        }
        if (!why.empty()) {
            break;
        }
    }

    // Stop. First the way out, then the programs
    const auto begin = Clock::now();
    Kill(gate.bridge);
    Kill(gate.proxy);
    // The bridge has a child for each connection. They end with their own sockets when the gate is gone
    Kill(lockPid);
    Kill(bwrap);
    bool ended = false;
    while (!(ended = lockPid <= 0 || HasEnded(lockPid)) && Clock::now() - begin < std::chrono::seconds(10)) {
        usleep(2000);
    }
    waitpid(bwrap, &status, 0);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begin).count();
    Tell(control, {{"event", "stopped"}, {"why", why}, {"ms", ms}, {"complete", ended}}, s.id);
    cleanUp();
    if (!s.quiet) {
        std::cerr << "\r\nCodeLite ended this program and everything it started (" << why << ")." << std::endl;
    }
    return kExitStopped;
}
} // namespace

int main(int argc, char** argv)
{
    g_userUmask = umask(077);
    try {
        if (argc == 2 && std::string(argv[1]) == "check") {
            return Check();
        }
        if (argc > 2 && std::string(argv[1]) == "safepoint") {
            return SafePointCommand({argv + 2, argv + argc});
        }
        if (argc == 3 && std::string(argv[1]) == "run") {
            return Run(argv[2]);
        }
    } catch (const std::exception& e) {
        Refuse(e.what());
    }
    std::cerr << "Usage: codelite-agent-guard check | run <file> | safepoint ...\n";
    return 2;
}
