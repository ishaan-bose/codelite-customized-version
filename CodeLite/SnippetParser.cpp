#include "SnippetParser.hpp"

#include <algorithm>
#include <map>

namespace
{
bool IsDigit(char ch) { return ch >= '0' && ch <= '9'; }
bool IsNameChar(char ch) { return IsDigit(ch) || ch == '_' || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); }

class Parser
{
public:
    explicit Parser(std::string_view input)
        : m_input(input)
    {
    }

    Snippet Run()
    {
        ParseText(false);
        FillEmptyFields();
        if (std::ranges::none_of(m_snippet.fields, [](const auto& field) { return field.number == 0; })) {
            const int end = Size();
            m_snippet.fields.push_back({0, {end, end}});
        }
        return std::move(m_snippet);
    }

private:
    int Size() const { return static_cast<int>(m_snippet.text.size()); }
    bool AtEnd() const { return m_pos >= m_input.size(); }
    char Peek(size_t offset = 0) const { return m_pos + offset < m_input.size() ? m_input[m_pos + offset] : '\0'; }

    /// Parse until the end, or until the `}` that ends the default text of a field.
    /// @return false when the `}` is missing
    bool ParseText(bool in_field)
    {
        while (!AtEnd()) {
            const char ch = Peek();
            if (ch == '\\' && (Peek(1) == '$' || Peek(1) == '}' || Peek(1) == '\\')) {
                m_snippet.text += Peek(1);
                m_pos += 2;
            } else if (ch == '}' && in_field) {
                ++m_pos;
                return true;
            } else if (ch != '$' || !ParseDollar()) {
                m_snippet.text += ch;
                ++m_pos;
            }
        }
        return !in_field;
    }

    /// Parse a field or a variable. When it is not valid, nothing changes
    bool ParseDollar()
    {
        const size_t saved_pos = m_pos;
        const Snippet saved_snippet = m_snippet;
        ++m_pos; // the $
        const bool has_brace = Peek() == '{';
        if (has_brace) {
            ++m_pos;
        }

        std::string name;
        const bool is_number = IsDigit(Peek());
        while (is_number ? IsDigit(Peek()) : IsNameChar(Peek())) {
            name += Peek();
            ++m_pos;
        }

        // No sane snippet has a field number with more digits
        constexpr size_t kMaxDigits = 6;
        if (name.empty() || (is_number && name.size() > kMaxDigits) || (has_brace && !ParseBraces(is_number, name))) {
            m_pos = saved_pos;
            m_snippet = saved_snippet;
            return false;
        }
        if (!has_brace && is_number) {
            AddField(name, Size());
        }
        return true;
    }

    /// Parse what follows the name in `${name...}`
    bool ParseBraces(bool is_number, const std::string& name)
    {
        const int start = Size();
        const size_t field_index = m_snippet.fields.size();
        if (is_number) {
            // Add it before the fields that are inside its default text
            AddField(name, start);
        }

        const int saved_parent = m_parent;
        if (is_number) {
            m_parent = static_cast<int>(field_index);
        }
        const char ch = Peek();
        ++m_pos;
        bool ok = false;
        switch (ch) {
        case '}':
            ok = true;
            break;
        case ':':
            ok = ParseText(true);
            break;
        case '|':
            ok = is_number && ParseChoice();
            break;
        case '/':
            ok = SkipTransform();
            break;
        default:
            break;
        }
        m_parent = saved_parent;
        if (ok && is_number) {
            m_snippet.fields[field_index].range.end = Size();
        }
        return ok;
    }

    /// `${1|one,two|}`: use the first choice
    bool ParseChoice()
    {
        bool is_first = true;
        while (!AtEnd()) {
            char ch = Peek();
            if (ch == '|' && Peek(1) == '}') {
                m_pos += 2;
                return true;
            }
            if (ch == '\\' && Peek(1) != '\0') {
                ++m_pos;
                ch = Peek();
            } else if (ch == ',') {
                is_first = false;
            }
            if (is_first) {
                m_snippet.text += ch;
            }
            ++m_pos;
        }
        return false;
    }

    /// `${1/regex/format/options}`: transforms are not supported, the text is used as it is
    bool SkipTransform()
    {
        int depth = 1;
        while (!AtEnd()) {
            const char ch = Peek();
            if (ch == '\\') {
                ++m_pos;
            } else if (ch == '{') {
                ++depth;
            } else if (ch == '}' && --depth == 0) {
                ++m_pos;
                return true;
            }
            ++m_pos;
        }
        return false;
    }

    void AddField(const std::string& number, int pos)
    {
        m_snippet.fields.push_back({std::stoi(number), {pos, pos}, m_parent});
    }

    /// Fields with the same number have the same text: `${1:i} < 10; ++$1`
    void FillEmptyFields()
    {
        std::map<int, std::string> texts;
        for (const auto& field : m_snippet.fields) {
            const auto& range = field.range;
            if (range.end > range.start) {
                texts.emplace(field.number, m_snippet.text.substr(range.start, range.end - range.start));
            }
        }

        for (size_t i = 0; i < m_snippet.fields.size(); ++i) {
            const auto where = texts.find(m_snippet.fields[i].number);
            const auto range = m_snippet.fields[i].range;
            if (where == texts.end() || range.end > range.start) {
                continue;
            }
            const int pos = range.start;
            const int length = static_cast<int>(where->second.size());
            m_snippet.text.insert(pos, where->second);
            for (size_t k = 0; k < m_snippet.fields.size(); ++k) {
                auto& other = m_snippet.fields[k].range;
                const bool is_after = other.start > pos || (other.start == pos && k > i);
                if (k == i || Snippet::IsInside(m_snippet.fields, i, k)) {
                    other.end += length;
                } else if (is_after) {
                    other.start += length;
                    other.end += length;
                }
            }
        }
    }

    std::string_view m_input;
    size_t m_pos = 0;
    int m_parent = -1; // the field that is being parsed
    Snippet m_snippet;
};
} // namespace

bool Snippet::IsInside(const std::vector<SnippetField>& fields, size_t inner, size_t outer)
{
    for (int parent = fields[inner].parent; parent >= 0; parent = fields[parent].parent) {
        if (static_cast<size_t>(parent) == outer) {
            return true;
        }
    }
    return false;
}

bool Snippet::HasFields() const
{
    return std::ranges::any_of(fields, [](const auto& field) { return field.number != 0; });
}

Snippet Snippet::Parse(std::string_view input) { return Parser{input}.Run(); }

std::string Snippet::Indent(std::string_view input,
                            std::string_view eol,
                            std::string_view line_indent,
                            std::string_view indent_unit)
{
    std::string output;
    bool at_line_start = false; // the first line is already indented
    for (char ch : input) {
        if (ch == '\r') {
            continue;
        }
        if (ch == '\n') {
            output.append(eol).append(line_indent);
            at_line_start = true;
        } else if (ch == '\t' && at_line_start) {
            output.append(indent_unit);
        } else {
            output += ch;
            at_line_start = false;
        }
    }
    return output;
}
