#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

/// Builds the text of the inlay hints of one line. The editor control can not draw text inside a line, so all the hints
/// of a line are shown together at its end: `auto n = add(1, true);    n: int, count: 1, verbose: true`
///
/// This file has no wxWidgets code. All the strings are UTF-8, and all the positions are bytes
namespace InlayHintsText
{
struct Hint {
    enum class Kind { Type, Parameter };
    size_t offset = 0; // from the start of the line
    std::string label; // as sent by the server, for example ": int", "-> int" or "count:"
    Kind kind = Kind::Type;
};

constexpr size_t kMaxArgumentLength = 24;
constexpr size_t kMaxTextLength = 160;

inline bool IsWordChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || static_cast<unsigned char>(c) >= 0x80;
}

inline std::string Trim(std::string_view text)
{
    constexpr std::string_view kSpaces = " \t\r\n";
    const size_t start = text.find_first_not_of(kSpaces);
    if (start == std::string_view::npos) {
        return {};
    }
    return std::string{text.substr(start, text.find_last_not_of(kSpaces) - start + 1)};
}

/// Cut `text`, but never inside of a character
inline std::string Shorten(const std::string& text, size_t max_length)
{
    if (text.length() <= max_length) {
        return text;
    }
    size_t length = max_length;
    while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) {
        --length;
    }
    return Trim(text.substr(0, length)) + "\xE2\x80\xA6"; // "..."
}

/// The end of the template arguments that start at `pos` (a '<'), or npos when it is a "less than"
inline size_t FindTemplateEnd(std::string_view line, size_t pos)
{
    if (pos == 0 || !IsWordChar(line[pos - 1])) {
        return std::string_view::npos;
    }
    int depth = 0;
    for (size_t i = pos; i < line.length(); ++i) {
        const char c = line[i];
        if (c == '<') {
            ++depth;
        } else if (c == '>') {
            if (--depth == 0) {
                return i;
            }
        } else if (!IsWordChar(c) && std::string_view{" ,:*&"}.find(c) == std::string_view::npos) {
            return std::string_view::npos;
        }
    }
    return std::string_view::npos;
}

/// The argument that starts at `offset`. An argument can continue on the next line, then this is its first line
inline std::string GetArgument(std::string_view line, size_t offset)
{
    int depth = 0;
    char quote = 0;
    size_t end = std::min(offset, line.length());
    for (; end < line.length(); ++end) {
        const char c = line[end];
        if (quote) {
            if (c == '\\') {
                ++end;
            } else if (c == quote) {
                quote = 0;
            }
        } else if (c == '"' || (c == '\'' && (end == offset || !IsWordChar(line[end - 1])))) {
            // A quote after a digit is a separator: 1'000
            quote = c;
        } else if (c == '(' || c == '[' || c == '{') {
            ++depth;
        } else if (c == ')' || c == ']' || c == '}') {
            if (--depth < 0) {
                break;
            }
        } else if (c == '<') {
            const size_t template_end = FindTemplateEnd(line, end);
            if (template_end != std::string_view::npos) {
                end = template_end;
            }
        } else if (depth == 0 && (c == ',' || c == ';')) {
            break;
        }
    }
    end = std::min(end, line.length());
    const size_t start = std::min(offset, end);
    return Trim(line.substr(start, end - start));
}

/// The name that ends at `offset`
inline std::string GetNameBefore(std::string_view line, size_t offset)
{
    size_t end = std::min(offset, line.length());
    while (end > 0 && line[end - 1] == ' ') {
        --end;
    }
    size_t start = end;
    while (start > 0 && IsWordChar(line[start - 1])) {
        --start;
    }
    return std::string{line.substr(start, end - start)};
}

/// The text for one hint, or an empty string when there is nothing useful to show
inline std::string GetHintText(std::string_view line, const Hint& hint)
{
    std::string label = Trim(hint.label);
    if (hint.kind == Hint::Kind::Parameter) {
        while (!label.empty() && (label.back() == ':' || label.back() == '=')) {
            label.pop_back();
        }
        const std::string argument = Shorten(GetArgument(line, hint.offset), kMaxArgumentLength);
        return label.empty() || argument.empty() ? std::string{} : label + ": " + argument;
    }

    if (label.empty() || label == ": (lambda)") {
        return {};
    }
    if (label.front() != ':') {
        // The return type of a lambda
        return label;
    }
    const std::string type = Trim(std::string_view{label}.substr(1));
    const std::string name = GetNameBefore(line, hint.offset);
    return name.empty() ? type : name + ": " + type;
}

/// The text for all the hints of a line. The hints must be in the order of their positions
inline std::string GetLineText(std::string_view line, const std::vector<Hint>& hints)
{
    std::string text;
    for (const Hint& hint : hints) {
        const std::string hint_text = GetHintText(line, hint);
        if (!hint_text.empty()) {
            text += (text.empty() ? "" : ", ") + hint_text;
        }
    }
    return Shorten(text, kMaxTextLength);
}
} // namespace InlayHintsText
