#include "ShellText.hpp"

#include <cctype>

namespace ShellText
{
std::string Quote(const std::string& str)
{
    std::string res = "'";
    for (char c : str) {
        if (c == '\'') {
            res += "'\\''";
        } else {
            res += c;
        }
    }
    return res + "'";
}

Environment_t ParseEnvironment(const std::string& text)
{
    Environment_t result;
    size_t start = 0;
    while (start < text.length()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.length();
        }
        std::string line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        line.erase(0, line.find_first_not_of(" \t"));

        const size_t equal = line.find('=');
        if (equal == std::string::npos || equal == 0 || std::isdigit(static_cast<unsigned char>(line[0]))) {
            continue;
        }
        bool valid = true;
        for (size_t i = 0; i < equal; ++i) {
            valid = valid && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_');
        }
        if (valid) {
            result.push_back({line.substr(0, equal), line.substr(equal + 1)});
        }
    }
    return result;
}

std::string BuildRunCommand(const Environment_t& env, const std::vector<std::string>& program, const std::string& args)
{
    std::string res;
    if (!env.empty()) {
        res = "env";
        for (const auto& [name, value] : env) {
            res += " " + name + "=" + Quote(value);
        }
    }
    for (const std::string& word : program) {
        res += (res.empty() ? "" : " ") + Quote(word);
    }
    if (!args.empty()) {
        res += " " + args;
    }
    return res;
}

std::string BuildCmdCommand(const Environment_t& env, const std::vector<std::string>& program, const std::string& args)
{
    std::string res;
    for (const auto& [name, value] : env) {
        res += "set \"" + name + "=" + value + "\" && ";
    }
    for (size_t i = 0; i < program.size(); ++i) {
        res += (i == 0 ? "\"" : " \"") + program[i] + "\"";
    }
    if (!args.empty()) {
        res += " " + args;
    }
    return res;
}

static bool IsVariableName(const std::string& name)
{
    static const std::string kLetters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
    return !name.empty() && kLetters.find(name[0]) != std::string::npos &&
           name.find_first_not_of(kLetters + "0123456789") == std::string::npos;
}

std::string BuildScript(const Environment_t& env,
                        const std::string& working_dir,
                        const std::string& command,
                        const std::string& tty)
{
    std::string res = "#!/bin/sh\n";
    if (!working_dir.empty()) {
        res += "cd " + Quote(working_dir) + " || exit 1\n";
    }
    for (const auto& [name, value] : env) {
        if (!IsVariableName(name)) {
            // For example an exported bash function: the shell stops at a name that it does not accept
            continue;
        }
        res += "export " + name + "=" + Quote(value) + "\n";
    }
    res += "exec " + command;
    if (!tty.empty()) {
        const std::string quoted_tty = Quote(tty);
        res += " <" + quoted_tty + " >" + quoted_tty + " 2>&1";
    }
    return res + "\n";
}
} // namespace ShellText
