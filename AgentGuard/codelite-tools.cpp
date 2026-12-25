// codelite-tools: the helper that an AI agent runs inside its lock. It sends its arguments to CodeLite and prints the
// answer. It decides nothing: CodeLite checks every request.
//
// It is also there with the name xdg-open: agents start this program to open a web page, for example for the login.

#include "json.hpp"

#include <cstring>
#include <iostream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using json = nlohmann::json;

int main(int argc, char** argv)
{
    json request{{"args", json::array()}};
    const std::string name = argc > 0 ? argv[0] : "";
    if (name.substr(name.rfind('/') + 1) == "xdg-open") {
        request["args"].push_back("open-link");
    }
    for (int i = 1; i < argc; ++i) {
        request["args"].push_back(argv[i]);
    }
    if (request["args"].empty()) {
        request["args"].push_back("help");
    }
    char cwd[4096];
    if (getcwd(cwd, sizeof(cwd)) != nullptr) {
        request["cwd"] = cwd;
    }

    const char* path = "/run/codelite/door.sock";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path);
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        std::cerr << "CodeLite does not answer. This program works only for an agent that CodeLite started.\n";
        return 2;
    }
    const std::string text = request.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
    for (size_t sent = 0; sent < text.size();) {
        const ssize_t n = send(fd, text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            std::cerr << "CodeLite closed the connection.\n";
            return 2;
        }
        sent += n;
    }

    std::string answer;
    char buffer[8192];
    ssize_t n = 0;
    while (answer.find('\n') == std::string::npos && (n = read(fd, buffer, sizeof(buffer))) > 0) {
        answer.append(buffer, n);
    }
    close(fd);
    const auto j = json::parse(answer, nullptr, false);
    if (!j.is_object()) {
        std::cerr << "CodeLite closed the connection.\n";
        return 2;
    }
    std::cout << j.value("text", "") << std::endl;
    return j.value("ok", false) ? 0 : 1;
}
