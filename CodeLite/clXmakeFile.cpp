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

std::vector<std::string> SplitList(const std::string& text)
{
    std::vector<std::string> words;
    size_t begin = 0;
    while (begin <= text.size()) {
        const size_t end = std::min(text.find(',', begin), text.size());
        if (end > begin) {
            words.push_back(text.substr(begin, end - begin));
        }
        begin = end + 1;
    }
    return words;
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

bool clXmakeFile::HasPackage(const Target& target, const clCppLibrary& library) const
{
    const std::string alias = library.GetAlias();
    return std::ranges::any_of(target.calls, [&](const Call& call) {
        return call.name == "add_packages" && std::ranges::any_of(call.strings, [&](const std::string& text) {
                   return text == alias || text == library.package;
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

bool clXmakeFile::HasCall(const std::vector<Call>& calls, const Call& wanted, bool first_text_only)
{
    return std::ranges::any_of(calls, [&](const Call& call) {
        if (call.name != wanted.name) {
            return false;
        }
        const auto has = [&](const std::string& text) {
            return std::ranges::find(call.strings, text) != call.strings.end();
        };
        return wanted.strings.empty() ||
               (first_text_only ? has(wanted.strings[0]) : std::ranges::all_of(wanted.strings, has));
    });
}

bool clXmakeFile::HasLibrary(const std::string& target, const clCppLibrary& library) const
{
    const auto lines = GetLines(library, {}).target_lines;
    if (lines.empty()) {
        return false;
    }
    // Without a package, the first line tells it: for example add_rules("yacc")
    std::vector<std::string> keys = library.part_lines;
    if (library.package.empty()) {
        keys.push_back(lines[0]);
    } else if (!library.target_lines.empty()) {
        keys.push_back(library.target_lines[0]);
    }
    const auto has_line = [&](const Target& item, const std::string& line) {
        const clXmakeFile wanted{line};
        return wanted.m_calls.empty() || HasCall(item.calls, wanted.m_calls[0], true);
    };
    const bool is_used = std::ranges::any_of(m_targets, [&](const Target& item) {
        return item.name == target && (library.package.empty() || HasPackage(item, library)) &&
               std::ranges::all_of(keys, [&](const std::string& line) { return has_line(item, line); });
    });
    if (!is_used || library.configs.empty()) {
        return is_used;
    }
    return HasRequires(library);
}

const clXmakeFile::Call* clXmakeFile::FindRequires(const clCppLibrary& library) const
{
    auto iter = std::ranges::find_if(m_calls, [&](const Call& call) {
        return call.name == "add_requires" && std::ranges::any_of(call.strings, [&](const std::string& text) {
                   return WithoutVersion(text) == library.package;
               });
    });
    return iter == m_calls.end() ? nullptr : &*iter;
}

bool clXmakeFile::HasRequires(const clCppLibrary& library) const
{
    if (library.package.empty()) {
        return false;
    }
    const Call* call = FindRequires(library);
    if (!call || library.configs.empty()) {
        return call != nullptr;
    }
    const auto now = ReadRequires(*call);
    return now && std::ranges::all_of(library.configs, [&](const auto& item) {
               const auto iter = now->configs.find(item.first);
               if (iter == now->configs.end()) {
                   return false;
               }
               const auto* wanted = std::get_if<std::string>(&item.second);
               const auto* there = std::get_if<std::string>(&iter->second);
               if (!wanted || !there) {
                   return iter->second == item.second;
               }
               const auto words = SplitList(*there);
               return std::ranges::all_of(SplitList(*wanted), [&](const std::string& word) {
                   return std::ranges::find(words, word) != words.end();
               });
           });
}

std::optional<clXmakeFile::Requires> clXmakeFile::ReadRequires(const Call& call) const
{
    // add_requires("name~label version", {option = value, configs = {name = value}})
    std::string_view text{m_text};
    text = text.substr(call.begin, call.end - call.begin);
    size_t pos = 0;
    const auto skip = [&](std::string_view wanted) {
        while (pos < text.size() && IsSpace(text[pos])) {
            ++pos;
        }
        const bool is_there = text.substr(pos).starts_with(wanted);
        pos += is_there ? wanted.size() : 0;
        return is_there;
    };
    const auto read_name = [&] {
        skip("");
        const size_t begin = pos;
        while (pos < text.size() && IsNameChar(text[pos])) {
            ++pos;
        }
        return std::string{text.substr(begin, pos - begin)};
    };
    const auto read_text = [&]() -> std::optional<std::string> {
        skip("");
        const char quote = pos < text.size() ? text[pos] : ' ';
        const size_t end = quote == '"' || quote == '\'' ? text.find(quote, pos + 1) : std::string_view::npos;
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        std::string value{text.substr(pos + 1, end - pos - 1)};
        pos = end + 1;
        return value.find_first_of("\\\n") == std::string::npos ? std::optional{value} : std::nullopt;
    };
    // {name = value, ...}. The function reads the value
    const auto read_table = [&](const auto& read_value) {
        if (!skip("{")) {
            return false;
        }
        while (!skip("}")) {
            const std::string name = read_name();
            if (name.empty() || !skip("=") || !read_value(name)) {
                return false;
            }
            if (!skip(",") && !skip("}")) {
                return false;
            }
            if (text[pos - 1] == '}') {
                return true;
            }
        }
        return true;
    };

    if (!skip("add_requires") || !skip("(")) {
        return std::nullopt;
    }
    const auto package = read_text();
    if (!package) {
        return std::nullopt;
    }
    Requires result;
    const size_t space = package->find(' ');
    const std::string name = package->substr(0, space);
    if (const size_t label = name.find('~'); label != std::string::npos) {
        result.label = name.substr(label);
        if (MakeLabel(result.label.substr(1)) != result.label.substr(1)) {
            return std::nullopt;
        }
    }
    if (space != std::string::npos) {
        // Longer or with other letters: the number of a commit, and it can be from a copy that anybody made
        constexpr size_t kMaxVersion = 30;
        result.version = package->substr(space + 1);
        if (result.version.size() > kMaxVersion ||
            result.version.find_first_not_of("vV0123456789.x*^~<>=| -") != std::string::npos) {
            return std::nullopt;
        }
    }
    if (skip(",")) {
        const auto read_config = [&](const std::string& key) {
            skip("");
            if (pos < text.size() && (text[pos] == '"' || text[pos] == '\'')) {
                const auto value = read_text();
                const bool is_good =
                    value && value->find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-,.") == std::string::npos;
                result.configs[key] = value.value_or("");
                return is_good;
            }
            const std::string value = read_name();
            result.configs[key] = value == "true";
            return value == "true" || value == "false";
        };
        const auto read_option = [&](const std::string& key) {
            if (key == "configs") {
                return read_table(read_config);
            }
            if (key == "alias") {
                const auto value = read_text();
                result.options[key] = value ? "\"" + *value + "\"" : "";
                return value && IsVersionText(*value);
            }
            const std::string value = read_name();
            result.options[key] = value;
            return (key == "system" || key == "optional") && (value == "true" || value == "false");
        };
        if (!read_table(read_option)) {
            return std::nullopt;
        }
    }
    return skip(")") && pos == text.size() ? std::optional{result} : std::nullopt;
}

std::string clXmakeFile::WriteRequires(const clCppLibrary& library, const Requires& requires_)
{
    std::string text = "add_requires(\"" + library.package + requires_.label;
    if (!requires_.version.empty()) {
        text += " " + requires_.version;
    }
    text += "\"";

    std::vector<std::string> extra;
    for (const auto& [name, value] : requires_.options) {
        extra.push_back(name + " = " + value);
    }
    if (!requires_.configs.empty()) {
        std::string configs;
        for (const auto& [name, value] : requires_.configs) {
            const auto* list = std::get_if<std::string>(&value);
            configs += (configs.empty() ? "" : ", ") + name + " = ";
            configs += list ? "\"" + *list + "\"" : (std::get<bool>(value) ? "true" : "false");
        }
        extra.push_back("configs = {" + configs + "}");
    }
    if (!extra.empty()) {
        text += ", {";
        for (size_t i = 0; i < extra.size(); ++i) {
            text += (i ? ", " : "") + extra[i];
        }
        text += "}";
    }
    return text + ")";
}

clXmakeFile::Lines clXmakeFile::GetLines(const clCppLibrary& library, const Options& options)
{
    Lines lines;
    lines.root_lines = library.root_lines;
    if (!library.package.empty()) {
        const std::string alias = library.GetAlias();
        const auto source = library.GetSource();
        Requires requires_;
        if (!options.own_copy.empty() && source == clCppLibrary::Source::kXmake) {
            // Xmake keeps the libraries with a label apart from the others
            requires_.label = "~" + MakeLabel(options.own_copy);
        }
        if (IsVersionText(options.version)) {
            requires_.version = options.version;
        }
        if (alias != library.package || !requires_.label.empty()) {
            requires_.options["alias"] = "\"" + alias + "\"";
        }
        if (library.system_copy) {
            requires_.options["system"] = "true";
        }
        requires_.configs = library.configs;
        if (options.linking != Linking::kDefault && source != clCppLibrary::Source::kSystem) {
            requires_.configs["shared"] = options.linking == Linking::kShared;
        }
        lines.requires_line = WriteRequires(library, requires_);
        lines.target_lines.push_back("add_packages(\"" + alias + "\")");
    }
    if (!library.copy.empty()) {
        // As a system folder: the warnings of its headers are not the problem of the user
        lines.target_lines.push_back("add_sysincludedirs(\"" + library.GetCopyFolder() + "\")");
    }
    lines.target_lines.insert(lines.target_lines.end(), library.target_lines.begin(), library.target_lines.end());
    if (!library.links.empty()) {
        std::string links;
        for (const auto& link : library.links) {
            links += (links.empty() ? "\"" : ", \"") + link + "\"";
        }
        lines.target_lines.push_back("add_syslinks(" + links + ")");
    }
    return lines;
}

std::optional<clXmakeFile::Lines> clXmakeFile::GetNewLines(const clCppLibrary& library, const Options& options) const
{
    Lines lines = GetLines(library, options);
    const Call* call = library.package.empty() ? nullptr : FindRequires(library);
    if (!call) {
        return lines;
    }
    auto now = ReadRequires(*call);
    if (!now) {
        // It stays as the user wrote it, when nothing must be switched on
        return library.configs.empty() ? std::optional{lines} : std::nullopt;
    }
    for (const auto& [name, value] : library.configs) {
        const auto* more = std::get_if<std::string>(&value);
        auto& there = now->configs[name];
        auto* list = std::get_if<std::string>(&there);
        if (!more || !list) {
            there = value;
            continue;
        }
        auto words = SplitList(*list);
        for (const auto& word : SplitList(*more)) {
            if (std::ranges::find(words, word) == words.end()) {
                *list += (list->empty() ? "" : ",") + word;
                words.push_back(word);
            }
        }
    }
    lines.requires_line = WriteRequires(library, *now);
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
    const auto lines = GetNewLines(library, options);
    if (!lines) {
        return std::nullopt;
    }
    std::string result = m_text;

    // The target first: it is further down, so the positions above it stay right
    std::string text;
    const Call* after = &item->calls[0];
    // Behind the last add_packages(), or else the last add_files(), or else target() itself
    for (const char* name : {"add_files", "add_packages"}) {
        for (const auto& call : item->calls) {
            if (call.depth == 0 && call.name == name) {
                after = &call;
            }
        }
    }
    const std::string indent = after == &item->calls[0] ? "    " : GetIndent(after->begin);
    const bool has_library = HasLibrary(target, library);
    for (const auto& line : lines->target_lines) {
        // A part of them can be there, from another library or from the user
        const clXmakeFile wanted{line};
        const bool is_there = std::ranges::any_of(m_targets, [&](const Target& one) {
            return one.name == target && !wanted.m_calls.empty() && HasCall(one.calls, wanted.m_calls[0], false);
        });
        if (!is_there && !has_library) {
            text += newline + indent + line;
        }
    }
    if (!text.empty()) {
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

    const size_t first_target = m_targets[0].calls[0].begin;
    std::string root;
    size_t moved = 0; // it can wrap around, and is only added
    const Call* requires_call = library.package.empty() ? nullptr : FindRequires(library);
    if (requires_call && !HasRequires(library)) {
        if (requires_call->begin > first_target) {
            return std::nullopt; // the new lines of the target moved it
        }
        const size_t length = requires_call->end - requires_call->begin;
        result.replace(requires_call->begin, length, lines->requires_line);
        moved = lines->requires_line.size() - length;
    }
    if (!lines->root_lines.empty()) {
        const clXmakeFile wanted{lines->root_lines[0]};
        if (wanted.m_calls.empty() || !HasCall(m_calls, wanted.m_calls[0], true)) {
            for (const auto& line : lines->root_lines) {
                root += line + newline;
            }
        }
    }
    if (!requires_call && !lines->requires_line.empty()) {
        root += lines->requires_line + newline;
    }
    if (!root.empty()) {
        // Behind the last add_requires() above the first target, or else behind the settings there, or else at the top
        const Call* last = nullptr;
        for (const auto& call : m_calls) {
            if (call.begin < first_target && call.depth == 0 && (!last || call.begin >= last->end)) {
                const bool is_requires = call.name == "add_requires";
                const bool is_setting = call.name.starts_with("add_") || call.name.starts_with("set_");
                if (is_requires || (is_setting && (!last || last->name != "add_requires"))) {
                    last = &call;
                }
            }
        }
        // option() and rule() above the target have settings of their own, which end at the next one of them
        const bool has_other_part = std::ranges::any_of(
            m_calls, [&](const Call& call) { return call.begin < first_target && IsRootCall(call.name); });
        size_t pos = 0;
        if (last && (!has_other_part || last->name == "add_requires")) {
            pos = m_text.find('\n', last->end);
            pos = pos == std::string::npos || pos > first_target ? 0 : pos + 1;
            if (requires_call && requires_call->begin < pos) {
                pos += moved;
            }
        }
        result.insert(pos, root);
    }

    // Read it again: never give back a file where the library is not really there
    const clXmakeFile check{result};
    if ((!library.package.empty() && !check.HasRequires(library)) || !check.HasLibrary(target, library) ||
        check.GetTargets() != GetTargets()) {
        return std::nullopt;
    }
    return result;
}
