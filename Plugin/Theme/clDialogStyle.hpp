#pragma once

#include "codelite_exports.h"

class wxDialog;

/// Gives all the dialogs of the program the same shape, each time that one is opened: the order of the main buttons,
/// the spacing, the alignment of the labels, the Esc key, and the size and position. The colours come from clTheme.
///
/// Give the borders of the sizers of a dialog without the zoom: `Border(wxALL, 16)` and not clTheme::Scale(16). The
/// zoom is added here, so it would be used two times.
///
/// A dialog that needs something else can be changed after it is opened (wxEVT_INIT_DIALOG is sent first)
class WXDLLIMPEXP_SDK clDialogStyle
{
public:
    /// Call this once, when the program starts
    static void Initialise();

    /// Do it now. Called for each dialog that is opened
    static void Apply(wxDialog* dialog);

    /// The zoom or the font changed: the open dialogs need more or less space
    static void UpdateSizes();
};
