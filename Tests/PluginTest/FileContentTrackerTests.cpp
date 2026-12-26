#include "LSP/FileContentTracker.hpp"

#include <doctest.h>
#include <string>
#include <vector>

namespace
{
/// Do what a language server does with a change. A place that is not in the text is an error
std::wstring Apply(const std::wstring& text, const LSP::TextDocumentContentChangeEvent& change)
{
    const auto& range = change.GetRange();
    if (!range.IsOk()) {
        return change.GetText().ToStdWstring();
    }
    const auto find = [&text](const LSP::Position& position) {
        size_t offset = 0;
        for (int line = 0; line < position.GetLine(); ++line) {
            offset = text.find(L'\n', offset);
            REQUIRE_NE(offset, std::wstring::npos);
            ++offset;
        }
        for (int column = 0; column < position.GetCharacter(); ++offset) {
            REQUIRE_LT(offset, text.length());
            REQUIRE_NE(text[offset], L'\n');
            column += static_cast<unsigned long>(text[offset]) > 0xFFFF ? 2 : 1;
        }
        return offset;
    };
    const size_t start = find(range.GetStart());
    const size_t end = find(range.GetEnd());
    REQUIRE_LE(start, end);
    return text.substr(0, start) + change.GetText().ToStdWstring() + text.substr(end);
}
} // namespace

TEST_CASE("FileContentTracker: the server has the same text after a change")
{
    const std::vector<wxString> texts = {"",
                                         "\n",
                                         "a",
                                         "a\n",
                                         "a\n\n",
                                         "a\nb",
                                         "a\nb\n",
                                         "a\nbc",
                                         "b\n",
                                         "a\nx\nb\n",
                                         "a\nx\nx\nb",
                                         "a\r\nb\r\n",
                                         "a\rb\n",
                                         wxString::FromUTF8("a\n\xF0\x9F\x98\x80 \xC3\xA4"),
                                         wxString::FromUTF8("a\n\xF0\x9F\x98\x81 \xC3\xA4z")};
    FileContentTracker tracker;
    for (const wxString& before : texts) {
        for (const wxString& after : texts) {
            CAPTURE(before.ToStdString(wxConvUTF8));
            CAPTURE(after.ToStdString(wxConvUTF8));
            std::wstring text = before.ToStdWstring();
            for (const auto& change : tracker.changes_from(before, after)) {
                text = Apply(text, change);
            }
            CHECK(text == after.ToStdWstring());
        }
    }
    CHECK(tracker.changes_from("a\n", "a\n").empty());
}
