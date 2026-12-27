#pragma once

#include <wx/window.h>

/// The coloured tag in the "Add Library" windows, which tells how much is downloaded. The names and the limits are the
/// same for all languages
namespace clSizeTag
{
/// `mb`: everything that is still missing on this computer. `is_unknown`: there are parts without a known size
wxWindow* Create(wxWindow* parent, double mb, bool is_unknown);
} // namespace clSizeTag
