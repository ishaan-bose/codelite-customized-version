#include "clKeyboardManager.h"

#include "WindowUtils.hpp"
#include "clKeyboardBindingConfig.h"
#include "cl_standard_paths.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"
#include "macros.h"
#include "newkeyshortcutdlg.h"
#include "wxCustomControls.hpp"

#include <algorithm>
#include <memory>
#include <wx/app.h>
#include <wx/log.h>
#include <wx/menu.h>
#include <wx/tokenzr.h>
#include <wx/xrc/xmlres.h>

wxDEFINE_EVENT(wxEVT_KEYBOARD_ACCEL_INIT_DONE, clCommandEvent);
wxDEFINE_EVENT(wxEVT_KEYBOARD_SHORTCUTS_UPDATED, clCommandEvent);

clKeyboardManager::clKeyboardManager()
{
    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &clKeyboardManager::OnStartupCompleted, this);

    // A-Z
    for (size_t i = 65; i < 91; ++i) {
        char asciiCode = (char)i;
        m_keyCodes.insert(wxString() << asciiCode);
    }

    // 0-9
    for (size_t i = 48; i < 58; ++i) {
        char asciiCode = (char)i;
        m_keyCodes.insert(wxString() << asciiCode);
    }

    // Special chars
    m_keyCodes.insert("`");
    m_keyCodes.insert("-");
    m_keyCodes.insert("*");
    m_keyCodes.insert("=");
    m_keyCodes.insert("BACK");
    m_keyCodes.insert("TAB");
    m_keyCodes.insert("[");
    m_keyCodes.insert("]");
    m_keyCodes.insert("ENTER");
    m_keyCodes.insert("CAPITAL");
    m_keyCodes.insert("SCROLL_LOCK");
    m_keyCodes.insert("PAUSE");
    m_keyCodes.insert(";");
    m_keyCodes.insert("'");
    m_keyCodes.insert("\\");
    m_keyCodes.insert(",");
    m_keyCodes.insert(".");
    m_keyCodes.insert("/");
    m_keyCodes.insert("SPACE");
    m_keyCodes.insert("INS");
    m_keyCodes.insert("HOME");
    m_keyCodes.insert("PGUP");
    m_keyCodes.insert("PGDN");
    m_keyCodes.insert("DEL");
    m_keyCodes.insert("END");
    m_keyCodes.insert("UP");
    m_keyCodes.insert("DOWN");
    m_keyCodes.insert("RIGHT");
    m_keyCodes.insert("LEFT");
    m_keyCodes.insert("F1");
    m_keyCodes.insert("F2");
    m_keyCodes.insert("F3");
    m_keyCodes.insert("F4");
    m_keyCodes.insert("F5");
    m_keyCodes.insert("F6");
    m_keyCodes.insert("F7");
    m_keyCodes.insert("F8");
    m_keyCodes.insert("F9");
    m_keyCodes.insert("F10");
    m_keyCodes.insert("F11");
    m_keyCodes.insert("F12");

    // There can be the following options:
    // Ctrl-Alt-Shift
    // Ctrl-Alt
    // Ctrl-Shift
    // Ctrl
    // Alt-Shift
    // Alt
    // Shift
    for (const wxString& keyCode : m_keyCodes) {
        m_allShortcuts.insert("Ctrl-Alt-Shift-" + keyCode);
        m_allShortcuts.insert("Ctrl-Alt-" + keyCode);
        m_allShortcuts.insert("Ctrl-Shift-" + keyCode);
        m_allShortcuts.insert("Ctrl-" + keyCode);
        m_allShortcuts.insert("Alt-Shift-" + keyCode);
        m_allShortcuts.insert("Alt-" + keyCode);
        m_allShortcuts.insert("Shift-" + keyCode);
    }
}

clKeyboardManager::~clKeyboardManager()
{
    Save();
    EventNotifier::Get()->Unbind(wxEVT_INIT_DONE, &clKeyboardManager::OnStartupCompleted, this);
}

static clKeyboardManager* m_mgr = nullptr;
clKeyboardManager* clKeyboardManager::Get()
{
    if (nullptr == m_mgr) {
        m_mgr = new clKeyboardManager();
    }
    return m_mgr;
}

void clKeyboardManager::Release()
{
    delete m_mgr;
    m_mgr = nullptr;
}

void clKeyboardManager::DoGetFrames(wxFrame* parent, clKeyboardManager::FrameList_t& frames)
{
    frames.push_back(parent);
    for (auto* child : parent->GetChildren()) {
        wxFrame* frameChild = dynamic_cast<wxFrame*>(child);
        if (frameChild) {
            if (std::find(frames.begin(), frames.end(), frameChild) == frames.end()) {
                frames.push_back(frameChild);
                DoGetFrames(frameChild, frames);
            }
        }
    }
}

#ifdef __WXMAC__
namespace
{
/// wxWidgets ignores accelerators whose key is a non-ASCII character (e.g. "RawCtrl-§"), so the menu item
/// gets no shortcut. Set the native key equivalent directly. `item`'s label must be final
void ApplyMacKeyEquivalent(wxMenuItem* item)
{
    if (!item->GetItemLabel().Contains("\t")) {
        return;
    }

    clKeyboardShortcut shortcut{item->GetItemLabel().AfterFirst('\t')};
    if (!shortcut.IsOk() || shortcut.GetAlt() || shortcut.GetShift() || shortcut.GetKeyCode().length() != 1 ||
        shortcut.GetKeyCode()[0].GetValue() < 128) {
        return;
    }
    SetMacMenuKeyEquivalent(
        item, static_cast<wchar_t>(shortcut.GetKeyCode()[0].GetValue()), shortcut.GetControl() == WXK_RAW_CONTROL);
}
} // namespace
#endif

void clKeyboardManager::DoUpdateMenu(wxMenu* menu, MenuItemDataIntMap_t& accels, std::vector<wxAcceleratorEntry>& table)
{
    wxMenuItemList items = menu->GetMenuItems();
    for (wxMenuItem* item : items) {
        if (item->GetSubMenu()) {
            DoUpdateMenu(item->GetSubMenu(), accels, table);
            continue;
        }

        MenuItemDataIntMap_t::iterator where = accels.find(item->GetId());
        if (where != accels.end()) {
            wxString itemText = item->GetItemLabel();
            // remove the old shortcut
            itemText = itemText.BeforeFirst('\t');
            itemText << "\t" << where->second.accel.ToString();

            // Replace the item text (mnemonics + accel + label)
            item->SetItemLabel(itemText);

            // remove the matches entry from the accels map
            accels.erase(where);
        }
#ifdef __WXMAC__
        ApplyMacKeyEquivalent(item);
#endif

        wxAcceleratorEntry* a = wxAcceleratorEntry::Create(item->GetItemLabel());
        if (a) {
            a->Set(a->GetFlags(), a->GetKeyCode(), item->GetId());
            table.push_back(*a);
            wxDELETE(a);
        }
    }
}

void clKeyboardManager::DoUpdateFrame(wxFrame* frame, MenuItemDataIntMap_t& accels)
{
    std::vector<wxAcceleratorEntry> table;

    // Update menus. If a match is found remove it from the 'accel' table
    auto menuBar = clGetManager()->GetMenuBar();
    if (!menuBar) {
        clDEBUG() << "No menu bar found!" << clEndl;
        return;
    }

    for (size_t i = 0; i < menuBar->GetMenuCount(); ++i) {
        wxMenu* menu = menuBar->GetMenu(i);
        LOG_IF_TRACE { clDEBUG1() << "clKeyboardManager: updating menu" << menuBar->GetMenuLabel(i) << clEndl; }
        DoUpdateMenu(menu, accels, table);
    }

    if (!table.empty() || !accels.empty()) {
        // append the globals
        clDEBUG() << "clKeyboardManager: appending global entries" << clEndl;
        for (const auto& [_, d] : accels) {
            wxString dummyText;
            dummyText << d.action << "\t" << d.accel.ToString();
            wxAcceleratorEntry* entry = wxAcceleratorEntry::Create(dummyText);
            if (entry) {
                entry->Set(entry->GetFlags(), entry->GetKeyCode(), wxXmlResource::GetXRCID(d.resourceID));
                table.push_back(*entry);
                wxDELETE(entry);
            }
        }

        wxAcceleratorTable acceleTable(table.size(), table.data());
        frame->SetAcceleratorTable(acceleTable);
    }
}

void clKeyboardManager::Save()
{
    clKeyboardBindingConfig config;
    config.SetBindings(m_accelTable).Save();
}

void clKeyboardManager::Initialize()
{
    m_accelTable.clear();
    clDEBUG() << "Keyboard manager: Initializing keyboard manager" << endl;
    // Load old format
    clKeyboardBindingConfig config;
    if (config.Exists()) {
        config.Load();
        m_accelTable = config.GetBindings();
    }

    // Load the default settings and add any new entries
    for (const MenuItemDataMap_t::value_type& vt : m_defaultAccelTable) {
        MenuItemDataMap_t::iterator iter = m_accelTable.find(vt.first);
        if (iter == m_accelTable.end()) {
            // Add new entry
            MenuItemData mid = vt.second;
            if (Exists(mid.accel)) {
                // This shortcut is already in use, disable it
                mid.accel.Clear();
            }
            m_accelTable.emplace(mid.resourceID, mid);
        } else {
            // Update the description to reflect localization changes
            iter->second.parentMenu = vt.second.parentMenu;
            iter->second.action = vt.second.action;
        }
    }

    // Store the correct configuration
    config.SetBindings(m_accelTable).Save();

    // And apply the changes
    Update();

    m_initialized = true;
}

void clKeyboardManager::GetAllAccelerators(MenuItemDataMap_t& accels) const { accels = m_accelTable; }

void clKeyboardManager::SetAccelerators(const MenuItemDataMap_t& accels)
{
    m_accelTable = accels;

    Update();
    Save();
}

void clKeyboardManager::Update()
{
    // Since we keep the accelerators with their original resource ID in the form of string
    // we need to convert the map into a different integer with integer as the resource ID
    MenuItemDataIntMap_t intAccels;
    DoConvertToIntMap(m_accelTable, intAccels);

    auto frame = dynamic_cast<wxFrame*>(wxTheApp->GetTopWindow());
    CHECK_PTR_RET(frame);

    // update only the requested frame
    DoUpdateFrame(frame, intAccels);

    clCommandEvent event(wxEVT_KEYBOARD_SHORTCUTS_UPDATED);
    EventNotifier::Get()->AddPendingEvent(event);
}

int clKeyboardManager::PopupNewKeyboardShortcutDlg(wxWindow* parent, MenuItemData& menuItemData)
{
    NewKeyShortcutDlg dlg(parent, menuItemData);
    if (dlg.ShowModal() == wxID_OK) {
        menuItemData.accel = dlg.GetAccel();
        return wxID_OK;
    }
    return wxID_CANCEL;
}

bool clKeyboardManager::Exists(const clKeyboardShortcut& accel) const
{
    if (!accel.IsOk()) {
        return false;
    }

    for (const auto& [_, menuItem] : m_accelTable) {
        if (menuItem.accel == accel) {
            return true;
        }
    }
    return false;
}

void clKeyboardManager::AddAccelerator(const wxString& resourceID,
                                       const wxString& parentMenu,
                                       const wxString& action,
                                       const clKeyboardShortcut& accel)
{
    wxASSERT_MSG(m_defaultAccelTable.count(resourceID) == 0, "An accelerator with this resourceID already exists");

    MenuItemData mid;
    mid.resourceID = resourceID;
    mid.parentMenu = parentMenu;
    mid.action = action;
    mid.accel = accel;

    // Is the keyboard manager already initialized?
    // (this may indicate that the accelerator was dynamically generated from e.g. the SnipWiz plugin)
    if (m_initialized) {
        // We assume this accelerator as a 'non-persistent' accelerator,
        // which will be gone when the user restores default accelerators
        if (Exists(mid.accel)) {
            mid.accel.Clear();
        }
        m_accelTable[mid.resourceID] = mid;
    } else {
        // Otherwise, make it a persistent accelerator
        m_defaultAccelTable.emplace(mid.resourceID, mid);
    }
}

void clKeyboardManager::AddAccelerator(const wxString& parentMenu, const std::vector<AddAccelData>& table)
{
    for (const AddAccelData& data : table) {
        AddAccelerator(data.m_resourceID, parentMenu, data.m_action, data.m_accel);
    }
}

void clKeyboardManager::RestoreDefaults()
{
    // Decide which file we want to load, take the user settings file first
    wxFileName fnOldSettings(clStandardPaths::Get().GetUserDataDir(), "accelerators.conf");
    fnOldSettings.AppendDir("config");

    wxFileName fnNewSettings(clStandardPaths::Get().GetUserDataDir(), "keybindings.conf");
    fnNewSettings.AppendDir("config");

    wxLogNull nl;
    if (fnOldSettings.Exists()) {
        clRemoveFile(fnOldSettings.GetFullPath());
    }

    if (fnNewSettings.Exists()) {
        clRemoveFile(fnNewSettings.GetFullPath());
    }

    m_initialized = false;

    // Call initialize again
    Initialize();
}

namespace
{
/// A keymap preset: command resource ID -> shortcut. An empty shortcut removes the command's shortcut.
/// Key chords (for example: "Ctrl+K Ctrl+C") are not supported, so commands that use one are left out
using KeymapPreset_t = std::vector<std::pair<wxString, wxString>>;

const std::vector<std::pair<wxString, KeymapPreset_t>>& GetKeymapPresetTable()
{
    static const std::vector<std::pair<wxString, KeymapPreset_t>> presets = {
        {"CodeLite", {}},
        {"VS Code",
         {
             // Navigation
             {"goto_definition", "F12"},
             {"lsp_find_references", "Shift-F12"},
             {"lsp_rename_symbol", "F2"},
             {"lsp_code_actions", "Ctrl-."},
             {"find_resource", "Ctrl-P"},
             {"ID_GOTO_ANYTHING", "Ctrl-Shift-P"},
             {"find_symbol", "Ctrl-Shift-O"},
             {"goto_linenumber", "Ctrl-G"},
             {"swap_files", "Alt-O"},
             {"id_backward", "Alt-LEFT"},
             {"id_forward", "Alt-RIGHT"},
             {"next_tab", "Ctrl-PGDN"},
             {"prev_tab", "Ctrl-PGUP"},
             // Editing
             {"ID_QUICK_ADD_NEXT", "Ctrl-D"},
             {"ID_QUICK_FIND_ALL", "Ctrl-Shift-L"},
             {"selection_to_multi_caret", "Alt-Shift-I"},
             {"wxID_DUPLICATE", "Ctrl-Alt-Shift-DOWN"},
             {"delete_line", "Ctrl-Shift-K"},
             {"move_line_up", "Alt-UP"},
             {"move_line_down", "Alt-DOWN"},
             {"comment_line", "Ctrl-/"},
             {"comment_selection", "Ctrl-Shift-A"},
             {"match_brace", "Ctrl-Shift-\\"},
             {"toggle_fold", "Ctrl-Shift-["},
             {"transpose_lines", ""},
             {"wxID_REDO", "Ctrl-Shift-Z"},
             {"format_source", "Ctrl-Shift-I"},
             {"toggle_bookmark", "Ctrl-Alt-K"},
             // Search
             {"id_find", "Ctrl-F"},
             {"id_replace", "Ctrl-H"},
             {"find_in_files", "Ctrl-Shift-F"},
             // Views
             {"workspace_pane", "Ctrl-B"},
             {"output_pane", "Ctrl-J"},
             {"show_terminal_pane", "Ctrl-`"},
             {"wxID_PREFERENCES", "Ctrl-,"},
             {"wxID_EXIT", "Ctrl-Q"},
             // Build, run and debug
             {"build_workspace", "Ctrl-Shift-B"},
             {"execute_no_debug", "Ctrl-F5"},
             {"start_debugger", "F5"},
             {"stop_debugger", "Shift-F5"},
             {"restart_debugger", "Ctrl-Shift-F5"},
             {"insert_breakpoint", "F9"},
             {"dbg_next", "F10"},
             {"dbg_stepin", "F11"},
             {"dbg_stepout", "Shift-F11"},
         }},
        {"Visual Studio",
         {
             // Navigation
             {"goto_definition", "F12"},
             {"lsp_find_references", "Shift-F12"},
             {"lsp_rename_symbol", "F2"},
             {"lsp_code_actions", "Ctrl-."},
             {"find_resource", "Ctrl-T"},
             {"ID_GOTO_ANYTHING", "Ctrl-Q"},
             {"find_symbol", "Alt-\\"},
             {"goto_linenumber", "Ctrl-G"},
             {"swap_files", "Alt-O"},
             {"id_backward", "Alt-LEFT"},
             {"id_forward", "Alt-RIGHT"},
             {"next_tab", "Ctrl-Alt-PGDN"},
             {"prev_tab", "Ctrl-Alt-PGUP"},
             // Editing
             {"ID_QUICK_ADD_NEXT", "Alt-Shift-."},
             {"ID_QUICK_FIND_ALL", "Alt-Shift-;"},
             {"wxID_DUPLICATE", "Ctrl-D"},
             {"delete_line", "Ctrl-Shift-L"},
             {"move_line_up", "Alt-UP"},
             {"move_line_down", "Alt-DOWN"},
             {"transpose_lines", "Alt-Shift-T"},
             {"match_brace", "Ctrl-]"},
             {"select_to_brace", "Ctrl-Shift-]"},
             {"toggle_fold", "Ctrl-M"},
             {"wxID_REDO", "Ctrl-Y"},
             // Files
             {"close_file", "Ctrl-F4"},
             {"save_all", "Ctrl-Shift-S"},
             {"save_file_as", ""},
             // Search
             {"id_find", "Ctrl-F"},
             {"id_replace", "Ctrl-H"},
             {"find_in_files", "Ctrl-Shift-F"},
             // Views
             {"workspace_pane", "Ctrl-Alt-L"},
             {"output_pane", "Ctrl-Alt-O"},
             {"show_terminal_pane", "Ctrl-`"},
             {"wxID_PREFERENCES", ""},
             // Build, run and debug
             {"build_workspace", "Ctrl-Shift-B"},
             {"compile_active_file", "Ctrl-F7"},
             {"execute_no_debug", "Ctrl-F5"},
             {"start_debugger", "F5"},
             {"stop_debugger", "Shift-F5"},
             {"restart_debugger", "Ctrl-Shift-F5"},
             {"insert_breakpoint", "F9"},
             {"dbg_next", "F10"},
             {"dbg_stepin", "F11"},
             {"dbg_stepout", "Shift-F11"},
             {"dbg_run_to_cursor", "Ctrl-F10"},
         }},
        {"CLion",
         {
             // Navigation
             {"goto_definition", "Ctrl-B"},
             {"lsp_find_references", "Alt-F7"},
             {"lsp_rename_symbol", "Shift-F6"},
             {"lsp_code_actions", "Alt-ENTER"},
             {"find_resource", "Ctrl-Shift-N"},
             {"ID_GOTO_ANYTHING", "Ctrl-Shift-A"},
             {"find_symbol", "Ctrl-F12"},
             {"goto_linenumber", "Ctrl-G"},
             {"swap_files", "Ctrl-Alt-HOME"},
             {"id_backward", "Ctrl-Alt-LEFT"},
             {"id_forward", "Ctrl-Alt-RIGHT"},
             {"next_tab", "Alt-RIGHT"},
             {"prev_tab", "Alt-LEFT"},
             // Editing
             {"ID_QUICK_ADD_NEXT", "Alt-J"},
             {"ID_QUICK_FIND_ALL", "Ctrl-Alt-Shift-J"},
             {"wxID_DUPLICATE", "Ctrl-D"},
             {"delete_line", "Ctrl-Y"},
             {"wxID_REDO", "Ctrl-Shift-Z"},
             {"move_line_up", "Alt-Shift-UP"},
             {"move_line_down", "Alt-Shift-DOWN"},
             {"comment_line", "Ctrl-/"},
             {"comment_selection", "Ctrl-Shift-/"},
             {"match_brace", "Ctrl-Shift-M"},
             {"toggle_fold", "Ctrl-."},
             {"format_source", "Ctrl-Alt-L"},
             {"complete_word", "Ctrl-SPACE"},
             {"function_call_tip", "Ctrl-P"},
             {"toggle_bookmark", "F11"},
             // Files
             {"close_file", "Ctrl-F4"},
             // Search
             {"id_find", "Ctrl-F"},
             {"id_replace", "Ctrl-R"},
             {"find_in_files", "Ctrl-Shift-F"},
             // Views
             {"workspace_pane", "Alt-1"},
             {"output_pane", "Alt-4"},
             {"debugger_pane", "Alt-5"},
             {"show_terminal_pane", "Alt-F12"},
             {"wxID_PREFERENCES", "Ctrl-Alt-S"},
             {"wxID_EXIT", "Ctrl-Q"},
             // Build, run and debug
             {"build_workspace", "Ctrl-F9"},
             {"execute_no_debug", "Shift-F10"},
             {"start_debugger", "F9"},
             {"stop_debugger", "Ctrl-F2"},
             {"restart_debugger", "Ctrl-F5"},
             {"insert_breakpoint", "Ctrl-F8"},
             {"dbg_next", "F8"},
             {"dbg_stepin", "F7"},
             {"dbg_stepout", "Shift-F8"},
             {"dbg_run_to_cursor", "Alt-F9"},
         }},
    };
    return presets;
}
} // namespace

std::vector<wxString> clKeyboardManager::GetKeymapPresets()
{
    std::vector<wxString> names;
    for (const auto& [name, _] : GetKeymapPresetTable()) {
        names.push_back(name);
    }
    return names;
}

MenuItemDataMap_t clKeyboardManager::GetKeymapPresetAccelerators(const wxString& preset,
                                                                 const MenuItemDataMap_t& accels) const
{
    // Start with the defaults. Commands that have no default (for example, those added by a plugin after the
    // startup) keep their shortcut
    MenuItemDataMap_t result = accels;
    for (const auto& [resource_id, default_item] : m_defaultAccelTable) {
        auto iter = result.find(resource_id);
        if (iter == result.end()) {
            result.emplace(resource_id, default_item);
        } else {
            iter->second.accel = default_item.accel;
        }
    }

    const auto& table = GetKeymapPresetTable();
    auto where =
        std::find_if(table.begin(), table.end(), [&preset](const auto& entry) { return entry.first == preset; });
    if (where == table.end()) {
        return result;
    }

    // The preset's shortcuts, for commands that exist
    std::unordered_map<wxString, clKeyboardShortcut> preset_shortcuts;
    clKeyboardShortcut::Set_t used_shortcuts;
    for (const auto& [resource_id, shortcut_string] : where->second) {
        if (result.count(resource_id) == 0) {
            continue;
        }
        clKeyboardShortcut shortcut{shortcut_string};
        preset_shortcuts.insert_or_assign(resource_id, shortcut);
        if (shortcut.IsOk()) {
            used_shortcuts.insert(shortcut);
        }
    }

    for (auto& [resource_id, item] : result) {
        auto iter = preset_shortcuts.find(resource_id);
        if (iter != preset_shortcuts.end()) {
            item.accel = iter->second;
        } else if (item.accel.IsOk() && used_shortcuts.count(item.accel)) {
            // The preset uses this shortcut for another command
            item.accel.Clear();
        }
    }
    return result;
}

void clKeyboardManager::OnStartupCompleted(wxCommandEvent& event)
{
    event.Skip();
    this->Initialize();
}

void clKeyboardManager::DoConvertToIntMap(const MenuItemDataMap_t& strMap, MenuItemDataIntMap_t& intMap)
{
    // Convert the string map into int based map
    for (const auto& [_, menuItem] : strMap) {
        intMap.emplace(wxXmlResource::GetXRCID(menuItem.resourceID), menuItem);
    }
}

clKeyboardShortcut::Vec_t clKeyboardManager::GetAllUnassignedKeyboardShortcuts() const
{
    clKeyboardShortcut::Set_t usedShortcuts;
    for (std::pair<wxString, MenuItemData> p : m_accelTable) {
        if (p.second.accel.IsOk()) {
            usedShortcuts.insert(p.second.accel);
        }
    }

    // Remove all duplicate entries
    clKeyboardShortcut::Vec_t allUnassigned;
    std::set_difference(m_allShortcuts.begin(),
                        m_allShortcuts.end(),
                        usedShortcuts.begin(),
                        usedShortcuts.end(),
                        std::back_inserter(allUnassigned));
    return allUnassigned;
}

bool clKeyboardShortcut::operator==(const clKeyboardShortcut& rhs) const
{
    return this->GetControl() == rhs.GetControl() && this->GetAlt() == rhs.GetAlt() &&
           this->GetShift() == rhs.GetShift() && this->GetKeyCode() == rhs.GetKeyCode();
}

bool clKeyboardShortcut::operator<(const clKeyboardShortcut& rhs) const
{
    if (this->GetShift() != rhs.GetShift()) {
        return this->GetShift() < rhs.GetShift();
    }
    if (this->GetAlt() != rhs.GetAlt()) {
        return this->GetAlt() < rhs.GetAlt();
    }
    if (this->GetControl() != rhs.GetControl()) {
        return this->GetControl() < rhs.GetControl();
    }
    return this->GetKeyCode() < rhs.GetKeyCode();
}

bool clKeyboardShortcut::IsOk() const { return !m_keyCode.IsEmpty(); }

void clKeyboardShortcut::Clear()
{
    m_control_type = WXK_NONE;
    m_alt = false;
    m_shift = false;
    m_keyCode.Clear();
}

wxArrayString clKeyboardShortcut::Tokenize(const wxString& accelString) const
{
    /**
     * For example, "Ctrl-Alt-1" will be tokenized into:
     *   [0] Ctrl
     *   [1] -
     *   [2] Alt
     *   [3] -
     *   [4] 1
     *
     * Note that we also need the delimiter itself (in this case, '-')
     * to properly interpret accelerators like "Ctrl--" or just "-",
     * so we can't use wxStringTokenizer here
     */
    wxString token;
    wxArrayString tokens;
    for (const wxUniChar& ch : accelString) {
        if (ch == '-' || ch == '+') {
            if (!token.IsEmpty()) {
                tokens.Add(token);
                token.Clear();
            }
            tokens.Add(ch);
        } else {
            token << ch;
        }
    }
    if (!token.IsEmpty()) {
        tokens.Add(token);
    }
    return tokens;
}

void clKeyboardShortcut::FromString(const wxString& accelString)
{
    Clear();
    if (accelString.IsEmpty()) {
        return;
    }

    wxArrayString tokens = Tokenize(accelString);
    for (size_t i = 0; i < tokens.GetCount(); ++i) {
        wxString token = tokens.Item(i);
        if (token.IsSameAs("rawctrl", false)) {
            // WXK_RAW_CONTROL == WXK_CONTROL on non macOS
            m_control_type = WXK_RAW_CONTROL;
            ++i;

        } else if (token.IsSameAs("ctrl", false)) {
            // CMD or Control
            m_control_type = WXK_CONTROL;
            ++i;

        } else if (token.IsSameAs("alt", false)) {
            m_alt = true;
            ++i;

        } else if (token.IsSameAs("shift", false)) {
            m_shift = true;
            ++i;

        } else {
            m_keyCode = token.MakeUpper();
        }
    }
}

wxString clKeyboardShortcut::to_string(bool for_ui) const
{
    wxUnusedVar(for_ui);

    // An accelerator must contain a key code
    if (!IsOk()) {
        return "";
    }

    wxString str;
    if (m_control_type == WXK_CONTROL) {
#ifdef __WXMAC__
        if (for_ui) {
            str << "Cmd-";

        } else {
            str << "Ctrl-";
        }
#else
        str << "Ctrl-";
#endif

    } else if (m_control_type == WXK_RAW_CONTROL) {
#ifdef __WXMAC__
        if (for_ui) {
            str << "Ctrl-";
        } else {
            str << "RawCtrl-";
        }
#else
        str << "Ctrl-";
#endif
    }

    if (m_alt) {
        str << "Alt-";
    }
    if (m_shift) {
        str << "Shift-";
    }
    str << m_keyCode;
    return str;
}

wxString clKeyboardShortcut::ToString() const { return to_string(false); }
wxString clKeyboardShortcut::DisplayString() const { return to_string(true); }

void clKeyboardManager::DoFixMenuShortcuts(wxMenu* menu, const MenuItemDataIntMap_t& accels) const
{
    for (wxMenuItem* item : menu->GetMenuItems()) {
        if (item->GetSubMenu()) {
            DoFixMenuShortcuts(item->GetSubMenu(), accels);
            continue;
        }

        const wxString label = item->GetItemLabel();
        auto where = accels.find(item->GetId());
        if (where == accels.end()) {
            continue;
        }

        const clKeyboardShortcut& expected = where->second.accel;
        const wxString text = label.BeforeFirst('\t');
        const std::unique_ptr<wxAcceleratorEntry> shown{label.Contains("\t") ? wxAcceleratorEntry::Create(label)
                                                                             : nullptr};
        if (!expected.IsOk()) {
            // No shortcut is assigned, remove the shortcut text (if any)
            if (label.Contains("\t")) {
                item->SetItemLabel(text);
            }
            continue;
        }

        const auto wanted = expected.ToAccelerator(text);
        const bool is_same =
            shown && wanted && shown->GetFlags() == wanted->GetFlags() && shown->GetKeyCode() == wanted->GetKeyCode();
        if (!is_same) {
            item->SetItemLabel(text + "\t" + expected.ToString());
        }
#ifdef __WXMAC__
        ApplyMacKeyEquivalent(item);
#endif
    }
}

void clKeyboardManager::UpdateMenuShortcuts(wxMenu& menu)
{
    MenuItemDataIntMap_t accels;
    DoConvertToIntMap(m_accelTable, accels);
    DoFixMenuShortcuts(&menu, accels);
}

clKeyboardShortcut clKeyboardManager::GetShortcutForCommand(const wxString& xrcid_string) const
{
    if (m_accelTable.count(xrcid_string)) {
        return m_accelTable.find(xrcid_string)->second.accel;
    }
    if (m_defaultAccelTable.count(xrcid_string)) {
        return m_defaultAccelTable.find(xrcid_string)->second.accel;
    }
    return {};
}

clKeyboardShortcut clKeyboardManager::GetShortcutForCommand(int command_id) const
{
    // Same lookup order as the string overload: user settings first, then the defaults
    for (const MenuItemDataMap_t* table : {&m_accelTable, &m_defaultAccelTable}) {
        for (const auto& [resource_id, menu_item] : *table) {
            if (wxXmlResource::GetXRCID(resource_id) == command_id) {
                return menu_item.accel;
            }
        }
    }
    return {};
}

std::shared_ptr<wxAcceleratorEntry> clKeyboardShortcut::ToAccelerator(const wxString& label) const
{
    wxString dummyText;
    dummyText << label << "\t" << ToString();
    wxAcceleratorEntry* entry = wxAcceleratorEntry::Create(dummyText);
    return std::shared_ptr<wxAcceleratorEntry>(entry);
}
