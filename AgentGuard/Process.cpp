#include "Process.hpp"

#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <iostream>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

mode_t g_userUmask = 022;

void Refuse(const std::string& why)
{
    std::cerr << "CodeLite: the lock was not started. " << why << std::endl;
    std::exit(kExitRefused);
}

std::string FindTool(const std::string& name)
{
    for (const char* folder : {"/usr/bin/", "/usr/local/bin/", "/bin/"}) {
        if (access((folder + name).c_str(), X_OK) == 0) {
            return folder + name;
        }
    }
    return {};
}

pid_t Start(const std::vector<std::string>& args,
            const std::map<std::string, std::string>& env,
            const std::vector<std::pair<int, int>>& fds)
{
    std::vector<char*> argv;
    for (const auto& arg : args) {
        argv.push_back(const_cast<char*>(arg.c_str()));
    }
    argv.push_back(nullptr);
    std::vector<std::string> envText;
    for (const auto& [name, value] : env) {
        envText.push_back(name + "=" + value);
    }
    std::vector<char*> envp;
    for (const auto& text : envText) {
        envp.push_back(const_cast<char*>(text.c_str()));
    }
    envp.push_back(nullptr);

    const pid_t parent = getpid();
    const pid_t pid = fork();
    if (pid != 0) {
        if (pid < 0) {
            Refuse("Too many programs are running.");
        }
        return pid;
    }
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (getppid() != parent) {
        _exit(kExitRefused);
    }
    umask(g_userUmask);
    // Move out of the way first, then to the wanted numbers
    std::vector<std::pair<int, int>> moved;
    int last = 2;
    for (const auto& [from, to] : fds) {
        moved.emplace_back(fcntl(from, F_DUPFD, 100), to);
        last = std::max(last, to);
    }
    for (const auto& [from, to] : moved) {
        dup2(from, to);
    }
    if (close_range(last + 1, ~0U, 0) != 0) {
        for (int fd = last + 1; fd < 4096; ++fd) {
            close(fd);
        }
    }
    for (int sig : {SIGINT, SIGQUIT, SIGTSTP, SIGPIPE, SIGHUP, SIGTERM, SIGTTOU, SIGTTIN, SIGCHLD}) {
        signal(sig, SIG_DFL);
    }
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    execve(argv[0], argv.data(), envp.data());
    _exit(127);
}

int OpenNull() { return open("/dev/null", O_RDWR | O_CLOEXEC); }

void WriteFile(const std::string& path, const std::string& text)
{
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0 || write(fd, text.data(), text.size()) != static_cast<ssize_t>(text.size())) {
        Refuse("Could not write " + path);
    }
    close(fd);
}

void AddSystemFolders(std::vector<std::string>& options)
{
    const auto add = [&options](std::initializer_list<std::string> args) { options.insert(options.end(), args); };
    add({"--ro-bind", "/usr", "/usr", "--ro-bind", "/etc", "/etc", "--ro-bind-try", "/opt", "/opt"});
    for (const char* name : {"/bin", "/sbin", "/lib", "/lib32", "/lib64", "/libx32"}) {
        std::error_code ec;
        if (fs::is_symlink(name, ec)) {
            add({"--symlink", fs::read_symlink(name).string(), name});
        } else if (fs::exists(name, ec)) {
            add({"--ro-bind", name, name});
        }
    }
    add({"--proc", "/proc", "--dev", "/dev"});
}

int RunTool(const std::vector<std::string>& args,
            const std::map<std::string, std::string>& env,
            const std::string& input,
            std::string& output)
{
    int in[2];
    int out[2];
    if (pipe2(in, O_CLOEXEC) != 0 || pipe2(out, O_CLOEXEC) != 0) {
        Refuse("No pipe.");
    }
    signal(SIGPIPE, SIG_IGN);
    const pid_t pid = Start(args, env, {{in[0], 0}, {out[1], 1}, {out[1], 2}});
    close(in[0]);
    close(out[1]);
    fcntl(in[1], F_SETFL, O_NONBLOCK);
    size_t sent = 0;
    if (input.empty()) {
        close(in[1]);
        in[1] = -1;
    }
    char buffer[65536];
    while (true) {
        pollfd fds[2] = {{out[0], POLLIN, 0}, {in[1], POLLOUT, 0}};
        if (poll(fds, in[1] >= 0 ? 2 : 1, -1) < 0 && errno != EINTR) {
            break;
        }
        if (in[1] >= 0 && fds[1].revents != 0) {
            const ssize_t n = write(in[1], input.data() + sent, input.size() - sent);
            if (n > 0) {
                sent += n;
            }
            if ((n < 0 && errno != EAGAIN) || sent == input.size()) {
                close(in[1]);
                in[1] = -1;
            }
        }
        if (fds[0].revents != 0) {
            const ssize_t n = read(out[0], buffer, sizeof(buffer));
            if (n <= 0) {
                break;
            }
            output.append(buffer, n);
        }
    }
    if (in[1] >= 0) {
        close(in[1]);
    }
    close(out[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
