#include "clRustOutput.hpp"

#include <wx/crt.h>

#include <wx/regex.h>

namespace
{
/// These lines only count the messages before them
bool IsSummary(const wxString& message)
{
    static const wxRegEx re("^(could not compile|aborting due to|test failed, to rerun|[0-9]+ targets? failed|"
                            "[0-9]+ warnings? emitted|`.*generated [0-9]+ warning|build failed, waiting)");
    return re.Matches(message);
}

clRustOutput::Line MakeLine(clRustOutput::Kind kind, const wxRegEx& re, const wxString& text, size_t first)
{
    clRustOutput::Line line;
    line.kind = kind;
    line.file = re.GetMatch(text, first);
    line.line = wxAtoi(re.GetMatch(text, first + 1));
    line.column = wxAtoi(re.GetMatch(text, first + 2));
    return line;
}
} // namespace

clRustOutput::Line clRustOutput::Add(const wxString& text)
{
    static const wxRegEx re_message("^(error|warning)(\\[[^]]+\\])?: (.*)$");
    static const wxRegEx re_place("^ *(-->|:::) (.+):([0-9]+):([0-9]+)$");
    static const wxRegEx re_panic("^thread '.*' (\\([0-9]+\\) )?panicked at (.+):([0-9]+):([0-9]+):$");
    static const wxRegEx re_result("^test result: .* ([0-9]+) passed; ([0-9]+) failed;");

    if (text.empty()) {
        m_is_place_expected = false;
        return {};
    }
    if (re_message.Matches(text)) {
        m_is_place_expected = !IsSummary(re_message.GetMatch(text, 3));
        if (!m_is_place_expected) {
            return {};
        }
        return {.kind = re_message.GetMatch(text, 1) == "error" ? Kind::kError : Kind::kWarning};
    }
    if (re_place.Matches(text)) {
        const bool is_first = m_is_place_expected && re_place.GetMatch(text, 1) == "-->";
        m_is_place_expected = m_is_place_expected && !is_first;
        return MakeLine(is_first ? Kind::kPlace : Kind::kOtherPlace, re_place, text, 2);
    }
    if (re_panic.Matches(text)) {
        return MakeLine(Kind::kError, re_panic, text, 2);
    }
    if (re_result.Matches(text)) {
        m_has_tests = true;
        m_passed += wxAtol(re_result.GetMatch(text, 1));
        m_failed += wxAtol(re_result.GetMatch(text, 2));
    }
    return {};
}
