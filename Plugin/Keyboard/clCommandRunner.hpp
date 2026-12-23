#pragma once

#include "clKeyboardManager.h"
#include "codelite_exports.h"

#include <optional>
#include <wx/event.h>
#include <wx/eventfilter.h>
#include <wx/string.h>

/// Run a command of the main window (an entry of the menus) from another place than the menus: a key, the Command
/// Palette, the terminal. The menus do these checks themselves
namespace clCommandRunner
{
struct State {
    bool enabled = true;
    std::optional<bool> checked; // only for commands that can be switched on and off
};

/// Ask the owner of the command, in the same way as a menu does before it opens
WXDLLIMPEXP_SDK State GetState(int command_id);

/// Run the command. When it is not enabled, tell the user in the status bar and return false
/// @param checked the state of a command that can be switched on and off, if its owner does not tell it
WXDLLIMPEXP_SDK bool Run(int command_id, std::optional<bool> checked = std::nullopt);

/// Tell the user in the status bar why the command does nothing
WXDLLIMPEXP_SDK void ShowNotAvailable(int command_id);

/// Does the command use the caret, or the text, of the active editor?
WXDLLIMPEXP_SDK bool IsActiveEditorCommand(int command_id);

/// Does the command change the text or the selection of the active editor? This does not include undo, copy, paste and
/// "select all", which work in every text box
WXDLLIMPEXP_SDK bool IsEditCommand(int command_id);

/// Is the keyboard in a text box, a list or a tree that is not the active editor?
WXDLLIMPEXP_SDK bool IsFocusOutsideEditor();

/// Can this shortcut be used without a problem while the user types? "S" or "Shift-Enter" can not
WXDLLIMPEXP_SDK bool IsUsableShortcut(const clKeyboardShortcut& shortcut);

/// Watches the shortcuts of the main window. wxWidgets (GTK) sends their commands without any check, so a disabled
/// command runs, a command for the editor changes the code while the user types in a search box, and a command that
/// switches something on and off does not know its state
class ShortcutFilter : public wxEventFilter
{
public:
    ShortcutFilter();
    ~ShortcutFilter() override;

    int FilterEvent(wxEvent& event) override;

private:
    int OnShortcut(wxCommandEvent& event);

    std::optional<wxKeyEvent> m_key; // the last key that was pressed
    int m_ignoredCommand = 0;        // the command of this key, if it is not for the control that has the focus
};
} // namespace clCommandRunner
