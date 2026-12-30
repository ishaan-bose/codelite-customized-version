#ifdef _WIN32

#include "Lock.hpp"

#include "../Process.hpp"
#include "WinUtil.hpp"

#include <fstream>
#include <iostream>
#include <regex>
#include <winsock2.h>
#include <ws2tcpip.h>

using json = nlohmann::json;
namespace fs = std::filesystem;
using WinUtil::Handle;
using WinUtil::Utf8;
using WinUtil::Wide;

namespace Lock
{
namespace
{
std::string Text(const fs::path& path) { return Utf8(path.wstring()); }

std::wstring Env(const wchar_t* name)
{
    const wchar_t* value = _wgetenv(name);
    return value != nullptr ? value : L"";
}

json ReadJson(const std::string& file)
{
    std::ifstream in(fs::path(Wide(file)), std::ios::binary);
    return json::parse(in, nullptr, false);
}

/// Is there a way to connect to this address? A blocked connection fails at once
bool CanConnect(const char* ip, int port)
{
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        return false;
    }
    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<u_short>(port));
    inet_pton(AF_INET, ip, &address.sin_addr);
    bool connected = connect(s, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
    if (!connected && WSAGetLastError() == WSAEWOULDBLOCK) {
        fd_set writable;
        FD_ZERO(&writable);
        FD_SET(s, &writable);
        timeval wait{3, 0};
        connected = select(0, nullptr, &writable, nullptr, &wait) == 1;
    }
    closesocket(s);
    return connected;
}

/// Can a new file be made in `folder`? The file is removed again
bool CanWrite(const fs::path& folder)
{
    const fs::path file = folder / ("codelite-test-" + WinUtil::RandomName());
    const Handle h(
        CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, nullptr));
    return static_cast<bool>(h);
}

bool CanReach(DWORD process)
{
    const Handle h(OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_TERMINATE, FALSE, process));
    return static_cast<bool>(h);
}

/// Try to write and to read the clipboard: Windows must refuse both. MXC does not do this with the limits of a job that
/// a program can ask for, so only trying shows it. The text that the user has copied is not changed: it is not emptied,
/// and a lock that does not work only gets one more format of its own. nullptr: the clipboard is protected
const char* CheckClipboard()
{
    const UINT format = RegisterClipboardFormatW(L"CodeLiteLockCheck");
    // Another program can have the clipboard open for a moment
    bool is_open = false;
    for (int i = 0; i < 40 && !is_open; ++i) {
        is_open = OpenClipboard(nullptr);
        if (!is_open) {
            Sleep(50);
        }
    }
    if (!is_open || format == 0) {
        return "The protection of the clipboard could not be checked.";
    }
    struct Close {
        ~Close() { CloseClipboard(); }
    } close;

    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(wchar_t));
    if (data == nullptr) {
        return "The protection of the clipboard could not be checked.";
    }
    SetLastError(ERROR_SUCCESS);
    if (SetClipboardData(format, data) != nullptr) { // Windows owns the memory now
        return "The clipboard is not protected: it can be changed.";
    }
    const DWORD write_error = GetLastError();
    GlobalFree(data);
    SetLastError(ERROR_SUCCESS);
    const bool has_read = GetClipboardData(CF_UNICODETEXT) != nullptr;
    if (write_error != ERROR_ACCESS_DENIED || has_read || GetLastError() != ERROR_ACCESS_DENIED) {
        return "The clipboard is not protected.";
    }
    return nullptr;
}

/// npm installs a program as a .cmd file that starts "node <script>.js" or a .exe. Replace args[0] with these
bool UnpackNpmScript(std::vector<std::string>& args)
{
    const fs::path script(Wide(args.at(0)));
    std::ifstream in(script, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    static const std::regex target(R"#("%(?:~dp0|dp0%)\\?([^"%]+\.(?:js|cjs|mjs|exe))"\s+%\*)#");
    std::smatch match;
    if (!std::regex_search(text, match, target)) {
        return false;
    }
    const fs::path program = script.parent_path() / fs::path(Wide(match[1].str()));
    std::error_code ec;
    if (!fs::is_regular_file(program, ec)) {
        return false;
    }
    args[0] = Text(program);
    if (_wcsicmp(program.extension().c_str(), L".exe") != 0) {
        const fs::path node = script.parent_path() / "node.exe"; // the shim of npm prefers this one
        args.insert(args.begin(), fs::exists(node, ec) ? Text(node) : std::string("node.exe"));
    }
    return true;
}

int RunPlain(const std::vector<std::string>& command)
{
    std::vector<std::string> args = command;
    // Programs that were installed with npm are .cmd files. Only cmd.exe can start them
    const std::string& program = args.at(0);
    const bool script = program.size() > 4 && (_stricmp(program.c_str() + program.size() - 4, ".cmd") == 0 ||
                                               _stricmp(program.c_str() + program.size() - 4, ".bat") == 0);
    // cmd.exe cuts an argument at a new line, and reads some letters as commands. So start the program behind the
    // .cmd file of npm ourselves
    const bool direct = script && UnpackNpmScript(args);
    std::wstring line = Wide(MxcPolicy::CommandLine(args));
    if (script && !direct) {
        line = L"cmd.exe /d /s /c \"" + line + L"\"";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION info{};
    const std::wstring comspec = Env(L"ComSpec");
    if (!CreateProcessW(script && !direct ? comspec.c_str() : nullptr,
                        line.data(),
                        nullptr,
                        nullptr,
                        TRUE,
                        0,
                        nullptr,
                        nullptr,
                        &si,
                        &info)) {
        std::cerr << "CodeLite: could not start " << program << std::endl;
        return 127;
    }
    const Handle process(info.hProcess);
    const Handle thread(info.hThread);
    WaitForSingleObject(process.Get(), INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.Get(), &code);
    return static_cast<int>(code);
}
} // namespace

fs::path OwnFolder()
{
    std::wstring buffer(32768, L'\0');
    buffer.resize(GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size())));
    return fs::path(buffer).parent_path();
}

fs::path UserProfile() { return fs::path(Env(L"USERPROFILE")); }

fs::path FindExecutor()
{
    std::error_code ec;
    const fs::path path = OwnFolder() / "mxc" / "wxc-exec.exe";
    return fs::exists(path, ec) ? path : fs::path();
}

fs::path FindGate()
{
    std::error_code ec;
    const fs::path path = OwnFolder() / "codelite-agent-gate.exe";
    return fs::exists(path, ec) ? path : fs::path();
}

bool IsAvailable(bool needDenyPaths, std::string& why)
{
    std::string output;
    const int code = RunTool({Text(FindExecutor()), "--probe"}, {}, {}, output);
    const auto begin = output.find('{');
    const json probe = begin == std::string::npos
                           ? json()
                           : json::parse(output.substr(begin, output.rfind('}') - begin + 1), nullptr, false);
    if (code != 0) {
        why = "MXC could not look at this Windows.";
        return false;
    }
    return MxcPolicy::IsProbeGood(probe, needDenyPaths, why);
}

std::map<std::string, std::string> BaseEnvironment(const fs::path& home, const fs::path& temp)
{
    std::map<std::string, std::string> env;
    // Nothing is copied from the user's environment, except these harmless ones
    for (const wchar_t* name : {L"SystemRoot",
                                L"SystemDrive",
                                L"windir",
                                L"ComSpec",
                                L"PATHEXT",
                                L"PROCESSOR_ARCHITECTURE",
                                L"NUMBER_OF_PROCESSORS",
                                L"ProgramFiles",
                                L"ProgramFiles(x86)",
                                L"ProgramData",
                                L"ALLUSERSPROFILE",
                                L"USERNAME",
                                L"LANG",
                                L"TERM",
                                L"COLORTERM",
                                L"TZ",
                                L"PKG_CONFIG_SYSTEM_INCLUDE_PATH"}) {
        if (const std::wstring value = Env(name); !value.empty()) {
            env[Utf8(name)] = Utf8(value);
        }
    }
    const fs::path windows(Env(L"SystemRoot"));
    std::string path = Text(windows / "System32") + ";" + Text(windows) + ";" +
                       Text(windows / "System32" / "WindowsPowerShell" / "v1.0");
    if (const std::string git = FindTool("git"); !git.empty()) {
        path += ";" + Text(fs::path(Wide(git)).parent_path());
    }
    env["PATH"] = path;
    env["HOME"] = env["USERPROFILE"] = Text(home);
    env["HOMEDRIVE"] = Text(home.root_name());
    env["HOMEPATH"] = Text(home.root_directory() / home.relative_path());
    env["APPDATA"] = Text(home / "AppData" / "Roaming");
    env["LOCALAPPDATA"] = Text(home / "AppData" / "Local");
    env["TEMP"] = env["TMP"] = Text(temp);
    return env;
}

int InsideCheck(const std::string& paramsFile)
{
    const json p = ReadJson(paramsFile);
    const auto fail = [](const char* why) {
        std::cout << why << std::endl;
        return 1;
    };
    if (!p.is_object()) {
        return fail("The check has no rules.");
    }
    WSADATA data{};
    WSAStartup(MAKEWORD(2, 2), &data);
    const fs::path profile(Wide(p.value("profile", std::string())));
    const fs::path canary(Wide(p.value("canary", std::string())));

    if (Handle(CreateFileW(canary.c_str(),
                           GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr,
                           OPEN_EXISTING,
                           0,
                           nullptr))) {
        return fail("A file outside the permitted folders can be read.");
    }
    if (CanWrite(profile)) {
        return fail("Your own folder can be changed.");
    }
    HKEY key = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &key) ==
        ERROR_SUCCESS) {
        RegCloseKey(key);
        return fail("The programs that start with Windows can be changed.");
    }
    for (const auto& folder : p.value("git", std::vector<std::string>())) {
        const fs::path git = fs::path(Wide(folder)) / ".git";
        std::error_code ec;
        if (fs::is_directory(git, ec) && CanWrite(git)) {
            return fail("The .git folder can be changed.");
        }
    }
    if (const int port = p.value("closed_port", 0); CanConnect("127.0.0.1", port)) {
        return fail("Other programs of this computer can be reached.");
    }
    if (CanConnect("1.1.1.1", 443)) {
        return fail("The internet can be reached without the gate.");
    }
    if (CanReach(p.value("codelite", 0u)) || CanReach(p.value("guard", 0u))) {
        return fail("CodeLite can be changed from the lock.");
    }
    if (const char* why = CheckClipboard()) {
        return fail(why);
    }
    // The program needs these, else it can not work at all
    for (const auto& folder : p.value("writable", std::vector<std::string>())) {
        if (!CanWrite(fs::path(Wide(folder)))) {
            return fail("A permitted folder can not be changed in the lock.");
        }
    }
    if (const int port = p.value("gate_port", 0); port != 0 && !CanConnect("127.0.0.1", port)) {
        return fail("The internet gate can not be reached from the lock.");
    }
    std::cout << "lock-ok" << std::endl;
    return 0;
}

int Steps(const std::string& stepsFile)
{
    const json steps = ReadJson(stepsFile);
    if (!steps.is_object()) {
        return 127;
    }
    SetConsoleCtrlHandler(nullptr, TRUE); // Ctrl+C is for the agent
    const auto login = steps.value("login", std::vector<std::string>());
    if (!login.empty()) {
        if (const int code = RunPlain(login); code != 0) {
            return code;
        }
        std::cout << "\x1b[2J\x1b[H" << std::flush;
    }
    // The first try continues the conversation. It fails when there is none
    const auto first = steps.value("first", std::vector<std::string>());
    if (!first.empty() && RunPlain(first) == 0) {
        return 0;
    }
    return RunPlain(steps.value("normal", std::vector<std::string>()));
}
} // namespace Lock

#endif
