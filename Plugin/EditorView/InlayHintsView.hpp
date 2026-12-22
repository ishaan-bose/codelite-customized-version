#pragma once

#include "LSP/basic_types.h"
#include "codelite_exports.h"

#include <vector>
#include <wx/stc/stc.h>

/// Shows the inlay hints of the language server (parameter names and deduced types) at the end of the lines
namespace InlayHintsView
{
WXDLLIMPEXP_SDK bool IsEnabled();
WXDLLIMPEXP_SDK void SetEnabled(bool b);

/// Replace the hints of the editor
WXDLLIMPEXP_SDK void Show(wxStyledTextCtrl* ctrl, const std::vector<LSP::InlayHint>& hints);
WXDLLIMPEXP_SDK void Clear(wxStyledTextCtrl* ctrl);

/// Draw the last hints again: another feature used the end of the lines, or the theme was changed
WXDLLIMPEXP_SDK void Redraw(wxStyledTextCtrl* ctrl);
} // namespace InlayHintsView
