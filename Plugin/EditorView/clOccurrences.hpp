#pragma once

#include "codelite_exports.h"

#include <optional>
#include <wx/stc/stc.h>

/// "Add Next Occurrence" and "Select All Occurrences": several selections with the same text
namespace clOccurrences
{
/// More selections make the editor very slow
constexpr int kMaxSelections = 10000;

/// Select the word at the caret. Returns false if there is no word
WXDLLIMPEXP_SDK bool SelectWord(wxStyledTextCtrl* ctrl);

/// Select the next text that is the same as the last selection, and keep the others. After the end of the file it
/// goes on from the start. Returns the position, or nothing when everything is already selected
/// @param flags wxSTC_FIND_MATCHCASE and wxSTC_FIND_WHOLEWORD. The text is never used as a pattern
WXDLLIMPEXP_SDK std::optional<int> AddNext(wxStyledTextCtrl* ctrl, int flags);

/// Select all the texts that are the same as the selection. Returns their number, up to kMaxSelections
WXDLLIMPEXP_SDK int SelectAll(wxStyledTextCtrl* ctrl, int flags);
} // namespace clOccurrences
