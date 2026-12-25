#include "clCommandRunner.hpp"

#include "Notebook.h"
#include "clTreeCtrl.h"
#include "event_notifier.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"

#include <algorithm>
#include <set>
#include <wx/dataview.h>
#include <wx/listbox.h>
#include <wx/listctrl.h>
#include <wx/stc/stc.h>
#include <wx/textentry.h>
#include <wx/thread.h>
#include <wx/treectrl.h>
#include <wx/xrc/xmlres.h>

namespace clCommandRunner
{
namespace
{
/// These belong to the control that has the focus, and it knows best if they are possible
bool IsClipboardCommand(int command_id)
{
    static const std::set<int> commands = {
        wxID_UNDO, wxID_REDO, wxID_CUT, wxID_COPY, wxID_PASTE, wxID_SELECTALL, wxID_DELETE};
    return commands.count(command_id);
}

std::optional<MenuItemData> FindCommand(int command_id)
{
    MenuItemDataMap_t commands;
    clKeyboardManager::Get()->GetAllAccelerators(commands);
    for (const auto& [resource_id, item] : commands) {
        if (wxXmlResource::GetXRCID(resource_id) == command_id) {
            return item;
        }
    }
    return std::nullopt;
}

/// Must the command not run in this state?
bool IsBlocked(int command_id, const State& state)
{
    if (state.enabled || IsClipboardCommand(command_id)) {
        return false;
    }
    // Ctrl+S is often pressed when there is nothing to save: this needs no message
    static const std::set<int> harmless = {XRCID("save_file"), XRCID("save_all")};
    if (harmless.count(command_id)) {
        return false;
    }
    // A tab that is not an editor (a comparison, a picture, ...) can have its own meaning for the command, but the
    // menu only knows the editors
    const auto book = clGetManager()->GetMainNotebook();
    return clGetManager()->GetActiveEditor() || !book || !book->GetCurrentPage();
}

/// Like a click in the menu: some plugins handle their commands in their own menu, and not in the main window
void Send(wxCommandEvent& event)
{
    wxFrame* frame = EventNotifier::Get()->TopFrame();
    if (!frame || frame->GetEventHandler()->ProcessEvent(event)) {
        return;
    }
    wxMenu* menu = nullptr;
    wxMenuBar* menu_bar = clGetManager()->GetMenuBar();
    if (!menu_bar || !menu_bar->FindItem(event.GetId(), &menu)) {
        return;
    }
    while (menu && !menu->ProcessEventLocally(event)) {
        menu = menu->GetParent();
    }
}

/// The commands in these menus change the code, or start from the caret
bool IsInEditMenu(const MenuItemData& command)
{
    static const std::set<wxString> menus = {
        _("Edit"), _("Code"), _("Code | Refactor and Generate"), _("Source Code Formatter")};
    return menus.count(command.parentMenu);
}
} // namespace

State GetState(int command_id)
{
    State state;
    wxFrame* frame = EventNotifier::Get()->TopFrame();
    if (!frame) {
        return state;
    }
    wxUpdateUIEvent event{command_id};
    event.SetEventObject(frame);
    frame->GetEventHandler()->ProcessEvent(event);
    if (event.GetSetEnabled()) {
        state.enabled = event.GetEnabled();
    }

    wxMenuBar* menu_bar = clGetManager()->GetMenuBar();
    const wxMenuItem* item = menu_bar ? menu_bar->FindItem(command_id) : nullptr;
    if (item ? item->GetKind() == wxITEM_CHECK : event.GetSetChecked()) {
        // The menu itself is updated only when it opens
        state.checked = event.GetSetChecked() ? event.GetChecked() : item->IsChecked();
    }
    return state;
}

bool Run(int command_id, std::optional<bool> checked)
{
    wxFrame* frame = EventNotifier::Get()->TopFrame();
    if (!frame) {
        return false;
    }
    const State state = GetState(command_id);
    if (IsBlocked(command_id, state)) {
        ShowNotAvailable(command_id);
        return false;
    }
    wxCommandEvent event{wxEVT_MENU, command_id};
    event.SetEventObject(frame);
    if (const auto is_on = state.checked.has_value() ? state.checked : checked; is_on.has_value()) {
        event.SetInt(*is_on ? 0 : 1);
    }
    frame->CallAfter([event]() mutable { Send(event); });
    return true;
}

void ShowNotAvailable(int command_id)
{
    wxString name;
    if (const auto command = FindCommand(command_id)) {
        name = command->action;
        name.EndsWith("...", &name);
    }
    wxString message;
    if (command_id == XRCID("find_resource") || command_id == XRCID("find_workspace_symbol")) {
        message = wxString::Format(_("\"%s\" needs a workspace. Open one first"), name);
    } else if (name.empty()) {
        message = _("This command is not available now");
    } else {
        message = wxString::Format(_("\"%s\" is not available now"), name);
    }
    clGetManager()->SetStatusMessage(message, 5);
}

bool IsActiveEditorCommand(int command_id)
{
    static const std::set<wxString> menus = {_("Go | Bookmarks"), _("Go | C++")};
    static const std::set<wxString> commands = {"ID_QUICK_ADD_NEXT",
                                                "ID_QUICK_FIND_ALL",
                                                "call_hierarchy",
                                                "find_next_at_caret",
                                                "find_previous_at_caret",
                                                "git_revert_change",
                                                "goto_linenumber",
                                                "id_replace",
                                                "insert_breakpoint",
                                                "insert_logpoint",
                                                "local_history",
                                                "peek_definition",
                                                "peek_references"};
    const auto command = FindCommand(command_id);
    return command &&
           (IsInEditMenu(*command) || menus.count(command->parentMenu) || commands.count(command->resourceID));
}

bool IsEditCommand(int command_id)
{
    if (IsClipboardCommand(command_id)) {
        return false;
    }
    static const std::set<wxString> commands = {"ID_QUICK_ADD_NEXT", "ID_QUICK_FIND_ALL", "git_revert_change"};
    // These are in the "Edit" menu, but they are only about the name of the file
    static const std::set<wxString> file_commands = {
        "copy_file_relative_path_to_workspace", "copy_full_path_file_name", "copy_file_path", "copy_file_name_only"};
    const auto command = FindCommand(command_id);
    return command && !file_commands.count(command->resourceID) &&
           (IsInEditMenu(*command) || commands.count(command->resourceID));
}

bool IsFocusOutsideEditor()
{
    const wxWindow* focus = wxWindow::FindFocus();
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (!focus || (editor && (focus == editor->GetCtrl() || IsChildOf(focus, editor->GetCtrl())))) {
        return false;
    }
    // The focus can be in a part of the control
    for (const wxWindow* win = focus; win && !win->IsTopLevel(); win = win->GetParent()) {
        if (dynamic_cast<const wxTextEntry*>(win) || dynamic_cast<const wxStyledTextCtrl*>(win) ||
            dynamic_cast<const clTreeCtrl*>(win) || dynamic_cast<const wxDataViewCtrl*>(win) ||
            dynamic_cast<const wxTreeCtrl*>(win) || dynamic_cast<const wxListCtrl*>(win) ||
            dynamic_cast<const wxListBox*>(win)) {
            return true;
        }
    }
    return false;
}

bool IsUsableShortcut(const clKeyboardShortcut& shortcut)
{
    const clKeyboardShortcut first_step = shortcut.GetFirstStep();
    if (!first_step.IsOk() || first_step.GetControl() != WXK_NONE || first_step.GetAlt()) {
        return true;
    }
    const wxString& key = first_step.GetKeyCode();
    static const std::set<wxString> typing_keys = {"SPACE",
                                                   "TAB",
                                                   "ENTER",
                                                   "RETURN",
                                                   "BACK",
                                                   "ESC",
                                                   "ESCAPE",
                                                   "LEFT",
                                                   "RIGHT",
                                                   "UP",
                                                   "DOWN",
                                                   "HOME",
                                                   "END",
                                                   "PGUP",
                                                   "PAGEUP",
                                                   "PGDN",
                                                   "PAGEDOWN"};
    static const std::set<wxString> edit_keys = {"DEL", "DELETE", "INS", "INSERT"};
    // Shift+Delete and Shift+Insert are old shortcuts for cut and paste
    return key.length() > 1 && !typing_keys.count(key) && (first_step.GetShift() || !edit_keys.count(key));
}

//--------------------------------------------------------------------------------------------------------------------
// ShortcutFilter
//--------------------------------------------------------------------------------------------------------------------

ShortcutFilter::ShortcutFilter() { wxEvtHandler::AddFilter(this); }
ShortcutFilter::~ShortcutFilter() { wxEvtHandler::RemoveFilter(this); }

int ShortcutFilter::FilterEvent(wxEvent& event)
{
    const wxEventType type = event.GetEventType();
    if (type == wxEVT_LEFT_DOWN || type == wxEVT_RIGHT_DOWN || type == wxEVT_MIDDLE_DOWN || type == wxEVT_SET_FOCUS ||
        type == wxEVT_KILL_FOCUS || type == wxEVT_MENU_OPEN || type == wxEVT_ACTIVATE) {
        // After Ctrl+K the user did something else: the next letter is not the second step
        if (wxThread::IsMain()) {
            clKeyboardManager::Get()->CancelPendingStep();
            m_ignoredCommand = 0;
        }
        return Event_Skip;
    }
    if (type != wxEVT_CHAR_HOOK && type != wxEVT_KEY_DOWN && type != wxEVT_MENU) {
        return Event_Skip;
    }
    if (!wxThread::IsMain()) {
        return Event_Skip;
    }

    if (type == wxEVT_CHAR_HOOK) {
        // The command of a shortcut comes directly after this event
        m_key = static_cast<wxKeyEvent&>(event);
        m_ignoredCommand = 0;
    } else if (type == wxEVT_KEY_DOWN) {
        // The key had no command
        m_key.reset();
    } else if (m_ignoredCommand != 0 && event.GetId() == m_ignoredCommand && event.GetEventObject()) {
        // GTK tries the shortcuts of the menu bar too, after the control got the key
        m_ignoredCommand = 0;
        return Event_Processed;
    } else if (m_key && !event.GetEventObject()) {
        return OnShortcut(static_cast<wxCommandEvent&>(event));
    }
    return Event_Skip;
}

int ShortcutFilter::OnShortcut(wxCommandEvent& event)
{
    const int command_id = event.GetId();
    const auto shortcuts = clKeyboardManager::Get()->GetShortcutsForCommand(command_id);
    const bool is_pressed =
        std::ranges::any_of(shortcuts, [this](const auto& shortcut) { return shortcut.IsPressed(*m_key); });
    if (!is_pressed || IsClipboardCommand(command_id)) {
        return Event_Skip;
    }
    m_key.reset();

    if (IsEditCommand(command_id) && IsFocusOutsideEditor()) {
        // Not for the editor: the text box, the list or the terminal gets the key
        m_ignoredCommand = command_id;
        return Event_Ignore;
    }
    const State state = GetState(command_id);
    if (IsBlocked(command_id, state)) {
        ShowNotAvailable(command_id);
        return Event_Processed;
    }
    if (state.checked.has_value()) {
        event.SetInt(*state.checked ? 0 : 1);
    }
    return Event_Skip;
}
} // namespace clCommandRunner
