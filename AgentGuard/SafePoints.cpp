#include "SafePoints.hpp"

#include "Process.hpp"
#include "Rules.hpp"
#include "json.hpp"

#include <algorithm>
#include <chrono>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#include "windows/Lock.hpp"
#include "windows/WinUtil.hpp"
#else
#include <sys/file.h>
#include <unistd.h>
#endif

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace
{
constexpr uintmax_t kMaxFileSize = 50 * 1024 * 1024;
constexpr size_t kMaxPoints = 60;
constexpr size_t kMaxEntries = 1000000;

std::string Utf8(const fs::path& path)
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

struct Store {
    fs::path store;
    fs::path folder;
    std::vector<std::string> gitPlaces; // all .git entries of the project
    std::string excluded;               // for git: what is not saved
};

/// Folders that a tool can make again: they are large, and saving them would make every task slow
bool CanBeMadeAgain(const fs::path& folder)
{
    std::error_code ec;
    const std::string name = Utf8(folder.filename());
    return name == "node_modules" || name == "__pycache__" || fs::exists(folder / "CMakeCache.txt", ec) ||
           fs::exists(folder / "CACHEDIR.TAG", ec) || fs::exists(folder / "pyvenv.cfg", ec);
}

bool CanRead(const fs::path& file)
{
#ifdef _WIN32
    return std::ifstream(file, std::ios::binary).good();
#else
    return access(file.c_str(), R_OK) == 0;
#endif
}

void Scan(Store& s)
{
    std::error_code ec;
    size_t count = 0;
    const auto exclude = [&s](const fs::path& path) {
        const auto name = path.lexically_relative(s.folder).generic_u8string(); // git wants "/"
        s.excluded += ":(exclude,top,literal)" + std::string(name.begin(), name.end());
        s.excluded.push_back('\0');
    };
    fs::recursive_directory_iterator it(s.folder, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (++count > kMaxEntries) {
            Refuse("The folder has too many files for a safe point.");
        }
        std::error_code entry;
        if (it->path().filename() == ".git") {
            s.gitPlaces.push_back(Utf8(it->path().lexically_relative(s.folder)));
            it.disable_recursion_pending();
        } else if (it->is_symlink(entry)) {
            continue;
        } else if (it->is_directory(entry)) {
            if (CanBeMadeAgain(it->path())) {
                exclude(it->path());
                it.disable_recursion_pending();
            }
        } else if (!it->is_regular_file(entry) || it->file_size(entry) > kMaxFileSize || !CanRead(it->path())) {
            exclude(it->path());
        }
    }
}

#ifdef _WIN32
/// The same as below, in a lock of Windows. git runs commands that a repository can name, so it is never free
int Git(const Store& s,
        std::vector<std::string> command,
        const std::string& input,
        std::string& output,
        bool writeProject = false)
{
    const std::string git = FindTool("git");
    if (git.empty()) {
        Refuse("Git for Windows is not installed.");
    }
    const fs::path temp = s.store / "tmp";
    std::error_code ec;
    fs::create_directories(temp, ec);
    MxcPolicy::Request request;
    request.id = "codelite-git-" + WinUtil::RandomName();
    request.cwd = Utf8(s.folder);
    request.command = {git,
                       "--git-dir=" + Utf8(s.store / "git"),
                       "--work-tree=" + Utf8(s.folder),
                       "-c",
                       "core.fsmonitor=false",
                       "-c",
                       "core.hooksPath=NUL",
                       "-c",
                       "core.quotePath=false",
                       "-c",
                       "core.safecrlf=false",
                       "-c",
                       "core.autocrlf=false",
                       "-c",
                       "core.longpaths=true",
                       "-c",
                       "core.symlinks=false",
                       "-c",
                       "gc.auto=2000",
                       "-c",
                       "gc.autoDetach=false",
                       "-c",
                       "safe.directory=*"};
    request.command.insert(request.command.end(), command.begin(), command.end());
    request.writable = {Utf8(s.store / "git"), Utf8(temp)};
    (writeProject ? request.writable : request.readonly).push_back(Utf8(s.folder));
    for (const auto& place : s.gitPlaces) {
        // git must neither read nor change the repositories of the project
        request.hidden.push_back(Utf8(s.folder / WinUtil::Wide(place)));
    }
    request.env = Lock::BaseEnvironment(temp, temp);
    request.env["GIT_CONFIG_GLOBAL"] = "NUL";
    request.env["GIT_CONFIG_NOSYSTEM"] = "1";
    for (const char* name : {"GIT_AUTHOR_NAME", "GIT_COMMITTER_NAME"}) {
        request.env[name] = "CodeLite";
    }
    for (const char* name : {"GIT_AUTHOR_EMAIL", "GIT_COMMITTER_EMAIL"}) {
        request.env[name] = "codelite";
    }
    request.env["GIT_TERMINAL_PROMPT"] = "0";
    return Lock::RunAndWait(request, s.store / "git-lock.json", input, output);
}
#else
int Git(const Store& s,
        std::vector<std::string> command,
        const std::string& input,
        std::string& output,
        bool writeProject = false)
{
    std::vector<std::string> args{
        FindTool("bwrap"), "--unshare-all", "--die-with-parent", "--new-session", "--cap-drop", "ALL"};
    AddSystemFolders(args);
    const auto add = [&args](std::initializer_list<std::string> more) { args.insert(args.end(), more); };
    add({"--tmpfs",
         "/tmp",
         "--dir",
         "/safe",
         "--bind",
         s.store.string(),
         "/safe/store",
         writeProject ? "--bind" : "--ro-bind",
         s.folder.string(),
         "/safe/project"});
    for (const auto& place : s.gitPlaces) {
        // git must neither read nor change the repositories of the project
        std::error_code ec;
        const fs::path real = s.folder / place;
        if (fs::is_directory(real, ec) && !fs::is_symlink(real, ec)) {
            add({"--tmpfs", "/safe/project/" + place});
        } else if (fs::is_regular_file(real, ec) && !fs::is_symlink(real, ec)) {
            add({"--ro-bind", (s.store / "empty").string(), "/safe/project/" + place});
        }
    }
    add({"--chdir",
         "/safe/project",
         "--",
         "/usr/bin/git",
         "--git-dir=/safe/store/git",
         "--work-tree=/safe/project",
         "-c",
         "core.fsmonitor=false",
         "-c",
         "core.hooksPath=/dev/null",
         "-c",
         "core.quotePath=false",
         "-c",
         "core.safecrlf=false",
         "-c",
         "gc.auto=2000",
         "-c",
         "gc.autoDetach=false"});
    args.insert(args.end(), command.begin(), command.end());
    const std::map<std::string, std::string> env{
        {"PATH", "/usr/bin:/bin"},
        {"HOME", "/tmp"},
        {"LC_ALL", "C.UTF-8"},
        {"GIT_CONFIG_GLOBAL", "/dev/null"},
        {"GIT_CONFIG_NOSYSTEM", "1"},
        {"GIT_AUTHOR_NAME", "CodeLite"},
        {"GIT_AUTHOR_EMAIL", "codelite"},
        {"GIT_COMMITTER_NAME", "CodeLite"},
        {"GIT_COMMITTER_EMAIL", "codelite"},
        {"GIT_TERMINAL_PROMPT", "0"},
    };
    return RunTool(args, env, input, output);
}
#endif

std::string GitOrRefuse(const Store& s,
                        const std::vector<std::string>& command,
                        const std::string& input = {},
                        bool writeProject = false)
{
    std::string output;
    if (Git(s, command, input, output, writeProject) != 0) {
        std::cerr << "CodeLite: the safe point failed. " << output << std::endl;
        std::exit(1);
    }
    return output;
}

std::string Trim(std::string text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.pop_back();
    }
    return text;
}

bool IsId(const std::string& id)
{
    return id.size() == 40 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}

std::vector<json> List(const Store& s)
{
    std::vector<json> result;
    std::istringstream lines(GitOrRefuse(
        s,
        {"for-each-ref", "--sort=-refname", "--format=%(objectname) %(refname:lstrip=2) %(subject)", "refs/points"}));
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string id;
        std::string time;
        std::string label;
        words >> id >> time;
        std::getline(words, label);
        result.push_back(
            {{"id", id}, {"time", std::atoll(time.c_str())}, {"label", label.empty() ? "" : label.substr(1)}});
    }
    return result;
}

/// Tell git about all files of the project
void AddAll(const Store& s)
{
    std::string files = ".";
    files.push_back('\0');
    GitOrRefuse(s, {"add", "-A", "-f", "--pathspec-from-file=-", "--pathspec-file-nul"}, files + s.excluded);
}

json Save(const Store& s, const std::string& label)
{
    AddAll(s);
    const std::string tree = Trim(GitOrRefuse(s, {"write-tree"}));
    const auto points = List(s);
    if (!points.empty()) {
        const std::string newest = points.front()["id"];
        if (Trim(GitOrRefuse(s, {"rev-parse", newest + "^{tree}"})) == tree) {
            return {{"id", newest}, {"new", false}};
        }
    }
    const auto now =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    const std::string id =
        Trim(GitOrRefuse(s, {"commit-tree", tree, "-m", AgentRules::MakeVisible(label.substr(0, 200), false)}));
    GitOrRefuse(s, {"update-ref", "refs/points/" + std::to_string(now), id});
    for (size_t i = kMaxPoints; i < points.size(); ++i) {
        GitOrRefuse(s, {"update-ref", "-d", "refs/points/" + std::to_string(points[i]["time"].get<long long>())});
    }
    std::string ignored;
    Git(s, {"gc", "--auto", "--quiet"}, {}, ignored);
    return {{"id", id}, {"new", true}};
}
} // namespace

int SafePointCommand(const std::vector<std::string>& args)
{
    if (args.size() < 3) {
        return 2;
    }
    const std::string& command = args[0];
    std::error_code ec;
    Store s;
#ifdef _WIN32
    const auto real = WinUtil::RealPath(fs::path(WinUtil::Wide(args[2])));
    s.folder = real.value_or(fs::path());
    ec = real ? std::error_code() : std::make_error_code(std::errc::no_such_file_or_directory);
#else
    s.folder = fs::canonical(args[2], ec);
#endif
    if (ec || !fs::is_directory(s.folder, ec)) {
        Refuse("The folder does not exist.");
    }
#ifdef _WIN32
    fs::create_directories(fs::path(WinUtil::Wide(args[1])));
    s.store = WinUtil::RealPath(fs::path(WinUtil::Wide(args[1]))).value_or(fs::path());
    if (s.store.empty()) {
        Refuse("The safe points can not be opened.");
    }
#else
    fs::create_directories(args[1]);
    s.store = fs::canonical(args[1]);
#endif
    if (AgentRules::IsInside(s.store, s.folder)) {
        Refuse("The safe points would be inside the project.");
    }

#ifdef _WIN32
    // One at a time: a file that only one program can have open. It is closed when this program ends
    HANDLE lock = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 6000 && lock == INVALID_HANDLE_VALUE; ++i) {
        lock = CreateFileW((s.store / "lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (lock == INVALID_HANDLE_VALUE) {
            Sleep(100);
        }
    }
    if (lock == INVALID_HANDLE_VALUE) {
        Refuse("The safe points can not be opened.");
    }
#else
    const int lock = open((s.store / "lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX) != 0) {
        Refuse("The safe points can not be opened.");
    }
#endif
    WriteFile(Utf8(s.store / "empty"), "");
    if (!fs::exists(s.store / "git" / "HEAD", ec)) {
        std::string output;
        if (Git(s, {"init", "-q"}, {}, output) != 0) {
            Refuse("The safe points can not be made: " + output);
        }
        fs::create_directories(s.store / "git" / "info");
        // The files must come back exactly as they were, whatever the .gitattributes of the project say
        WriteFile(
            Utf8(s.store / "git" / "info" / "attributes"), "* -text -filter -ident -eol -working-tree-encoding\n");
    }
    std::error_code removed;
    fs::remove(s.store / "git" / "index.lock", removed); // left over when CodeLite was killed. We hold the lock

    if (command == "list") {
        std::cout << json(List(s)).dump() << std::endl;
        return 0;
    }
    Scan(s);
    if (command == "save" && args.size() == 4) {
        std::cout << Save(s, args[3]).dump() << std::endl;
        return 0;
    }
    if (args.size() < 4 || !IsId(args[3])) {
        Refuse("Unknown safe point.");
    }
    const std::string& id = args[3];
    if (command == "changes") {
        AddAll(s);
        const std::string text = GitOrRefuse(s, {"diff-index", "--cached", "--name-status", "--no-renames", "-z", id});
        json result = json::array();
        std::istringstream parts(text);
        std::string state;
        std::string file;
        while (std::getline(parts, state, '\0') && std::getline(parts, file, '\0')) {
            result.push_back({{"state", state.substr(0, 1)}, {"file", file}});
        }
        std::cout << result.dump(-1, ' ', false, json::error_handler_t::replace) << std::endl;
        return 0;
    }
    if (command == "diff" && args.size() == 5) {
        AddAll(s);
        std::cout << GitOrRefuse(s,
                                 {"diff-index",
                                  "--cached",
                                  "-p",
                                  "--no-ext-diff",
                                  "--no-textconv",
                                  "--no-color",
                                  id,
                                  "--",
                                  ":(top,literal)" + args[4]});
        return 0;
    }
    if (command == "restore") {
        const auto points = List(s);
        if (std::none_of(points.begin(), points.end(), [&id](const json& p) { return p["id"] == id; })) {
            Refuse("Unknown safe point.");
        }
        const auto before = Save(s, "Before going back");
        GitOrRefuse(s, {"read-tree", "-u", "--reset", id}, {}, true);
        std::cout << json{{"id", id}, {"before", before["id"]}}.dump() << std::endl;
        return 0;
    }
    return 2;
}
