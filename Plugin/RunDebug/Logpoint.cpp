#include "Logpoint.hpp"

#include <vector>

namespace
{
struct Part {
    bool is_expression = false;
    std::string text;
};

/// Split a message into text and expressions. Return false for a bad message
bool Parse(const std::string& message, std::vector<Part>& parts)
{
    std::string text;
    for (size_t i = 0; i < message.length(); ++i) {
        const char c = message[i];
        const bool is_double = i + 1 < message.length() && message[i + 1] == c;
        if ((c == '{' || c == '}') && is_double) {
            text += c;
            ++i;
        } else if (c == '}') {
            return false;
        } else if (c == '{') {
            // an expression can contain braces and strings
            size_t depth = 1;
            char quote = 0;
            std::string expression;
            for (++i; i < message.length(); ++i) {
                const char e = message[i];
                if (quote) {
                    if (e == '\\' && i + 1 < message.length()) {
                        expression += e;
                        expression += message[++i];
                        continue;
                    }
                    if (e == quote) {
                        quote = 0;
                    }
                } else if (e == '"' || e == '\'') {
                    quote = e;
                } else if (e == '{') {
                    ++depth;
                } else if (e == '}' && --depth == 0) {
                    break;
                }
                expression += e;
            }
            if (depth != 0 || expression.find_first_not_of(" \t") == std::string::npos) {
                return false;
            }
            if (!text.empty()) {
                parts.push_back({false, text});
                text.clear();
            }
            parts.push_back({true, expression});
        } else if (c != '\n' && c != '\r') {
            text += c;
        }
    }
    if (!text.empty()) {
        parts.push_back({false, text});
    }
    return !parts.empty();
}

std::string QuotePython(const std::string& str)
{
    std::string res = "'";
    for (char c : str) {
        if (c == '\\' || c == '\'') {
            res += '\\';
        }
        res += c;
    }
    return res + "'";
}
} // namespace

namespace Logpoint
{
bool IsValid(const std::string& message)
{
    std::vector<Part> parts;
    return Parse(message, parts);
}

std::string QuoteMI(const std::string& str)
{
    std::string res = "\"";
    for (char c : str) {
        if (c == '\\' || c == '"') {
            res += '\\';
        }
        res += c == '\n' ? std::string("\\n") : std::string(1, c);
    }
    return res + "\"";
}

std::string UnquoteMI(const std::string& str)
{
    size_t start = str.find('"');
    size_t end = str.rfind('"');
    if (start == std::string::npos || end <= start) {
        return str;
    }

    std::string res;
    for (size_t i = start + 1; i < end; ++i) {
        if (str[i] != '\\' || i + 1 == end) {
            res += str[i];
            continue;
        }
        const char c = str[++i];
        if (c >= '0' && c <= '7') {
            // gdb sends every byte of a non ASCII character as an octal number
            int value = 0;
            size_t digits = 0;
            for (; digits < 3 && i + digits < end && str[i + digits] >= '0' && str[i + digits] <= '7'; ++digits) {
                value = value * 8 + (str[i + digits] - '0');
            }
            i += digits - 1;
            res += static_cast<char>(value);
        } else if (c == 'n') {
            res += '\n';
        } else if (c == 't') {
            res += '\t';
        } else if (c == 'r') {
            res += '\r';
        } else {
            res += c;
        }
    }
    return res;
}

std::string ToGdbArguments(const std::string& message)
{
    std::vector<Part> parts;
    if (!Parse(message, parts)) {
        return {};
    }

    std::string format;
    std::string arguments;
    for (const auto& part : parts) {
        if (part.is_expression) {
            format += "%s";
            arguments += " " + QuoteMI("$cl_str(" + part.text + ")");
            continue;
        }
        for (char c : part.text) {
            format += c == '%' ? std::string("%%") : std::string(1, c);
        }
    }
    // gdb/MI parses the quotes, and then escapes the format again as a C string
    return QuoteMI(format + "\n") + arguments;
}

std::string GetGdbHelperCommand()
{
    return R"_(python exec("import gdb\nclass ClStr(gdb.Function):\n  def __init__(self): super().__init__('cl_str')\n)_"
           R"_(  def invoke(self, v):\n    try: return v.format_string(max_elements=50)\n)_"
           R"_(    except Exception as e: return '<' + str(e) + '>'\nClStr()"))_";
}

std::string
ToPythonCondition(const std::string& condition, size_t hit_count, const std::string& message, const std::string& key)
{
    std::vector<std::string> steps;
    if (!condition.empty()) {
        steps.push_back("(" + condition + ")");
    }
    if (hit_count > 1) {
        // count the hits in a dictionary that lives in the `sys` module
        steps.push_back("(lambda c, k: (c.update([k]), c[k] >= " + std::to_string(hit_count) +
                        ")[1])(__import__('sys').__dict__.setdefault('_codelite_hits', "
                        "__import__('collections').Counter()), " +
                        QuotePython(key) + ")");
    }

    std::vector<Part> parts;
    if (!message.empty() && Parse(message, parts)) {
        // print() returns None, so the debugger does not stop
        std::string print = "print(";
        for (const auto& part : parts) {
            print += (part.is_expression ? "(" + part.text + ")" : QuotePython(part.text)) + ", ";
        }
        steps.push_back(print + "sep='', flush=True)");
    }

    std::string result;
    for (const auto& step : steps) {
        result += (result.empty() ? "" : " and ") + step;
    }
    return result;
}
} // namespace Logpoint
