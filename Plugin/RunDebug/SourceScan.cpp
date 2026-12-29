#include "SourceScan.hpp"

#include <sstream>
#include <regex>
#include <algorithm>
#include <cctype>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace
{
using SourceScan::Language;

constexpr size_t MAX_VALUE_LENGTH = 60;
constexpr size_t MAX_LINE_LENGTH = 160;

bool IsIdentStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool IsIdent(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
bool IsBlank(char c) { return std::isspace(static_cast<unsigned char>(c)); }

/// Blank the range [from, to), keep the line breaks
void Blank(std::string& s, size_t from, size_t to)
{
    to = std::min(to, s.length());
    for (size_t i = from; i < to; ++i) {
        if (s[i] != '\n' && s[i] != '\r') {
            s[i] = ' ';
        }
    }
}

/// `pos` is at the opening quote. Return the position after the closing quote (or the end of the line)
size_t SkipQuoted(const std::string& s, size_t pos)
{
    const char quote = s[pos];
    for (size_t i = pos + 1; i < s.length(); ++i) {
        if (s[i] == '\\') {
            ++i;
        } else if (s[i] == quote) {
            return i + 1;
        } else if (s[i] == '\n') {
            return i;
        }
    }
    return s.length();
}

size_t FindEnd(const std::string& s, const std::string& what, size_t from)
{
    size_t where = s.find(what, from);
    return where == std::string::npos ? s.length() : where + what.length();
}

std::string MaskCxx(const std::string& text)
{
    std::string res = text;
    bool line_start = true; // only spaces were seen on this line
    size_t i = 0;
    while (i < text.length()) {
        const char c = text[i];
        const char next = i + 1 < text.length() ? text[i + 1] : '\0';
        size_t end = i;
        if (c == '\n') {
            line_start = true;
            ++i;
            continue;
        } else if (IsBlank(c)) {
            ++i;
            continue;
        } else if (c == '/' && next == '/') {
            end = std::min(text.find('\n', i), text.length());
        } else if (c == '/' && next == '*') {
            end = FindEnd(text, "*/", i + 2);
        } else if (c == '#' && line_start) {
            // a preprocessor line, with its continuation lines
            end = i;
            do {
                end = std::min(text.find('\n', end + 1), text.length());
            } while (end < text.length() &&
                     (text[end - 1] == '\\' || (text[end - 1] == '\r' && text[end - 2] == '\\')));
        } else if (c == '"') {
            if (i > 0 && text[i - 1] == 'R') {
                size_t paren = text.find('(', i);
                if (paren == std::string::npos) {
                    end = text.length();
                } else {
                    end = FindEnd(text, ")" + text.substr(i + 1, paren - i - 1) + "\"", paren);
                }
            } else {
                end = SkipQuoted(text, i);
            }
        } else if (c == '\'' && !(i > 0 && std::isxdigit(static_cast<unsigned char>(text[i - 1])))) {
            // not a digit separator (1'000)
            end = SkipQuoted(text, i);
        }

        line_start = false;
        if (end > i) {
            Blank(res, i, end);
            i = end;
        } else {
            ++i;
        }
    }
    return res;
}

std::string MaskPython(const std::string& text)
{
    std::string res = text;
    size_t i = 0;
    while (i < text.length()) {
        const char c = text[i];
        size_t end = i;
        if (c == '#') {
            end = std::min(text.find('\n', i), text.length());
        } else if (c == '"' || c == '\'') {
            const std::string triple(3, c);
            end = text.compare(i, 3, triple) == 0 ? FindEnd(text, triple, i + 3) : SkipQuoted(text, i);
        }
        if (end > i) {
            Blank(res, i, end);
            i = end;
        } else {
            ++i;
        }
    }
    return res;
}

/// `pos` is at a `'`. Return the position after a character such as 'x' or '\n', or `pos` for a lifetime such as 'a
size_t SkipRustChar(const std::string& s, size_t pos)
{
    if (pos + 1 >= s.length()) {
        return pos;
    }
    if (s[pos + 1] == '\\') {
        return SkipQuoted(s, pos);
    }
    size_t end = pos + 2;
    while (end < s.length() && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80) {
        ++end; // the other bytes of the same character
    }
    return end < s.length() && s[end] == '\'' ? end + 1 : pos;
}

std::string MaskRust(const std::string& text)
{
    std::string res = text;
    size_t i = 0;
    while (i < text.length()) {
        const char c = text[i];
        const char next = i + 1 < text.length() ? text[i + 1] : '\0';
        size_t end = i;
        if (c == '/' && next == '/') {
            end = std::min(text.find('\n', i), text.length());
        } else if (c == '/' && next == '*') {
            // these comments can contain others
            int depth = 0;
            for (end = i; end < text.length();) {
                if (text.compare(end, 2, "/*") == 0) {
                    ++depth;
                    end += 2;
                } else if (text.compare(end, 2, "*/") == 0) {
                    end += 2;
                    if (--depth == 0) {
                        break;
                    }
                } else {
                    ++end;
                }
            }
        } else if (c == '"') {
            // r"...", r#"..."#, br##"..."##
            size_t before = i;
            while (before > 0 && text[before - 1] == '#') {
                --before;
            }
            const size_t hashes = i - before;
            size_t word = before;
            while (word > 0 && IsIdent(text[word - 1])) {
                --word;
            }
            const std::string prefix = text.substr(word, before - word);
            if (prefix == "r" || prefix == "br" || prefix == "cr") {
                end = FindEnd(text, "\"" + std::string(hashes, '#'), i + 1);
            } else {
                // a string can have several lines
                for (end = i + 1; end < text.length() && text[end] != '"'; ++end) {
                    if (text[end] == '\\') {
                        ++end;
                    }
                }
                end = std::min(end + 1, text.length());
            }
        } else if (c == '\'') {
            end = SkipRustChar(text, i);
        }
        if (end > i) {
            Blank(res, i, end);
            i = end;
        } else {
            ++i;
        }
    }
    return res;
}

std::vector<std::string_view> SplitLines(const std::string& text)
{
    std::vector<std::string_view> lines;
    std::string_view view{text};
    size_t start = 0;
    while (start <= view.length()) {
        size_t end = std::min(view.find('\n', start), view.length());
        lines.push_back(view.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

/// The first word of a string
std::string_view FirstWord(std::string_view s)
{
    size_t start = 0;
    while (start < s.length() && !IsIdentStart(s[start])) {
        ++start;
    }
    size_t end = start;
    while (end < s.length() && IsIdent(s[end])) {
        ++end;
    }
    return s.substr(start, end - start);
}

bool HasWord(std::string_view s, std::string_view word)
{
    for (size_t pos = s.find(word); pos != std::string_view::npos; pos = s.find(word, pos + 1)) {
        const bool start_ok = pos == 0 || !IsIdent(s[pos - 1]);
        const size_t end = pos + word.length();
        if (start_ok && (end == s.length() || !IsIdent(s[end]))) {
            return true;
        }
    }
    return false;
}

/// Is the code before a `{` the header of a function (and not of a namespace, a type or a variable)?
bool IsFunctionHeader(std::string_view header)
{
    size_t paren = header.find('(');
    if (paren == std::string_view::npos) {
        return false;
    }
    std::string_view before = header.substr(0, paren);
    for (std::string_view word : {"namespace", "enum", "extern"}) {
        if (HasWord(before, word)) {
            return false;
        }
    }
    // `struct Foo make() {` is a function, `struct alignas(8) Foo {` is not
    std::string_view word = FirstWord(header);
    if ((word == "struct" || word == "class" || word == "union") && header.find("alignas") != std::string_view::npos) {
        return false;
    }
    return true;
}

/// The first line of the C, C++ or Rust function that contains `line`, or -1. `code` is masked
int FindFunctionStart(const std::string& code, Language lang, int line)
{
    const auto is_function = [lang](std::string_view header) {
        return lang == Language::RUST ? HasWord(header, "fn") : IsFunctionHeader(header);
    };
    struct Scope {
        bool is_function = false;
        int start_line = 0;
        size_t header_start = 0;
    };
    std::vector<Scope> scopes;
    int current_line = 0;
    int paren_depth = 0;
    size_t header_start = 0;
    int header_line = 0;
    bool in_header = false;
    for (size_t i = 0; i < code.length() && current_line < line; ++i) {
        const char c = code[i];
        if (c == '\n') {
            ++current_line;
            continue;
        }
        if (c == '(') {
            ++paren_depth;
        } else if (c == ')') {
            paren_depth = std::max(0, paren_depth - 1);
        }

        if (c == '{') {
            std::string_view header{code};
            header = in_header ? header.substr(header_start, i - header_start) : std::string_view{};
            scopes.push_back({is_function(header), in_header ? header_line : current_line, header_start});
            in_header = false;
        } else if (c == '}') {
            in_header = false;
            if (!scopes.empty()) {
                // `Foo::Foo() : a{1}, b{2} {`: this was not the body yet
                size_t next = code.find_first_not_of(" \t\r\n", i + 1);
                if (scopes.back().is_function && next != std::string::npos &&
                    (code[next] == ',' || code[next] == '{')) {
                    in_header = true;
                    header_start = scopes.back().header_start;
                    header_line = scopes.back().start_line;
                }
                scopes.pop_back();
            }
        } else if (c == ';' && paren_depth == 0) {
            in_header = false;
        } else if (!in_header && !IsBlank(c)) {
            in_header = true;
            header_start = i;
            header_line = current_line;
        }
    }

    for (const auto& scope : scopes) {
        if (scope.is_function) {
            return scope.start_line;
        }
    }
    return -1;
}

int GetIndent(std::string_view line)
{
    int indent = 0;
    for (char c : line) {
        if (c == ' ') {
            ++indent;
        } else if (c == '\t') {
            indent += 8 - indent % 8;
        } else {
            return c == '\r' ? -1 : indent;
        }
    }
    return -1; // an empty line
}

bool IsPythonDef(std::string_view line)
{
    std::string_view word = FirstWord(line);
    return word == "def" || (word == "async" && HasWord(line, "def"));
}

/// The lines of the current Python function (or of the module), up to `line` (included)
std::vector<int> GetPythonScopeLines(const std::vector<std::string_view>& lines, int line)
{
    int start = 0;
    int indent = GetIndent(lines[line]);
    bool in_function = false;
    for (int i = line - 1; i >= 0 && indent > 0; --i) {
        int cur = GetIndent(lines[i]);
        if (cur < 0 || cur >= indent) {
            continue;
        }
        indent = cur;
        if (IsPythonDef(lines[i])) {
            start = i;
            in_function = true;
            break;
        }
    }

    std::vector<int> result;
    int skip_indent = -1; // inside of another function, with this indentation
    for (int i = start; i <= line; ++i) {
        int cur = GetIndent(lines[i]);
        if (cur < 0) {
            continue;
        }
        if (skip_indent >= 0 && cur > skip_indent) {
            continue;
        }
        skip_indent = -1;
        if (IsPythonDef(lines[i]) && !(in_function && i == start)) {
            skip_indent = cur;
            continue;
        }
        result.push_back(i);
    }
    return result;
}

/// The variables that a line of masked code uses. Members (`a.b`, `a->b`, `A::b`) are not variables
std::vector<std::string> GetIdentifiers(std::string_view line)
{
    std::vector<std::string> result;
    size_t i = 0;
    while (i < line.length()) {
        if (!IsIdent(line[i])) {
            ++i;
            continue;
        }
        size_t start = i;
        while (i < line.length() && IsIdent(line[i])) {
            ++i;
        }
        if (!IsIdentStart(line[start])) {
            continue; // a number
        }
        size_t before = start;
        while (before > 0 && IsBlank(line[before - 1])) {
            --before;
        }
        std::string_view prefix = line.substr(0, before);
        if (prefix.ends_with("->") || prefix.ends_with("::") || (prefix.ends_with(".") && !prefix.ends_with("..."))) {
            continue;
        }
        result.emplace_back(line.substr(start, i - start));
    }
    return result;
}

/// Make a value short enough, and keep it on one line
std::string FormatValue(const std::string& value)
{
    std::string res;
    bool last_is_space = false;
    for (char c : value) {
        const bool is_space = IsBlank(c);
        if (is_space && last_is_space) {
            continue;
        }
        res += is_space ? ' ' : c;
        last_is_space = is_space;
    }
    if (res.length() > MAX_VALUE_LENGTH) {
        size_t cut = MAX_VALUE_LENGTH;
        // do not cut in the middle of a UTF-8 character
        while (cut > 0 && (static_cast<unsigned char>(res[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        res.resize(cut);
        res += "...";
    }
    return res;
}
} // namespace

namespace SourceScan
{
Language GetLanguage(const std::string& filename)
{
    size_t dot = filename.find_last_of("./\\");
    if (dot == std::string::npos || filename[dot] != '.') {
        return Language::NONE;
    }
    std::string ext = filename.substr(dot + 1);
    if (ext == "C") {
        return Language::CXX;
    }
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    if (ext == "c") {
        return Language::C;
    }
    if (ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "c++") {
        return Language::CXX;
    }
    if (ext == "py") {
        return Language::PYTHON;
    }
    if (ext == "rs") {
        return Language::RUST;
    }
    return Language::NONE;
}

std::string MaskNonCode(const std::string& text, Language lang)
{
    switch (lang) {
    case Language::C:
    case Language::CXX:
        return MaskCxx(text);
    case Language::PYTHON:
        return MaskPython(text);
    case Language::RUST:
        return MaskRust(text);
    case Language::NONE:
        break;
    }
    return text;
}

int FindMainLine(const std::string& text, Language lang)
{
    // most of the files have no main: do not scan them
    if (lang == Language::NONE || text.find("main") == std::string::npos) {
        return -1;
    }

    const std::string code = MaskNonCode(text, lang);
    if (lang == Language::PYTHON) {
        // the strings are masked, so check the original line as well
        const auto lines = SplitLines(text);
        const auto code_lines = SplitLines(code);
        for (size_t i = 0; i < lines.size(); ++i) {
            if (GetIndent(code_lines[i]) == 0 && FirstWord(code_lines[i]) == "if" &&
                HasWord(code_lines[i], "__name__") && lines[i].find("__main__") != std::string_view::npos) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int line = 0;
    int depth = 0;
    for (size_t i = 0; i < code.length(); ++i) {
        const char c = code[i];
        if (c == '\n') {
            ++line;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}') {
            --depth;
        } else if (depth == 0 && c == 'm' && code.compare(i, 4, "main") == 0 && (i == 0 || !IsIdent(code[i - 1])) &&
                   (i + 4 >= code.length() || !IsIdent(code[i + 4]))) {
            size_t pos = i + 4;
            auto skip_blanks = [&]() {
                while (pos < code.length() && IsBlank(code[pos])) {
                    ++pos;
                }
            };
            skip_blanks();
            if (pos >= code.length() || code[pos] != '(') {
                continue;
            }
            size_t before = i;
            while (before > 0 && IsBlank(code[before - 1])) {
                --before;
            }
            if (before > 0 && code[before - 1] == ':') {
                continue; // Foo::main
            }
            if (lang == Language::RUST && (before < 2 || code.compare(before - 2, 2, "fn") != 0)) {
                continue;
            }
            int parens = 0;
            for (; pos < code.length(); ++pos) {
                if (code[pos] == '(') {
                    ++parens;
                } else if (code[pos] == ')' && --parens == 0) {
                    ++pos;
                    break;
                }
            }
            // a definition has a body. A declaration ends with ';'
            pos = code.find_first_of("{;", pos);
            if (pos != std::string::npos && code[pos] == '{') {
                return line;
            }
        }
    }
    return -1;
}

std::vector<Test> FindPythonTests(const std::string& text)
{
    std::vector<Test> result;
    if (text.find("test") == std::string::npos) {
        return result;
    }
    static const std::regex class_line(R"(^class\s+([A-Za-z_]\w*)\s*(\(.*\))?\s*:)");
    static const std::regex function_line(R"(^(\s*)(async\s+)?def\s+(test\w*)\s*\()");
    std::istringstream stream{MaskNonCode(text, Language::PYTHON)};
    std::string line;
    std::string klass;          // the class of tests that the next lines are in
    size_t method_indent = 0;   // of its methods. 0: not known yet
    for (int number = 0; std::getline(stream, line); ++number) {
        const size_t indent = line.find_first_not_of(" \t\r");
        if (indent == std::string::npos) {
            continue;
        }
        std::smatch match;
        if (indent == 0) {
            klass.clear();
            method_indent = 0;
            if (std::regex_search(line, match, class_line)) {
                const std::string name = match[1].str();
                if (name.starts_with("Test") || match[2].str().find("TestCase") != std::string::npos) {
                    klass = name;
                }
            }
        }
        if (std::regex_search(line, match, function_line)) {
            const size_t at = match[1].length();
            if (at == 0) {
                result.push_back({number, match[3].str()});
            } else if (!klass.empty() && (method_indent == 0 || method_indent == at)) {
                method_indent = at;
                result.push_back({number, klass + "::" + match[3].str()});
            }
        } else if (!klass.empty() && indent > 0 && method_indent == 0 && line.find("def ", indent) == indent) {
            method_indent = indent;
        }
    }
    return result;
}

std::vector<Test> FindRustTests(const std::string& text)
{
    std::vector<Test> result;
    if (text.find("test") == std::string::npos) {
        return result;
    }
    const std::string code = MaskRust(text);
    std::vector<std::string> modules; // one for each open `{`. Empty: not a module
    std::string module;               // the name after the last `mod`
    bool is_test = false;             // there was a test attribute before this place
    int line = 0;
    for (size_t i = 0; i < code.length(); ++i) {
        const char c = code[i];
        if (c == '\n') {
            ++line;
        } else if (c == '{') {
            modules.push_back(module);
            module.clear();
            is_test = false;
        } else if (c == '}') {
            if (!modules.empty()) {
                modules.pop_back();
            }
        } else if (c == ';') {
            module.clear();
            is_test = false;
        } else if (c == '#' && i + 1 < code.length() && code[i + 1] == '[') {
            size_t end = i + 1;
            int depth = 0;
            for (; end < code.length(); ++end) {
                if (code[end] == '[') {
                    ++depth;
                } else if (code[end] == ']' && --depth == 0) {
                    break;
                }
            }
            // test, tokio::test(...), test_case(...), rstest. Not cfg(test)
            std::string name = code.substr(i + 2, end - i - 2);
            name = name.substr(0, name.find_first_of("( \t\r\n"));
            const size_t colon = name.rfind(':');
            name = colon == std::string::npos ? name : name.substr(colon + 1);
            is_test = is_test || name == "test" || name == "test_case" || name == "rstest";
            for (; i < end && i + 1 < code.length(); ++i) {
                line += code[i] == '\n' ? 1 : 0;
            }
        } else if (IsIdentStart(c)) {
            const auto read_word = [&]() {
                const size_t start = i;
                while (i < code.length() && IsIdent(code[i])) {
                    ++i;
                }
                return code.substr(start, i - start);
            };
            const std::string word = read_word();
            if (word == "mod" || word == "fn") {
                while (i < code.length() && IsBlank(code[i])) {
                    line += code[i] == '\n' ? 1 : 0;
                    ++i;
                }
                const std::string name = read_word();
                if (word == "mod") {
                    module = name;
                } else if (is_test && !name.empty()) {
                    std::string path;
                    for (const auto& item : modules) {
                        path += item.empty() ? "" : item + "::";
                    }
                    result.push_back({line, path + name});
                    is_test = false;
                }
            }
            --i;
        }
    }
    return result;
}

InlineValues_t GetInlineValues(const std::string& text, Language lang, int stop_line, const Variables_t& variables)
{
    InlineValues_t result;
    if (lang == Language::NONE || stop_line < 0 || variables.empty()) {
        return result;
    }

    const std::string code = MaskNonCode(text, lang);
    const auto lines = SplitLines(code);
    if (stop_line >= static_cast<int>(lines.size())) {
        return result;
    }

    std::vector<int> scope_lines;
    if (lang == Language::PYTHON) {
        scope_lines = GetPythonScopeLines(lines, stop_line);
    } else {
        int start = FindFunctionStart(code, lang, stop_line);
        if (start < 0) {
            return result;
        }
        for (int i = start; i <= stop_line; ++i) {
            scope_lines.push_back(i);
        }
    }

    std::unordered_map<std::string, std::string> values;
    for (const auto& [name, value] : variables) {
        values.insert({name, FormatValue(value)}); // does not replace an existing entry
    }

    std::unordered_set<std::string> seen;
    for (int line : scope_lines) {
        std::string annotation;
        std::unordered_set<std::string> on_this_line;
        for (const std::string& name : GetIdentifiers(lines[line])) {
            auto iter = values.find(name);
            if (iter == values.end() || !on_this_line.insert(name).second) {
                continue;
            }
            if (line == stop_line && seen.count(name) == 0) {
                continue; // not initialised yet
            }
            std::string item = name + " = " + iter->second;
            if (!annotation.empty() && annotation.length() + item.length() > MAX_LINE_LENGTH) {
                break;
            }
            annotation += (annotation.empty() ? "" : ", ") + item;
        }
        seen.insert(on_this_line.begin(), on_this_line.end());
        if (!annotation.empty()) {
            result.push_back({line, annotation});
        }
    }
    return result;
}
} // namespace SourceScan
