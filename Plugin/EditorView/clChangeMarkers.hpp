#pragma once

#include "Diff/clLineDiff.hpp"
#include "codelite_exports.h"

#include <string_view>
#include <vector>
#include <wx/stc/stc.h>

/// The strip in the margin of the editor that shows which lines were added, modified or deleted
namespace clChangeMarkers
{
/// Prepare the margin `margin` of `ctrl`, with colours for the current theme. A width of 0 hides it.
/// The other margins must not show the markers `mmt_all_git`
WXDLLIMPEXP_SDK void SetupMargin(wxStyledTextCtrl* ctrl, int margin, int width);

/// Show `hunks` in the margin. It replaces the previous markers
WXDLLIMPEXP_SDK void Show(wxStyledTextCtrl* ctrl, const std::vector<LineDiff::Hunk>& hunks);

/// Remove all the markers
WXDLLIMPEXP_SDK void Clear(wxStyledTextCtrl* ctrl);

/// Replace the lines of `hunk` with the lines of the base text. It is a single undo action
WXDLLIMPEXP_SDK void
Revert(wxStyledTextCtrl* ctrl, const LineDiff::Hunk& hunk, const std::vector<std::string_view>& base_lines);
} // namespace clChangeMarkers
