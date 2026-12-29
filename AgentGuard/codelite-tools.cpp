// codelite-tools: the helper that an AI agent runs inside its lock. It sends its arguments to CodeLite and prints the
// answer. It decides nothing: CodeLite checks every request.
//
// It is also there with the name xdg-open: agents start this program to open a web page, for example for the login.

#include "json.hpp"

#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>
#ifdef _WIN32
#include "windows/WinUtil.hpp"

#include <shellapi.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

using json = nlohmann::json;

namespace
{
#ifdef _WIN32
/// A lock of Windows has no private connection to CodeLite, but it has a folder: the request goes into a file, and
/// CodeLite puts the answer beside it. Returns false when CodeLite does not answer
bool Ask(const std::string& text, std::string& answer)
{
    const wchar_t* door = _wgetenv(L"CODELITE_DOOR");
    if (door == nullptr) {
        return false;
    }
    const std::filesystem::path base = std::filesystem::path(door) / WinUtil::RandomName();
    const auto part = std::filesystem::path(base).concat(".part");
    const auto request = std::filesystem::path(base).concat(".request");
    const auto reply = std::filesystem::path(base).concat(".answer");
    {
        const WinUtil::Handle file = WinUtil::OpenNoLink(part, GENERIC_WRITE, 0, CREATE_NEW);
        DWORD n = 0;
        if (!file || !WriteFile(file.Get(), text.data(), static_cast<DWORD>(text.size()), &n, nullptr)) {
            return false;
        }
    }
    if (!MoveFileW(part.c_str(), request.c_str())) {
        return false;
    }
    // The answer can wait for the user. Stop AI ends this program too
    while (true) {
        const WinUtil::Handle file = WinUtil::OpenNoLink(reply, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE);
        if (file) {
            char buffer[8192];
            DWORD n = 0;
            while (ReadFile(file.Get(), buffer, sizeof(buffer), &n, nullptr) && n > 0) {
                answer.append(buffer, n);
            }
            break;
        }
        if (!std::filesystem::exists(door)) {
            return false;
        }
        Sleep(50);
    }
    DeleteFileW(reply.c_str());
    return true;
}
#else
bool Ask(const std::string& text, std::string& answer)
{
    const char* path = "/run/codelite/door.sock";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path);
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        return false;
    }
    for (size_t sent = 0; sent < text.size();) {
        const ssize_t n = send(fd, text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            close(fd);
            return false;
        }
        sent += n;
    }
    char buffer[8192];
    ssize_t n = 0;
    while (answer.find('\n') == std::string::npos && (n = read(fd, buffer, sizeof(buffer))) > 0) {
        answer.append(buffer, n);
    }
    close(fd);
    return true;
}
#endif

int Send(const std::vector<std::string>& args, const std::string& name)
{
    json request{{"args", json::array()}};
    const std::string file = name.substr(name.find_last_of("/\\") + 1);
    if (file == "xdg-open" || file == "xdg-open.exe") {
        request["args"].push_back("open-link");
    }
    for (const auto& arg : args) {
        request["args"].push_back(arg);
    }
    if (request["args"].empty()) {
        request["args"].push_back("help");
    }
    std::error_code ec;
    const auto cwd = std::filesystem::current_path(ec).u8string();
    if (!ec) {
        request["cwd"] = std::string(cwd.begin(), cwd.end());
    }

    const std::string text = request.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
    std::string answer;
    if (!Ask(text, answer)) {
        std::cerr << "CodeLite does not answer. This program works only for an agent that CodeLite started.\n";
        return 2;
    }
    const auto j = json::parse(answer, nullptr, false);
    if (!j.is_object()) {
        std::cerr << "CodeLite closed the connection.\n";
        return 2;
    }
    std::cout << j.value("text", "") << std::endl;
    return j.value("ok", false) ? 0 : 1;
}
} // namespace

int main(int argc, char** argv)
{
    const std::string name = argc > 0 ? argv[0] : "";
#ifdef _WIN32
    // The arguments as Unicode: the normal ones lose letters
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> args;
    for (int i = 1; wide != nullptr && i < count; ++i) {
        args.push_back(WinUtil::Utf8(wide[i]));
    }
#else
    const std::vector<std::string> args(argv + (argc > 0 ? 1 : 0), argv + argc);
#endif
    return Send(args, name);
}
