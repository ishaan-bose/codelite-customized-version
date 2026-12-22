#pragma once

#include <string>

/// Finds the nesting level of brackets. This is a pure class: feed it the brackets of the text, one by one, from the
/// top of the document.
class BracketScanner
{
public:
    /// Returned by Next() for a closing bracket that does not close anything
    static constexpr int kUnexpected = -1;

    static bool IsBracket(char ch)
    {
        return ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' || ch == '}';
    }

    BracketScanner() = default;
    /// Continue from a state that was returned by GetState()
    explicit BracketScanner(std::string state)
        : m_open(std::move(state))
    {
    }

    /// Return the nesting level of the bracket `ch`: 0 for the outer pair, 1 for the next pair and so on. An opening
    /// bracket and its closing bracket have the same level
    int Next(char ch)
    {
        char opening = 0;
        switch (ch) {
        case ')':
            opening = '(';
            break;
        case ']':
            opening = '[';
            break;
        case '}':
            opening = '{';
            break;
        default:
            m_open.push_back(ch);
            return static_cast<int>(m_open.length()) - 1;
        }

        // The user may be in the middle of typing: a missing ")" must not change the colours of the rest of the file,
        // so look for the opening bracket in the outer levels too
        const size_t where = m_open.rfind(opening);
        if (where == std::string::npos) {
            return kUnexpected;
        }
        m_open.resize(where);
        return static_cast<int>(where);
    }

    /// The brackets that are open now
    const std::string& GetState() const { return m_open; }

private:
    std::string m_open;
};
