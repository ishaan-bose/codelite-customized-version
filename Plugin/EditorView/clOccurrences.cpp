#include "clOccurrences.hpp"

#include <utility>

namespace
{
constexpr int kAllowedFlags = wxSTC_FIND_MATCHCASE | wxSTC_FIND_WHOLEWORD;

struct Match {
    int start = wxNOT_FOUND;
    int end = wxNOT_FOUND;
    bool IsOk() const { return start != wxNOT_FOUND && end > start; }
};

/// The positions are bytes, so the length of `text` can not be used
Match Find(wxStyledTextCtrl* ctrl, int from, int to, const wxString& text, int flags)
{
    Match match;
    if (from < to) {
        match.start = ctrl->FindText(from, to, text, flags & kAllowedFlags, &match.end);
    }
    return match;
}

bool IsSelected(wxStyledTextCtrl* ctrl, const Match& match)
{
    for (int i = 0; i < ctrl->GetSelections(); ++i) {
        if (match.start < ctrl->GetSelectionNEnd(i) && match.end > ctrl->GetSelectionNStart(i)) {
            return true;
        }
    }
    return false;
}
} // namespace

bool clOccurrences::SelectWord(wxStyledTextCtrl* ctrl)
{
    const int caret = ctrl->GetCurrentPos();
    const int start = ctrl->WordStartPosition(caret, true);
    const int end = ctrl->WordEndPosition(caret, true);
    if (start >= end) {
        return false;
    }
    ctrl->ClearSelections();
    ctrl->SetSelection(start, end);
    return true;
}

std::optional<int> clOccurrences::AddNext(wxStyledTextCtrl* ctrl, int flags)
{
    const int last = ctrl->GetSelections() - 1;
    if (last + 1 >= kMaxSelections) {
        return std::nullopt;
    }
    const int start = ctrl->GetSelectionNStart(last);
    const int end = ctrl->GetSelectionNEnd(last);
    const wxString text = ctrl->GetTextRange(start, end);
    if (text.empty()) {
        return std::nullopt;
    }

    // First to the end of the file, then from the start
    for (const auto& [from, to] : {std::pair{end, ctrl->GetLength()}, std::pair{0, start}}) {
        for (Match match = Find(ctrl, from, to, text, flags); match.IsOk();
             match = Find(ctrl, match.end, to, text, flags)) {
            if (!IsSelected(ctrl, match)) {
                ctrl->AddSelection(match.end, match.start);
                return match.start;
            }
        }
    }
    return std::nullopt;
}

int clOccurrences::SelectAll(wxStyledTextCtrl* ctrl, int flags)
{
    const wxString text = ctrl->GetTextRange(ctrl->GetSelectionStart(), ctrl->GetSelectionEnd());
    if (text.empty()) {
        return 0;
    }
    int count = 0;
    const int length = ctrl->GetLength();
    for (Match match = Find(ctrl, 0, length, text, flags); match.IsOk() && count < kMaxSelections;
         match = Find(ctrl, match.end, length, text, flags)) {
        if (count == 0) {
            // SetSelection() changes only the main selection
            ctrl->ClearSelections();
            ctrl->SetSelection(match.start, match.end);
        } else {
            ctrl->AddSelection(match.end, match.start);
        }
        ++count;
    }
    if (count > 0) {
        ctrl->SetMainSelection(0);
    }
    return count;
}
