#pragma once

#include "SourceScan.hpp"
#include "codelite_exports.h"
#include "ieditor.h"

#include <wx/stc/stc.h>

/// Shows the values of the variables at the end of the source lines, while the debugger is stopped. Used by all the
/// debuggers. Also keeps the two debugger settings of the "Run Configurations" dialog
namespace InlineValuesView
{
WXDLLIMPEXP_SDK bool IsEnabled();
WXDLLIMPEXP_SDK void SetEnabled(bool b);

WXDLLIMPEXP_SDK bool IsStepMyCodeOnly();
WXDLLIMPEXP_SDK void SetStepMyCodeOnly(bool b);

/// Show the values. `stop_line` is 0 based. Does nothing when the feature is disabled
WXDLLIMPEXP_SDK void Show(IEditor* editor, int stop_line, const SourceScan::Variables_t& variables);

/// Remove the values from an editor
WXDLLIMPEXP_SDK void Clear(wxStyledTextCtrl* ctrl);
} // namespace InlineValuesView
