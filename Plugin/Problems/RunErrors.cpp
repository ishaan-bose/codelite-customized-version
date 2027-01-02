#include "Problems/RunErrors.hpp"

#include "Problems/ErrorText.hpp"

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
/// Crashes: the reports of the address sanitizer, and the few words that a program says before it dies
void ParseCrashes(const std::string& text, std::vector<Error>& errors)
{
    constexpr size_t kMaxLineLength = 1000;
    static const std::regex re_report{R"re(^(?:==\d+==)?\s*ERROR: (?:AddressSanitizer|LeakSanitizer): (.*)$)re"};
    static const std::regex re_frame{
        R"re(^\s*#\d+ 0x[0-9a-fA-F]+ in .+ ((?:[A-Za-z]:)?[\\/][^:()]+):(\d{1,8})(?::(\d{1,8}))?$)re"};
    static const std::regex re_exception{R"re(^terminate called after throwing an instance of '(.+)'$)re"};

    std::vector<std::string> lines;
    std::istringstream stream{text};
    for (std::string line; std::getline(stream, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        lines.push_back(line.length() > kMaxLineLength ? std::string() : std::move(line));
    }

    // What the program said itself, before it died
    std::string said;
    size_t report = lines.size();
    std::string kind;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        std::smatch match;
        if (line.starts_with("terminate called without an active exception")) {
            said = "A std::thread ended without join() or detach()";
        } else if (std::regex_match(line, match, re_exception)) {
            said = "Nothing caught the exception " + match.str(1);
            if (i + 1 < lines.size()) {
                if (const size_t what = lines[i + 1].find("what():"); what != std::string::npos) {
                    said += ": " + lines[i + 1].substr(lines[i + 1].find_first_not_of(" ", what + 7));
                }
            }
        } else if (line.find("double free") != std::string::npos &&
                   line.find("AddressSanitizer") == std::string::npos) {
            said = "The same memory was deleted twice: two owners delete it";
        } else if (line.find("Assertion '__n < this->size()' failed") != std::string::npos) {
            said = "An index is past the end of a vector or a string";
        } else if (line.starts_with("Segmentation fault")) {
            said = "The program used memory that is not its own, often through a null or a deleted pointer. "
                   "Run with Safety Checks shows the line";
        } else if (std::regex_match(line, match, re_report)) {
            report = i;
            kind = match.str(1);
        }
    }
    if (report == lines.size()) {
        if (!said.empty()) {
            errors.push_back({{}, 0, 0, said});
        }
        return;
    }

    const auto is = [&kind](const char* word) { return kind.find(word) != std::string::npos; };
    std::string message;
    if (is("detected memory leaks")) {
        message = "Memory was never freed (a leak). It was taken here";
    } else if (is("stack-overflow")) {
        message = "A function keeps calling itself, until the memory for calls is full";
    } else if (is("double-free")) {
        message = "The same memory is deleted twice: two owners delete it";
    } else if (is("heap-use-after-free")) {
        message = "Memory is used after it was deleted";
        // A vector that grows moves its items: the old place is deleted
        for (size_t i = report; i < lines.size(); ++i) {
            if (lines[i].find("_M_realloc") != std::string::npos || lines[i].find("_M_erase") != std::string::npos) {
                message = "A container changed while you were still using one of its items (in a loop, or through a "
                          "reference or pointer)";
                break;
            }
        }
    } else if (is("buffer-overflow") || is("container-overflow")) {
        message = "Read or write past the end of an array or a vector";
    } else if (is("use-after-scope") || is("use-after-return")) {
        message = "A variable is used after it stopped to exist";
    } else if (is("SEGV")) {
        message = is("address 0x000000000000") ? "A null pointer is used"
                                               : "Memory that is not the program's own is used: a wrong pointer";
    } else if (is("FPE")) {
        message = "A whole number is divided by zero";
    } else if (is("ABRT") || is("abort")) {
        message = said.empty() ? "The program stopped itself (abort or a failed check)" : said;
    } else {
        message = "Safety check: " + kind.substr(0, kind.find(" on "));
    }

    // The first line of the user in the report
    Error error{{}, 0, 0, message};
    for (size_t i = report + 1; i < lines.size(); ++i) {
        std::smatch match;
        if (std::regex_match(lines[i], match, re_frame) && !ErrorText::IsSystemFile(match.str(1)) &&
            match.str(1).find("/libsanitizer/") == std::string::npos) {
            error.file = match.str(1);
            error.line = std::stoi(match.str(2));
            error.column = match[3].matched ? std::stoi(match.str(3)) : 0;
            break;
        }
    }
    errors.push_back(std::move(error));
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
    ParseCrashes(text, errors);
    return errors;
}
} // namespace RunErrors
