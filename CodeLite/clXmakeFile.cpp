#include "clXmakeFile.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace
{
bool IsNameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

bool IsSpace(char c) { return std::isspace(static_cast<unsigned char>(c)); }

/// The length of the opening "[[" or "[=[" at `pos`, and 0 when there is none
size_t GetLongBracket(const std::string& text, size_t pos)
{
    if (pos >= text.size() || text[pos] != '[') {
        return 0;
    }
    size_t end = pos + 1;
    while (end < text.size() && text[end] == '=') {
        ++end;
    }
    return end < text.size() && text[end] == '[' ? end - pos + 1 : 0;
}

/// Skip a long text or comment. Returns the position behind it, or npos if it never ends
size_t SkipLongBracket(const std::string& text, size_t pos, size_t length)
{
    const std::string close = "]" + std::string(length - 2, '=') + "]";
    const size_t end = text.find(close, pos + length);
    return end == std::string::npos ? end : end + close.size();
}

constexpr std::array<std::string_view, 5> kPackageCalls = {
    "add_requires", "add_packages", "add_requireconfs", "remove_packages", "add_syslinks"};

/// These start a new part of the file, so the target ends there
bool IsRootCall(const std::string& name)
{
    static const std::vector<std::string> names{
        "target", "target_end", "option", "rule", "task", "package", "toolchain", "theme", "xpack"};
    return std::ranges::find(names, name) != names.end();
}

/// "sfml 2.6.x", "sfml~label" and "sfml" are the same package
std::string WithoutVersion(const std::string& text) { return text.substr(0, text.find_first_of(" ~")); }

/// Only the characters that a label of Xmake can have, for example "My-Game"
std::string MakeLabel(std::string text)
{
    std::ranges::replace_if(text, [](char c) { return !IsNameChar(c) && c != '-'; }, '-');
    return text;
}

bool IsVersionText(const std::string& text)
{
    return std::ranges::all_of(text, [](unsigned char c) {
        return std::isalnum(c) || std::string_view{" .-+_><=~^|*"}.find(static_cast<char>(c)) != std::string_view::npos;
    });
}
} // namespace

clXmakeFile::clXmakeFile(const std::string& text)
    : m_text(text)
{
    Parse();
}

void clXmakeFile::Parse()
{
    struct Open {
        size_t call;  ///< index in m_calls
        int brackets; ///< the number of open brackets before it
    };
    std::vector<Open> open;
    int brackets = 0;
    int depth = 0;
    size_t pos = 0;

    auto add_string = [&](std::string value) {
        if (!open.empty()) {
            m_calls[open.back().call].strings.push_back(std::move(value));
        }
    };

    while (pos < m_text.size()) {
        const char c = m_text[pos];
        if (m_text.compare(pos, 2, "--") == 0) {
            const size_t length = GetLongBracket(m_text, pos + 2);
            pos = length ? SkipLongBracket(m_text, pos + 2, length) : m_text.find('\n', pos);
        } else if (c == '"' || c == '\'') {
            std::string value;
            size_t end = pos + 1;
            while (end < m_text.size() && m_text[end] != c && m_text[end] != '\n') {
                if (m_text[end] == '\\' && end + 1 < m_text.size()) {
                    ++end;
                }
                value += m_text[end++];
            }
            if (end >= m_text.size() || m_text[end] != c) {
                m_valid = false; // the user is still typing
                return;
            }
            add_string(std::move(value));
            pos = end + 1;
        } else if (const size_t length = GetLongBracket(m_text, pos)) {
            const size_t end = SkipLongBracket(m_text, pos, length);
            if (end != std::string::npos) {
                add_string(m_text.substr(pos + length, end - pos - 2 * length));
            }
            pos = end;
        } else if (c == '(' || c == '{' || c == '[') {
            ++brackets;
            ++pos;
        } else if (c == ')' || c == '}' || c == ']') {
            --brackets;
            ++pos;
            if (!open.empty() && open.back().brackets == brackets) {
                m_calls[open.back().call].end = pos;
                open.pop_back();
            }
        } else if (IsNameChar(c)) {
            const size_t begin = pos;
            while (pos < m_text.size() && IsNameChar(m_text[pos])) {
                ++pos;
            }
            const std::string word = m_text.substr(begin, pos - begin);
            const bool is_member = begin > 0 && (m_text[begin - 1] == '.' || m_text[begin - 1] == ':');
            if (is_member) {
                continue;
            }
            // "for" and "while" have a "do", and only one "end"
            if (word == "do" || word == "if" || word == "function" || word == "repeat") {
                ++depth;
            } else if (word == "end" || word == "until") {
                --depth;
            } else {
                size_t next = pos;
                while (next < m_text.size() && (m_text[next] == ' ' || m_text[next] == '\t')) {
                    ++next;
                }
                const bool is_call = next < m_text.size() && m_text[next] == '(';
                // Lua allows: target "name"
                const bool is_short_call = brackets == 0 && next < m_text.size() &&
                                           (m_text[next] == '"' || m_text[next] == '\'') && next > begin;
                if (is_call) {
                    m_calls.push_back(Call{word, {}, begin, std::string::npos, depth});
                    open.push_back({m_calls.size() - 1, brackets});
                    pos = next;
                } else if (is_short_call &&
                           (IsRootCall(word) || std::ranges::find(kPackageCalls, word) != kPackageCalls.end())) {
                    m_valid = false; // rare, so it is left to the user
                    return;
                }
            }
        } else {
            ++pos;
        }
        if (pos == std::string::npos) {
            break;
        }
    }
    m_valid = open.empty() && brackets == 0 && depth == 0;
    if (!m_valid) {
        return;
    }

    bool in_target = false;
    size_t last_end = 0;
    for (const auto& call : m_calls) {
        const bool is_nested = call.begin < last_end; // is_plat("linux") in the brackets of another call
        last_end = std::max(last_end, call.end);
        if (is_nested) {
            // target("name", function () add_files("...") end)
            if (in_target && call.begin < m_targets.back().calls[0].end) {
                m_targets.back().calls.push_back(call);
                m_targets.back().simple = false;
            }
            continue;
        }
        if (IsRootCall(call.name)) {
            in_target = call.name == "target" && !call.strings.empty();
            if (in_target) {
                m_targets.push_back({call.strings[0], {call}, call.depth == 0});
            }
        } else if (in_target) {
            m_targets.back().calls.push_back(call);
        }
    }
}

std::vector<std::string> clXmakeFile::GetTargets() const
{
    std::vector<std::string> names;
    for (const auto& target : m_targets) {
        // The same target can be opened two times
        if (std::ranges::find(names, target.name) == names.end()) {
            names.push_back(target.name);
        }
    }
    return names;
}

const clXmakeFile::Target* clXmakeFile::FindTarget(const std::string& name) const
{
    auto iter = std::ranges::find(m_targets, name, &Target::name);
    return iter == m_targets.end() ? nullptr : &*iter;
}

bool clXmakeFile::HasLibrary(const std::string& target, const clCppLibrary& library) const
{
    if (library.package.empty()) {
        return false;
    }
    const std::string alias = library.GetAlias();
    for (const auto& item : m_targets) {
        if (item.name != target) {
            continue;
        }
        for (const auto& call : item.calls) {
            if (call.name == "add_packages" && std::ranges::any_of(call.strings, [&](const std::string& text) {
                    return text == alias || text == library.package;
                })) {
                return true;
            }
        }
    }
    return false;
}

bool clXmakeFile::HasRequires(const clCppLibrary& library) const
{
    return std::ranges::any_of(m_calls, [&](const Call& call) {
        return call.name == "add_requires" && std::ranges::any_of(call.strings, [&](const std::string& text) {
                   return WithoutVersion(text) == library.package;
               });
    });
}

std::vector<std::string> clXmakeFile::GetRequires() const
{
    std::vector<std::string> names;
    for (const auto& call : m_calls) {
        if (call.name != "add_requires" || call.end == std::string::npos) {
            continue;
        }
        // The names come first, then the options: add_requires("a", "b", {system = false, alias = "c"})
        const size_t options = std::min(m_text.find('{', call.begin), call.end);
        size_t pos = call.begin;
        for (const auto& text : call.strings) {
            pos = m_text.find(text, pos);
            if (pos >= options) {
                break;
            }
            pos += text.size();
            names.push_back(text);
        }
    }
    return names;
}

clXmakeFile::Lines clXmakeFile::GetLines(const clCppLibrary& library, const Options& options)
{
    const std::string alias = library.GetAlias();
    const bool is_own_copy = !options.own_copy.empty() && library.GetSource() == clCppLibrary::Source::kXmake;
    std::string arguments = "\"" + library.package;
    if (is_own_copy) {
        // Xmake keeps the libraries with a label apart from the others
        arguments += "~" + MakeLabel(options.own_copy);
    }
    if (!options.version.empty() && IsVersionText(options.version)) {
        arguments += " " + options.version;
    }
    arguments += "\"";

    std::vector<std::string> extra;
    if (alias != library.package || is_own_copy) {
        extra.push_back("alias = \"" + alias + "\"");
    }
    if (library.system_copy) {
        extra.push_back("system = true");
    }
    if (options.linking != Linking::kDefault && library.GetSource() != clCppLibrary::Source::kSystem) {
        extra.push_back(options.linking == Linking::kShared ? "configs = {shared = true}"
                                                            : "configs = {shared = false}");
    }
    if (!extra.empty()) {
        arguments += ", {";
        for (size_t i = 0; i < extra.size(); ++i) {
            arguments += (i ? ", " : "") + extra[i];
        }
        arguments += "}";
    }

    Lines lines;
    lines.requires_line = "add_requires(" + arguments + ")";
    lines.target_lines.push_back("add_packages(\"" + alias + "\")");
    if (!library.links.empty()) {
        std::string links;
        for (const auto& link : library.links) {
            links += (links.empty() ? "\"" : ", \"") + link + "\"";
        }
        lines.target_lines.push_back("add_syslinks(" + links + ")");
    }
    return lines;
}

std::string clXmakeFile::GetIndent(size_t pos) const
{
    const size_t newline = pos == 0 ? std::string::npos : m_text.rfind('\n', pos - 1);
    const size_t begin = newline == std::string::npos ? 0 : newline + 1;
    size_t end = begin;
    while (end < m_text.size() && (m_text[end] == ' ' || m_text[end] == '\t')) {
        ++end;
    }
    return m_text.substr(begin, end - begin);
}

std::optional<std::string>
clXmakeFile::AddLibrary(const std::string& target, const clCppLibrary& library, const Options& options) const
{
    const Target* item = FindTarget(target);
    if (!m_valid || !item || !item->simple) {
        return std::nullopt;
    }

    const std::string newline = m_text.find("\r\n") == std::string::npos ? "\n" : "\r\n";
    const Lines lines = GetLines(library, options);
    std::string result = m_text;

    // The target first: it is further down, so the positions above it stay right
    if (!HasLibrary(target, library)) {
        // Behind the last add_packages(), or else the last add_files(), or else target() itself
        const Call* after = &item->calls[0];
        for (const char* name : {"add_files", "add_packages"}) {
            for (const auto& call : item->calls) {
                if (call.depth == 0 && call.name == name) {
                    after = &call;
                }
            }
        }
        const std::string indent = after == &item->calls[0] ? "    " : GetIndent(after->begin);
        std::string text;
        for (const auto& line : lines.target_lines) {
            text += newline + indent + line;
        }
        // Behind a comment at the end of the line, but not when more code follows there
        size_t pos = after->end;
        size_t next = pos;
        while (next < result.size() && (result[next] == ' ' || result[next] == '\t' || result[next] == ';')) {
            ++next;
        }
        if (next >= result.size() || result[next] == '\r' || result[next] == '\n') {
            pos = next;
        } else if (result.compare(next, 2, "--") == 0 && !GetLongBracket(result, next + 2)) {
            pos = std::min(result.find_first_of("\r\n", next), result.size());
        }
        result.insert(pos, text);
    }

    if (!HasRequires(library)) {
        // Behind the last add_requires() above the first target, or else behind the settings there, or else at the top
        const size_t first_target = m_targets[0].calls[0].begin;
        const Call* after = nullptr;
        for (const auto& call : m_calls) {
            if (call.begin < first_target && call.depth == 0 && (!after || call.begin >= after->end)) {
                const bool is_requires = call.name == "add_requires";
                const bool is_setting = call.name.starts_with("add_") || call.name.starts_with("set_");
                if (is_requires || (is_setting && (!after || after->name != "add_requires"))) {
                    after = &call;
                }
            }
        }
        // option() and rule() above the target have settings of their own, which end at the next one of them
        const bool has_other_part = std::ranges::any_of(
            m_calls, [&](const Call& call) { return call.begin < first_target && IsRootCall(call.name); });
        size_t pos = 0;
        if (after && (!has_other_part || after->name == "add_requires")) {
            pos = result.find('\n', after->end);
            pos = pos == std::string::npos || pos > first_target ? 0 : pos + 1;
        }
        result.insert(pos, lines.requires_line + newline);
    }

    // Read it again: never give back a file where the library is not really there
    const clXmakeFile check{result};
    if (!check.HasRequires(library) || !check.HasLibrary(target, library) || check.GetTargets() != GetTargets()) {
        return std::nullopt;
    }
    return result;
}
