#include "Problems/SillyChecks.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace SillyChecks
{
namespace
{
constexpr size_t kMaxText = 1024 * 1024;

struct Token {
    std::string text; // a literal is kept with its quotes
    size_t pos = 0;
    bool IsLiteral() const
    {
        return !text.empty() &&
               (text[0] == '\'' || text[0] == '"' || std::isdigit(static_cast<unsigned char>(text[0])));
    }
    bool IsName() const
    {
        return !text.empty() && (std::isalpha(static_cast<unsigned char>(text[0])) || text[0] == '_');
    }
};

bool IsNameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

/// The words of the file, without comments and preprocessor lines
std::vector<Token> Tokenize(const std::string& text)
{
    static const char* operators[] = {"<<=", ">>=", "<=>", "->*", "...", "::", "->", "++", "--", "<<", ">>",
                                      "<=",  ">=",  "==",  "!=",  "&&",  "||", "+=", "-=", "*=", "/=", "%=",
                                      "&=",  "|=",  "^="};
    std::vector<Token> tokens;
    const size_t size = text.size();
    bool line_start = true;
    size_t i = 0;
    while (i < size) {
        const char c = text[i];
        if (c == '\n') {
            line_start = true;
            ++i;
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
        } else if (text.compare(i, 2, "//") == 0) {
            while (i < size && text[i] != '\n') {
                ++i;
            }
        } else if (text.compare(i, 2, "/*") == 0) {
            const size_t end = text.find("*/", i + 2);
            i = end == std::string::npos ? size : end + 2;
        } else if (c == '#' && line_start) {
            while (i < size && !(text[i] == '\n' && text[i - 1] != '\\' &&
                                 !(i >= 2 && text[i - 1] == '\r' && text[i - 2] == '\\'))) {
                ++i;
            }
        } else if (text.compare(i, 2, "R\"") == 0) {
            const size_t open = text.find('(', i + 2);
            if (open == std::string::npos) {
                break;
            }
            const std::string close = ")" + text.substr(i + 2, open - i - 2) + "\"";
            const size_t end = text.find(close, open);
            const size_t next = end == std::string::npos ? size : end + close.size();
            tokens.push_back({"\"\"", i});
            i = next;
            line_start = false;
        } else if (c == '"' || c == '\'') {
            size_t end = i + 1;
            while (end < size && text[end] != c && text[end] != '\n') {
                end += text[end] == '\\' ? 2 : 1;
            }
            end = std::min(end + 1, size);
            tokens.push_back({text.substr(i, end - i), i});
            i = end;
            line_start = false;
        } else if (IsNameChar(c)) {
            size_t end = i + 1;
            // 1'000'000 and 1.5
            while (end < size && (IsNameChar(text[end]) || (std::isdigit(static_cast<unsigned char>(c)) &&
                                                            (text[end] == '\'' || text[end] == '.')))) {
                ++end;
            }
            tokens.push_back({text.substr(i, end - i), i});
            i = end;
            line_start = false;
        } else {
            std::string op(1, c);
            for (const char* candidate : operators) {
                const std::string word = candidate;
                if (text.compare(i, word.size(), word) == 0) {
                    op = word;
                    break;
                }
            }
            tokens.push_back({op, i});
            i += op.size();
            line_start = false;
        }
    }
    return tokens;
}

class Checker
{
public:
    Checker(const std::string& text, bool is_header)
        : m_text(text)
        , m_isHeader(is_header)
        , m_tokens(Tokenize(text))
    {
    }

    std::vector<Finding> Run()
    {
        FindMaps();
        for (size_t i = 0; i < m_tokens.size(); ++i) {
            AlwaysTrue(i);
            SizeMinusOne(i);
            ChangeOfCopy(i);
            MapAdds(i);
            GetlineAfterRead(i);
        }
        if (m_isHeader) {
            HeaderMistakes();
        }
        return m_findings;
    }

private:
    const std::string& At(size_t i) const
    {
        static const std::string empty;
        return i < m_tokens.size() ? m_tokens[i].text : empty;
    }

    /// The token that closes the bracket at `open`, or the number of tokens
    size_t Closing(size_t open) const
    {
        const std::string& first = At(open);
        const std::string last = first == "(" ? ")" : first == "[" ? "]" : "}";
        int depth = 0;
        for (size_t i = open; i < m_tokens.size(); ++i) {
            if (At(i) == first) {
                ++depth;
            } else if (At(i) == last && --depth == 0) {
                return i;
            }
        }
        return m_tokens.size();
    }

    void Add(size_t from, size_t to, const char* code, const std::string& message)
    {
        const size_t start = m_tokens[from].pos;
        const size_t end = m_tokens[std::min(to, m_tokens.size() - 1)].pos + At(std::min(to, m_tokens.size() - 1)).size();
        Finding finding;
        finding.line = static_cast<int>(std::count(m_text.begin(), m_text.begin() + start, '\n'));
        const size_t newline = start == 0 ? std::string::npos : m_text.rfind('\n', start - 1);
        const size_t line_start = newline == std::string::npos ? 0 : newline + 1;
        const auto units = [this](size_t a, size_t b) {
            int count = 0;
            for (size_t i = a; i < b; ++i) {
                const unsigned char c = m_text[i];
                if ((c & 0xC0) != 0x80) {
                    count += c >= 0xF0 ? 2 : 1;
                }
            }
            return count;
        };
        finding.column = units(line_start, start);
        finding.length = units(start, end);
        finding.code = code;
        finding.message = message;
        m_findings.push_back(std::move(finding));
    }

    /// c == 'y' || 'Y'
    void AlwaysTrue(size_t i)
    {
        if ((At(i) != "==" && At(i) != "!=") || !(i + 1 < m_tokens.size() && m_tokens[i + 1].IsLiteral()) ||
            At(i + 2) != "||" || !(i + 3 < m_tokens.size() && m_tokens[i + 3].IsLiteral())) {
            return;
        }
        const std::string& after = At(i + 4);
        const std::string& value = At(i + 3);
        // "|| 0" can be meant, and "|| 1 < x" compares something else
        if ((after == ")" || after == "||" || after == ";" || after == "?") && value != "0" && value != "false") {
            Add(i + 3,
                i + 3,
                "codelite-always-true",
                "This is always true: " + value + " is not compared with anything. Write the comparison again, as in "
                                                  "c == 'y' || c == 'Y'");
        }
    }

    /// i <= v.size() - 1
    void SizeMinusOne(size_t i)
    {
        if (At(i) != "<=") {
            return;
        }
        size_t k = i + 1;
        while (k < m_tokens.size() && (m_tokens[k].IsName() || At(k) == "." || At(k) == "->" || At(k) == "::")) {
            ++k;
        }
        if (k >= i + 4 && (At(k - 1) == "size" || At(k - 1) == "length") && At(k) == "(" && At(k + 1) == ")" &&
            At(k + 2) == "-" && At(k + 3) == "1") {
            Add(i,
                k + 3,
                "codelite-size-minus-one",
                "When it is empty, size() - 1 is a huge number and the loop goes past the end. Write < size()");
        }
    }

    /// for (auto x : v) x *= 2;
    void ChangeOfCopy(size_t i)
    {
        if (At(i) != "for" || At(i + 1) != "(") {
            return;
        }
        const size_t close = Closing(i + 1);
        size_t colon = i + 2;
        while (colon < close && At(colon) != ":" && At(colon) != ";") {
            if (At(colon) == "&" || At(colon) == "&&" || At(colon) == "*" || At(colon) == "[") {
                return;
            }
            ++colon;
        }
        if (colon >= close || At(colon) != ":" || colon < i + 4 || !m_tokens[colon - 1].IsName()) {
            return;
        }
        const std::string& name = At(colon - 1);
        size_t end = close + 1;
        if (At(end) == "{") {
            end = Closing(end);
        } else {
            while (end < m_tokens.size() && At(end) != ";") {
                ++end;
            }
        }
        size_t change = 0;
        bool read_after = false;
        for (size_t k = close + 1; k < end; ++k) {
            if (At(k) != name || At(k - 1) == "." || At(k - 1) == "->") {
                continue;
            }
            const std::string& next = At(k + 1);
            const std::string& before = At(k - 1);
            const bool statement_start = before == ";" || before == "{" || before == "}" || before == ")";
            if (statement_start && (next == "=" || next == "+=" || next == "-=" || next == "*=" || next == "/=" ||
                                    next == "++" || next == "--")) {
                change = k;
                read_after = false;
            } else if (change != 0) {
                // Its own statement does not count: x = x + 1
                bool other_statement = false;
                for (size_t j = change; j < k; ++j) {
                    other_statement = other_statement || At(j) == ";";
                }
                read_after = read_after || other_statement;
            }
        }
        if (change != 0 && !read_after) {
            Add(change,
                change + 1,
                "codelite-change-of-copy",
                "'" + name + "' is a copy, so this change is lost. To change the items, write auto& " + name);
        }
    }

    void FindMaps()
    {
        for (size_t i = 0; i < m_tokens.size(); ++i) {
            if ((At(i) != "map" && At(i) != "unordered_map") || At(i + 1) != "<" || (i > 0 && At(i - 1) == ".")) {
                continue;
            }
            int depth = 0;
            size_t k = i + 1;
            for (; k < m_tokens.size() && At(k) != ";"; ++k) {
                if (At(k) == "<") {
                    ++depth;
                } else if (At(k) == ">") {
                    --depth;
                } else if (At(k) == ">>") {
                    depth -= 2;
                }
                if (depth <= 0) {
                    break;
                }
            }
            ++k;
            while (At(k) == "&" || At(k) == "const" || At(k) == "*") {
                ++k;
            }
            if (k < m_tokens.size() && m_tokens[k].IsName() && At(k + 1) != "(" && At(k + 1) != "::") {
                m_maps.insert(At(k));
            }
        }
    }

    /// if (m["bob"] > 0)
    void MapAdds(size_t i)
    {
        if (At(i) != "if" && At(i) != "while") {
            return;
        }
        const size_t open = At(i + 1) == "constexpr" ? i + 2 : i + 1;
        if (At(open) != "(") {
            return;
        }
        const size_t close = Closing(open);
        std::set<std::string> checked;
        for (size_t k = open + 1; k < close; ++k) {
            if (!m_maps.contains(At(k))) {
                continue;
            }
            if (At(k + 1) == "." && (At(k + 2) == "count" || At(k + 2) == "contains" || At(k + 2) == "find")) {
                checked.insert(At(k));
            }
            if (At(k + 1) != "[" || checked.contains(At(k))) {
                continue;
            }
            const size_t end = Closing(k + 1);
            const std::string& next = At(end + 1);
            if (next == ">" || next == "<" || next == "==" || next == "!=" || next == ">=" || next == "<=" ||
                next == "&&" || next == "||" || end + 1 == close) {
                Add(k,
                    end,
                    "codelite-map-adds",
                    "Reading " + At(k) + "[...] adds the key to the map when it is not there. Ask first with " + At(k) +
                        ".contains(...) or .count(...)");
            }
        }
    }

    /// cin >> n; ... getline(cin, line);
    void GetlineAfterRead(size_t i)
    {
        if ((At(i) != "cin") || At(i + 1) != ">>" || At(i + 2) == "ws" || (i > 1 && At(i - 2) == "getline")) {
            return;
        }
        // Only a number or a word is read with >>: the Enter stays in the input
        int depth = 0;
        size_t k = i + 2;
        while (k < m_tokens.size() && At(k) != ";" && At(k) != "{") {
            ++k;
        }
        for (; k < m_tokens.size() && depth >= 0; ++k) {
            if (At(k) == "{") {
                ++depth;
            } else if (At(k) == "}") {
                --depth;
            } else if (At(k) == "ignore" || At(k) == "ws" || At(k) == "sync") {
                return;
            } else if (At(k) == "cin" && At(k + 1) == ">>") {
                return; // that one is checked on its own
            } else if (At(k) == "getline" && At(k + 1) == "(") {
                const size_t first = At(k + 2) == "std" ? k + 4 : k + 2;
                if (At(first) == "cin" && At(first + 1) == ",") {
                    Add(k,
                        k,
                        "codelite-getline",
                        "This reads the rest of the line of the earlier cin >>, which is empty. Call cin.ignore() "
                        "before it");
                }
                return;
            }
        }
    }

    void HeaderMistakes()
    {
        static const std::set<std::string> types = {
            "int", "double", "float", "bool", "char", "long", "short", "unsigned", "size_t", "string"};
        std::vector<bool> braces; // true: the braces of a namespace
        bool next_is_namespace = false;
        size_t statement = 0;
        int parens = 0;
        for (size_t i = 0; i < m_tokens.size(); ++i) {
            const std::string& token = At(i);
            const bool at_namespace_level = std::all_of(braces.begin(), braces.end(), [](bool b) { return b; });
            if (token == "namespace" && (i == 0 || At(i - 1) != "using")) {
                next_is_namespace = true;
            }
            if (token == "(") {
                ++parens;
            } else if (token == ")") {
                --parens;
            } else if (token == "{") {
                braces.push_back(next_is_namespace);
                next_is_namespace = false;
                statement = i + 1;
            } else if (token == "}") {
                if (!braces.empty()) {
                    braces.pop_back();
                }
                statement = i + 1;
            } else if (token == ";" && parens == 0) {
                next_is_namespace = false;
                statement = i + 1;
            }
            if (!at_namespace_level || parens != 0 || i != statement) {
                continue;
            }
            if (token == "using" && At(i + 1) == "namespace" && At(i + 2) == "std" && At(i + 3) == ";") {
                Add(i,
                    i + 2,
                    "codelite-using-in-header",
                    "'using namespace std' in a header changes every file that includes it. Write std:: instead");
                continue;
            }
            size_t k = i;
            if (At(k) == "std" && At(k + 1) == "::") {
                k += 2;
            }
            if (!types.contains(At(k))) {
                continue;
            }
            while (types.contains(At(k))) {
                ++k;
            }
            if (k < m_tokens.size() && m_tokens[k].IsName() && (At(k + 1) == "=" || At(k + 1) == ";")) {
                Add(k,
                    k,
                    "codelite-variable-in-header",
                    "A variable that is defined in a header gives 'multiple definition' when two files include it. "
                    "Write inline before it");
            }
        }
    }

    const std::string& m_text;
    bool m_isHeader;
    std::vector<Token> m_tokens;
    std::set<std::string> m_maps;
    std::vector<Finding> m_findings;
};
} // namespace

std::vector<Finding> Check(const std::string& text, bool is_header)
{
    if (text.size() > kMaxText) {
        return {};
    }
    return Checker(text, is_header).Run();
}
} // namespace SillyChecks
