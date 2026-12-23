#pragma once

#include "codelite_exports.h"

#include <wx/menuitem.h>

/// GTK writes the shortcuts of the menus in its own way: "Shift+Ctrl+P" and "Ctrl+Backslash", and it can not show a
/// two-step shortcut at all. Draw the text in the shortcut column ourselves.
///
/// The key itself still works through wxWidgets: this changes only what the user sees.
namespace clMenuShortcutText
{
/// True if this platform needs Set()
constexpr bool IsUsed()
{
#ifdef __WXGTK3__
    return true;
#else
    return false;
#endif
}

/// Show `text` in the shortcut column of `item`. Call it again after each SetItemLabel(). Empty: show nothing
WXDLLIMPEXP_SDK void Set(wxMenuItem* item, const wxString& text);
} // namespace clMenuShortcutText
