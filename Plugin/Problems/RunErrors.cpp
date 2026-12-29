#include "Problems/RunErrors.hpp"

#include <algorithm>
#include <optional>
#include <regex>
#include <sstream>

wxDEFINE_EVENT(wxEVT_RUN_OUTPUT_CHANGED, clCommandEvent);

namespace RunErrors
{
namespace
{
/// The files of Python and of the installed packages: the user wants to see the line of their own code
bool IsLibraryFile(std::string file)
{
    std::replace(file.begin(), file.end(), '\\', '/'); // Windows
    // The files of Python itself on Windows are in "Lib"
    if (file.find("/Lib/") != std::string::npos &&
        (file.find("cpython-") != std::string::npos || file.find("/Python3") != std::string::npos)) {
        return true;
    }
    return file.starts_with("<") || file.find("/site-packages/") != std::string::npos ||
           file.find("/dist-packages/") != std::string::npos || file.find("/lib/python") != std::string::npos;
}
} // namespace

std::vector<Error> Parse(const std::string& text)
{
    static const std::regex re_python_frame{R"re(^\s+File "([^"]+)", line (\d+).*$)re"};
    static const std::regex re_python_error{R"re(^([A-Za-z_][\w.]*)(: .*)?$)re"};
    // A full path starts with "/", or with a drive like "C:\" on Windows
    static const std::regex re_assert{R"re(^\S+: ((?:[A-Za-z]:[\\/]|/)[^:]+):(\d+): .*(Assertion .* failed)\.?$)re"};
    // What assert() writes with the compiler of Windows (MinGW)
    static const std::regex re_windows_assert{R"re(^(Assertion failed): (.*), file (.+), line (\d+)$)re"};
    static const std::regex re_sanitizer{R"re(^((?:[A-Za-z]:[\\/]|/)[^:]+):(\d+):(\d+): (runtime error: .*)$)re"};
    static const std::regex re_rust_panic{
        R"re(^thread '.*' (?:\(\d+\) )?panicked at ((?:[A-Za-z]:)?[^:]+):(\d+):(\d+):$)re"};
    // std::regex is recursive: a very long line can use the whole stack
    constexpr size_t kMaxLineLength = 1000;

    std::vector<Error> errors;
    auto add = [&errors](Error error) {
        if (std::find(errors.begin(), errors.end(), error) == errors.end()) {
            errors.push_back(std::move(error));
        }
    };

    std::optional<Error> frame; // the last line of the traceback, a line of the user's code if there is one
    bool in_traceback = false;
    std::optional<Error> panic; // its message is in the next line
    std::istringstream stream{text};
    std::string line;
    while (std::getline(stream, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (line.empty() || line.length() > kMaxLineLength) {
            continue;
        }

        std::smatch match;
        if (panic) {
            panic->message = line;
            add(*panic);
            panic.reset();
        } else if (line.starts_with("Traceback (most recent call last)")) {
            frame.reset();
            in_traceback = true;
        } else if (line[0] == ' ') {
            // A syntax error in the main file has no "Traceback" line
            if (std::regex_match(line, match, re_python_frame) && match.length(2) < 9 &&
                (!frame || !IsLibraryFile(match.str(1)) || IsLibraryFile(frame->file))) {
                frame = Error{match.str(1), std::stoi(match.str(2)), 0, {}};
            }
        } else if (frame || in_traceback) {
            if (frame && std::regex_match(line, match, re_python_error) && match.str(1) != "KeyboardInterrupt") {
                frame->message = line;
                add(*frame);
            }
            frame.reset();
            in_traceback = false;
        } else if (std::regex_match(line, match, re_rust_panic) && match.length(2) < 9 && match.length(3) < 9) {
            // A place in the library of Rust does not help the user
            if (!match.str(1).starts_with("/rustc/") && match.str(1).find("/rustlib/src/") == std::string::npos) {
                panic = Error{match.str(1), std::stoi(match.str(2)), std::stoi(match.str(3)), {}};
            }
        } else if (std::regex_match(line, match, re_assert) && match.length(2) < 9) {
            add({match.str(1), std::stoi(match.str(2)), 0, match.str(3)});
        } else if (std::regex_match(line, match, re_windows_assert) && match.length(4) < 9) {
            add({match.str(3), std::stoi(match.str(4)), 0, match.str(1) + ": " + match.str(2)});
        } else if (std::regex_match(line, match, re_sanitizer) && match.length(2) < 9 && match.length(3) < 9) {
            add({match.str(1), std::stoi(match.str(2)), std::stoi(match.str(3)), match.str(4)});
        }
    }
    return errors;
}
} // namespace RunErrors
