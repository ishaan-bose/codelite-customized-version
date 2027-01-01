#include "clKeyboardManager.h"

#include "WindowUtils.hpp"
#include "clCommandRunner.hpp"
#include "clKeyboardBindingConfig.h"
#include "clKeymapPresets.hpp"
#include "clMenuShortcutText.hpp"
#include "clStatusBar.h"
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

namespace
{
/// How long to wait for the second step of a two-step shortcut
constexpr int CHORD_TIMEOUT_MS = 5000;

/// The label of a menu item, with the shortcut to show to the user
wxString AddShortcutToLabel(const wxString& label, const clKeyboardShortcut::Vec_t& shortcuts)
{
    const wxString text = clKeyboardManager::RemoveShortcutFromLabel(label);
    if (shortcuts.empty()) {
        return text;
    }

    // Only a one-step shortcut can be placed after the tab character: wxWidgets makes an accelerator from it. From
    // "Ctrl-K Ctrl-S" it would make "Ctrl-S"
    auto iter = std::find_if(shortcuts.begin(), shortcuts.end(), [](const auto& s) { return !s.IsChord(); });
    if (iter != shortcuts.end()) {
        return text + "\t" + iter->ToString();
    }
    if (clMenuShortcutText::IsUsed()) {
        return text; // see UpdateLabel()
    }
    return text + "  (" + shortcuts[0].DisplayString() + ")";
}

/// Show the shortcuts of a menu item to the user
void UpdateLabel(wxMenuItem* item, const clKeyboardShortcut::Vec_t& shortcuts)
{
    const wxString label = AddShortcutToLabel(item->GetItemLabel(), shortcuts);
    if (label != item->GetItemLabel()) {
        item->SetItemLabel(label);
    }
    clMenuShortcutText::Set(item, shortcuts.empty() ? wxString() : shortcuts[0].DisplayString());
}

/// The name of a key, as other editors write it
wxString GetKeyDisplayName(const wxString& key)
{
    static const std::unordered_map<wxString, wxString> NAMES = {
        {"BACK", "Backspace"},
        {"DEL", "Delete"},
        {"INS", "Insert"},
        {"PGUP", "PageUp"},
        {"PGDN", "PageDown"},
        {"CAPITAL", "CapsLock"},
        {"SCROLL_LOCK", "ScrollLock"},
    };
    const auto iter = NAMES.find(key);
    if (iter != NAMES.end()) {
        return iter->second;
    }
    // "ENTER" is shown as "Enter". "F5" and "A" do not change
    return key.length() > 1 ? key.Left(1).Upper() + key.Mid(1).Lower() : key;
}

bool IsModifierKey(int key_code)
{
    switch (key_code) {
    case WXK_NONE:
    case WXK_SHIFT:
    case WXK_ALT:
    case WXK_CONTROL:
    case WXK_CAPITAL:
    case WXK_NUMLOCK:
    case WXK_WINDOWS_LEFT:
    case WXK_WINDOWS_RIGHT:
#ifdef __WXMAC__
    case WXK_RAW_CONTROL:
#endif
        return true;
    default:
        return false;
    }
}
/// On GTK the key code of Shift and one of these keys is the shifted character: Ctrl-Shift-[ arrives as '{'. Return
/// this character (US keyboard), or WXK_NONE
int GetShiftedKey(int key_code)
{
    static const std::unordered_map<int, int> SHIFTED_KEYS = {
        {';', ':'},
        {'=', '+'},
        {',', '<'},
        {'-', '_'},
        {'.', '>'},
        {'/', '?'},
        {'`', '~'},
        {'[', '{'},
        {'\\', '|'},
        {']', '}'},
        {'\'', '"'},
    };
    auto iter = SHIFTED_KEYS.find(key_code);
    return iter == SHIFTED_KEYS.end() ? static_cast<int>(WXK_NONE) : iter->second;
}
} // namespace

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
    if (m_initialized) {
        Save();
    }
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

void clKeyboardManager::DoUpdateMenu(wxMenu* menu,
                                     const MenuItemDataIntMap_t& accels,
                                     std::vector<wxAcceleratorEntry>& table)
{
    for (wxMenuItem* item : menu->GetMenuItems()) {
        if (item->GetSubMenu()) {
            DoUpdateMenu(item->GetSubMenu(), accels, table);
            continue;
        }

        auto where = accels.find(item->GetId());
        if (where != accels.end()) {
            // Replace the item text (mnemonics + accel + label)
            UpdateLabel(item, where->second.GetShortcuts());
        }
#ifdef __WXMAC__
        ApplyMacKeyEquivalent(item);
#endif

        if (where == accels.end()) {
            // A command that we don't manage: keep the shortcut that it has in its label
            const std::unique_ptr<wxAcceleratorEntry> entry{wxAcceleratorEntry::Create(item->GetItemLabel())};
            if (entry) {
                table.emplace_back(entry->GetFlags(), entry->GetKeyCode(), item->GetId());
                clKeyboardShortcut shortcut;
                shortcut.FromString(item->GetItemLabel().AfterFirst('\t'));
                clMenuShortcutText::Set(item, shortcut.DisplayString());
            }
        }
    }
}

void clKeyboardManager::DoUpdateFrame(wxFrame* frame, const MenuItemDataIntMap_t& accels)
{
    auto menuBar = clGetManager()->GetMenuBar();
    if (!menuBar) {
        clDEBUG() << "No menu bar found!" << clEndl;
        return;
    }

    // Our shortcuts are first in the table, so they win over the ones from the menu labels
    std::vector<wxAcceleratorEntry> table;
    for (const auto& [command_id, item] : accels) {
        for (const auto& shortcut : item.GetShortcuts()) {
            auto entry = shortcut.ToAccelerator(wxEmptyString);
            if (entry) {
                table.emplace_back(entry->GetFlags(), entry->GetKeyCode(), command_id);
                const int shifted_key = GetShiftedKey(entry->GetKeyCode());
                if (shortcut.GetShift() && shifted_key != WXK_NONE) {
                    table.emplace_back(entry->GetFlags(), shifted_key, command_id);
                }
            }
        }
    }

    for (size_t i = 0; i < menuBar->GetMenuCount(); ++i) {
        wxMenu* menu = menuBar->GetMenu(i);
        LOG_IF_TRACE { clDEBUG1() << "clKeyboardManager: updating menu" << menuBar->GetMenuLabel(i) << clEndl; }
        DoUpdateMenu(menu, accels, table);
    }

    wxAcceleratorTable accelTable(table.size(), table.data());
    frame->SetAcceleratorTable(accelTable);
    DoUpdateChords(frame, accels);
}

void clKeyboardManager::DoUpdateChords(wxFrame* frame, const MenuItemDataIntMap_t& accels)
{
    m_pendingStep.Clear();
    m_chords.clear();
    for (const auto& [command_id, item] : accels) {
        for (const auto& shortcut : item.GetShortcuts()) {
            if (shortcut.IsChord()) {
                m_chords.emplace_back(shortcut, command_id);
            }
        }
    }

    if (!m_shortcutFilter) {
        m_shortcutFilter = std::make_unique<clCommandRunner::ShortcutFilter>();
    }

    // wxEVT_CHAR_HOOK goes from the focused window up to the frame, before the accelerators. So a control that needs
    // the key (for example, the terminal) gets it first
    if (m_chordsFrame != frame) {
        if (m_chordsFrame) {
            m_chordsFrame->Unbind(wxEVT_CHAR_HOOK, &clKeyboardManager::OnCharHook, this);
        }
        m_chordsFrame = frame;
        frame->Bind(wxEVT_CHAR_HOOK, &clKeyboardManager::OnCharHook, this);
    }
}

bool clKeyboardManager::IsWaitingForSecondStep() const
{
    return m_pendingStep.IsOk() && wxGetUTCTimeMillis() - m_pendingStepTime <= CHORD_TIMEOUT_MS;
}

void clKeyboardManager::OnCharHook(wxKeyEvent& event)
{
    if (IsModifierKey(event.GetKeyCode())) {
        event.Skip();
        return;
    }

    auto status_bar = clGetManager()->GetStatusBar();
    if (m_pendingStep.IsOk()) {
        const clKeyboardShortcut first_step = m_pendingStep;
        m_pendingStep.Clear();

        if (wxGetUTCTimeMillis() - m_pendingStepTime <= CHORD_TIMEOUT_MS) {
            // This key is the second step. Never pass it on, even if there is no such shortcut
            wxString message;
            if (event.GetKeyCode() != WXK_ESCAPE) {
                message = wxString::Format(_("There is no command for this key after %s"), first_step.DisplayString());
                for (const auto& [shortcut, command_id] : m_chords) {
                    if (shortcut.GetFirstStep() == first_step && shortcut.GetSecondStep().IsPressed(event)) {
                        if (status_bar) {
                            status_bar->SetMessage(wxEmptyString);
                        }
                        if (clCommandRunner::IsEditCommand(command_id) && clCommandRunner::IsFocusOutsideEditor()) {
                            // Do not change the code while the user types in another box
                            clCommandRunner::ShowNotAvailable(command_id);
                        } else {
                            clCommandRunner::Run(command_id);
                        }
                        return;
                    }
                }
            }
            if (status_bar) {
                status_bar->SetMessage(message, 3);
            }
            return;
        }
    }

    for (const auto& [shortcut, _unused] : m_chords) {
        const clKeyboardShortcut first_step = shortcut.GetFirstStep();
        if (first_step.IsPressed(event)) {
            m_pendingStep = first_step;
            m_pendingStepTime = wxGetUTCTimeMillis();
            if (status_bar) {
                status_bar->SetMessage(
                    wxString::Format(_("%s was pressed. Waiting for the second key..."), first_step.DisplayString()),
                    CHORD_TIMEOUT_MS / 1000);
            }
            return;
        }
    }
    event.Skip();
}

void clKeyboardManager::CancelPendingStep()
{
    if (!m_pendingStep.IsOk()) {
        return;
    }
    m_pendingStep.Clear();
    if (auto status_bar = clGetManager()->GetStatusBar()) {
        status_bar->SetMessage(wxEmptyString);
    }
}

wxString clKeyboardManager::RemoveShortcutFromLabel(const wxString& label)
{
    wxString text = label.BeforeFirst('\t');
    const int where = text.Find("  (");
    if (where != wxNOT_FOUND && text.EndsWith(")")) {
        text.Truncate(where);
    }
    return text;
}

void clKeyboardManager::Save()
{
    clKeyboardBindingConfig config;
    config.SetBindings(m_accelTable).SetKeymap(m_keymap).Save();
}

void clKeyboardManager::Initialize()
{
    m_accelTable.clear();
    m_keymap = GetKeymapPresets()[0];
    clDEBUG() << "Keyboard manager: Initializing keyboard manager" << endl;

    bool is_migrated = false;
    clKeyboardBindingConfig config;
    if (config.Exists()) {
        config.Load();
        if (config.IsOldVersion()) {
            config.Backup();
            m_accelTable = MigrateOldBindings(config.GetBindings());
            is_migrated = true;
        } else {
            m_accelTable = config.GetBindings();
            const auto presets = GetKeymapPresets();
            if (std::find(presets.begin(), presets.end(), config.GetKeymap()) != presets.end()) {
                m_keymap = config.GetKeymap();
            }
        }
    }

    // Add the new commands. They get their shortcuts from the active keymap, unless they are already used
    const MenuItemDataMap_t keymap_accels = GetKeymapPresetAccelerators(m_keymap, {});
    if (config.IsBeforeSystemShortcuts()) {
        ReplaceSystemShortcuts(keymap_accels);
    }
    // These two keys of a saved file change the comment: now each one has its own command
    if (auto toggle = m_accelTable.find("comment_line");
        toggle != m_accelTable.end() && !m_accelTable.count("comment_lines")) {
        for (const char* name : {"comment_lines", "uncomment_lines"}) {
            if (const auto iter = keymap_accels.find(name); iter != keymap_accels.end()) {
                for (const auto& shortcut : iter->second.GetShortcuts()) {
                    toggle->second.RemoveClashingShortcuts(shortcut);
                }
            }
        }
    }

    const MenuItemDataMap_t saved_accels = m_accelTable;
    for (const auto& [resource_id, keymap_item] : keymap_accels) {
        auto iter = m_accelTable.find(resource_id);
        if (iter == m_accelTable.end()) {
            MenuItemData mid = keymap_item;
            for (const auto& [_unused, saved_item] : saved_accels) {
                for (const auto& shortcut : saved_item.GetShortcuts()) {
                    mid.RemoveClashingShortcuts(shortcut);
                }
            }
            m_accelTable.emplace(resource_id, mid);
        } else {
            // Update the description to reflect localization changes
            iter->second.parentMenu = keymap_item.parentMenu;
            iter->second.action = keymap_item.action;
        }
    }

    for (const auto& clash : FindClashes(m_accelTable)) {
        clWARNING() << "Keyboard shortcut" << clash.shortcut.ToString() << "of" << clash.resourceID
                    << "can not be used together with" << clash.otherShortcut.ToString() << "of"
                    << clash.otherResourceID << endl;
    }

    // Store the correct configuration
    m_initialized = true;
    Save();

    if (auto menu_bar = clGetManager()->GetMenuBar()) {
        for (size_t i = 0; i < menu_bar->GetMenuCount(); ++i) {
            RemoveMissingCommands(*menu_bar->GetMenu(i));
        }
    }

    // And apply the changes
    Update();

    if (is_migrated) {
        clGetManager()->DisplayMessage(wxString::Format(
            _("The keyboard shortcuts now follow the \"%s\" keymap. The shortcuts that you changed were "
              "kept. To use another keymap, open the keyboard shortcuts dialog and click on Defaults"),
            m_keymap));
    }
}

void clKeyboardManager::ReplaceSystemShortcuts(const MenuItemDataMap_t& keymap_accels)
{
    for (auto& [resource_id, item] : m_accelTable) {
        const auto iter = keymap_accels.find(resource_id);
        if (iter == keymap_accels.end()) {
            continue;
        }
        const auto saved = item.GetShortcuts();
        const auto wanted = iter->second.GetShortcuts();
        // Only the shortcuts of the keymap itself: what the user chose stays as it is
        const bool is_from_keymap = std::all_of(saved.begin(), saved.end(), [&](const auto& shortcut) {
            return std::find(wanted.begin(), wanted.end(), shortcut) != wanted.end();
        });
        const bool has_system_shortcut = std::any_of(saved.begin(), saved.end(), [](const auto& shortcut) {
            return KeymapPresets::IsSystemShortcut(shortcut.ToString().ToStdString());
        });
        if (!is_from_keymap || !has_system_shortcut) {
            continue;
        }

        MenuItemData updated = item;
        updated.SetShortcuts(wanted);
        for (const auto& [other_id, other] : m_accelTable) {
            if (other_id == resource_id) {
                continue;
            }
            for (const auto& shortcut : other.GetShortcuts()) {
                updated.RemoveClashingShortcuts(shortcut);
            }
        }
        item = updated;
    }
}

MenuItemDataMap_t clKeyboardManager::MigrateOldBindings(const MenuItemDataMap_t& old_bindings)
{
    // The old file does not say which keymap it is based on. Find the closest one
    const auto has_shortcut = [](const MenuItemData& item, const clKeyboardShortcut& shortcut) {
        const auto shortcuts = item.GetShortcuts();
        return std::find(shortcuts.begin(), shortcuts.end(), shortcut) != shortcuts.end();
    };
    size_t best_score = 0;
    wxString best_preset;
    auto presets = GetKeymapPresets();
    std::reverse(presets.begin(), presets.end()); // the classic one is the last one, and it wins if equal
    for (const wxString& preset : presets) {
        size_t score = 0;
        for (const auto& [resource_id, item] : GetKeymapPresetAccelerators(preset, {})) {
            auto iter = old_bindings.find(resource_id);
            if (iter != old_bindings.end() && iter->second.accel.IsOk() && has_shortcut(item, iter->second.accel)) {
                ++score;
            }
        }
        if (score > best_score) {
            best_score = score;
            best_preset = preset;
        }
    }

    const bool is_classic = best_preset.empty() || best_preset == presets[0];
    if (!is_classic) {
        m_keymap = best_preset;
    }

    MenuItemDataMap_t result = GetKeymapPresetAccelerators(m_keymap, {});

    // The shortcuts that the user changed
    std::vector<std::pair<wxString, clKeyboardShortcut>> changed;
    for (const auto& [resource_id, old_item] : old_bindings) {
        auto iter = m_defaultAccelTable.find(resource_id);
        if (iter == m_defaultAccelTable.end()) {
            // Not a built-in command: a snippet, or a command of a plugin that is not loaded
            MenuItemData item = old_item;
            if (item.parentMenu == _("SnipWiz")) {
                changed.emplace_back(resource_id, item.accel);
            } else {
                for (const auto& [_unused, other] : result) {
                    for (const auto& shortcut : other.GetShortcuts()) {
                        item.RemoveClashingShortcuts(shortcut);
                    }
                }
            }
            result.insert_or_assign(resource_id, item);
            continue;
        }

        // An old file made from a preset has too many differences from the classic shortcuts, so there is no way to
        // tell what the user changed
        const MenuItemData& classic = iter->second;
        if (!is_classic || old_item.accel == classic.accel || has_shortcut(classic, old_item.accel)) {
            continue;
        }

        if (old_item.accel.IsOk()) {
            changed.emplace_back(resource_id, old_item.accel);
            continue;
        }

        // The shortcut was removed: by the user, or because another command took it
        const bool is_taken = std::any_of(old_bindings.begin(), old_bindings.end(), [&](const auto& entry) {
            return entry.second.accel.IsOk() && has_shortcut(classic, entry.second.accel);
        });
        if (!is_taken) {
            result[resource_id].SetShortcuts({});
        }
    }

    for (const auto& [resource_id, shortcut] : changed) {
        for (auto& [_unused, item] : result) {
            item.RemoveClashingShortcuts(shortcut);
        }
        result[resource_id].SetShortcuts({shortcut});
    }
    return result;
}

void clKeyboardManager::GetAllAccelerators(MenuItemDataMap_t& accels) const { accels = m_accelTable; }

void clKeyboardManager::SetAccelerators(const MenuItemDataMap_t& accels, const wxString& keymap)
{
    if (!keymap.empty() && keymap != m_keymap && HasOwnShortcuts()) {
        // Another keymap replaces all the shortcuts: keep a copy of the ones that the user chose
        clKeyboardBindingConfig().Backup(".own-shortcuts.bak");
    }
    m_accelTable = accels;
    if (!keymap.empty()) {
        m_keymap = keymap;
    }

    Update();
    Save();
}

bool clKeyboardManager::HasOwnShortcuts() const
{
    const auto sorted = [](const MenuItemData& item) {
        const auto shortcuts = item.GetShortcuts();
        return clKeyboardShortcut::Set_t(shortcuts.begin(), shortcuts.end());
    };
    const MenuItemDataMap_t preset = GetKeymapPresetAccelerators(m_keymap, m_accelTable);
    return std::any_of(m_accelTable.begin(), m_accelTable.end(), [&](const auto& entry) {
        const auto where = preset.find(entry.first);
        return where != preset.end() && sorted(entry.second) != sorted(where->second);
    });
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
        if (menuItem.HasClashingShortcut(accel)) {
            return true;
        }
    }
    return false;
}

KeyboardShortcutClash::Vec_t clKeyboardManager::FindClashes(const MenuItemDataMap_t& accels)
{
    std::vector<std::pair<wxString, clKeyboardShortcut>> all;
    for (const auto& [resource_id, item] : accels) {
        for (const auto& shortcut : item.GetShortcuts()) {
            all.emplace_back(resource_id, shortcut);
        }
    }

    KeyboardShortcutClash::Vec_t clashes;
    for (size_t i = 0; i < all.size(); ++i) {
        for (size_t j = i + 1; j < all.size(); ++j) {
            if (all[i].second.IsClashing(all[j].second)) {
                clashes.push_back({all[i].first, all[i].second, all[j].first, all[j].second});
            }
        }
    }
    return clashes;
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
        m_accelTable.erase(mid.resourceID);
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
        auto iter = m_defaultAccelTable.find(data.m_resourceID);
        if (!m_initialized && iter != m_defaultAccelTable.end()) {
            iter->second.more_accels = data.m_more_accels;
        }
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

std::vector<wxString> clKeyboardManager::GetKeymapPresets()
{
    std::vector<wxString> names;
    for (const auto& preset : KeymapPresets::GetAll()) {
        names.push_back(preset.name);
    }
    return names;
}

MenuItemDataMap_t clKeyboardManager::GetKeymapPresetAccelerators(const wxString& preset,
                                                                 const MenuItemDataMap_t& accels) const
{
    // Start with the classic shortcuts. Commands that have none (for example, those added by a plugin after the
    // startup) keep their shortcut
    MenuItemDataMap_t result = accels;
    for (const auto& [resource_id, default_item] : m_defaultAccelTable) {
        auto iter = result.find(resource_id);
        if (iter == result.end()) {
            result.emplace(resource_id, default_item);
        } else {
            iter->second.SetShortcuts(default_item.GetShortcuts());
        }
    }

    const auto& table = KeymapPresets::GetAll();
    auto where =
        std::find_if(table.begin(), table.end(), [&preset](const auto& entry) { return entry.name == preset; });
    if (where == table.end()) {
        return result;
    }

    // The preset's shortcuts. The ones of commands that do not exist are not used, but they are kept free
    std::unordered_map<wxString, clKeyboardShortcut::Vec_t> preset_shortcuts;
    clKeyboardShortcut::Set_t used_shortcuts;
    for (const auto& [resource_id, shortcuts_string] : where->entries) {
        auto& shortcuts = preset_shortcuts[resource_id];
        for (const wxString& text : ::wxStringTokenize(shortcuts_string, "|", wxTOKEN_STRTOK)) {
            clKeyboardShortcut shortcut{text};
            if (shortcut.IsOk()) {
                shortcuts.push_back(shortcut);
                used_shortcuts.insert(shortcut);
            }
        }
    }

    for (auto& [resource_id, item] : result) {
        auto iter = preset_shortcuts.find(resource_id);
        if (iter != preset_shortcuts.end()) {
            item.SetShortcuts(iter->second);
            continue;
        }
        // Remove the shortcuts that the preset uses for other commands
        for (const auto& shortcut : used_shortcuts) {
            item.RemoveClashingShortcuts(shortcut);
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
    for (const auto& [_unused, item] : m_accelTable) {
        for (const auto& shortcut : item.GetShortcuts()) {
            // The first step of a two-step shortcut can not be used by another command
            usedShortcuts.insert(shortcut.GetFirstStep());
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
           this->GetShift() == rhs.GetShift() && this->GetKeyCode() == rhs.GetKeyCode() &&
           m_secondStep == rhs.m_secondStep;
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
    if (this->GetKeyCode() != rhs.GetKeyCode()) {
        return this->GetKeyCode() < rhs.GetKeyCode();
    }
    return m_secondStep < rhs.m_secondStep;
}

bool clKeyboardShortcut::IsOk() const { return !m_keyCode.IsEmpty(); }

void clKeyboardShortcut::Clear()
{
    m_control_type = WXK_NONE;
    m_alt = false;
    m_shift = false;
    m_keyCode.Clear();
    m_secondStep.Clear();
}

clKeyboardShortcut clKeyboardShortcut::GetFirstStep() const
{
    clKeyboardShortcut first_step = *this;
    first_step.m_secondStep.Clear();
    return first_step;
}

bool clKeyboardShortcut::IsClashing(const clKeyboardShortcut& other) const
{
    if (!IsOk() || !other.IsOk()) {
        return false;
    }
    if (IsChord() && other.IsChord()) {
        return *this == other;
    }
    return GetFirstStep() == other.GetFirstStep();
}

bool clKeyboardShortcut::IsPressed(const wxKeyEvent& event) const
{
    // null if not valid or if this is a two-step shortcut
    auto accel = ToAccelerator(wxEmptyString);
    if (!accel) {
        return false;
    }

    int flags = wxACCEL_NORMAL;
    if (event.AltDown()) {
        flags |= wxACCEL_ALT;
    }
    if (event.ShiftDown()) {
        flags |= wxACCEL_SHIFT;
    }
    // On macOS these are two different keys (Cmd and Ctrl), elsewhere they are the same
    if (event.ControlDown()) {
        flags |= wxACCEL_CTRL;
    }
    if (event.RawControlDown()) {
        flags |= wxACCEL_RAW_CTRL;
    }

    // The key code of a letter in an accelerator is always upper case
    int key_code = event.GetKeyCode();
    if (key_code >= 'a' && key_code <= 'z') {
        key_code = key_code - 'a' + 'A';
    }
    if (accel->GetFlags() != flags) {
        return false;
    }
    return accel->GetKeyCode() == key_code || (event.ShiftDown() && GetShiftedKey(accel->GetKeyCode()) == key_code);
}

clKeyboardShortcut::Vec_t MenuItemData::GetShortcuts() const
{
    clKeyboardShortcut::Vec_t shortcuts;
    if (accel.IsOk()) {
        shortcuts.push_back(accel);
    }
    shortcuts.insert(shortcuts.end(), more_accels.begin(), more_accels.end());
    return shortcuts;
}

void MenuItemData::SetShortcuts(const clKeyboardShortcut::Vec_t& shortcuts)
{
    clKeyboardShortcut::Vec_t valid;
    for (const auto& shortcut : shortcuts) {
        if (shortcut.IsOk() && std::find(valid.begin(), valid.end(), shortcut) == valid.end()) {
            valid.push_back(shortcut);
        }
    }

    accel.Clear();
    more_accels.clear();
    if (!valid.empty()) {
        accel = valid[0];
        more_accels.assign(valid.begin() + 1, valid.end());
    }
}

bool MenuItemData::HasClashingShortcut(const clKeyboardShortcut& shortcut) const
{
    const auto shortcuts = GetShortcuts();
    return std::any_of(
        shortcuts.begin(), shortcuts.end(), [&shortcut](const auto& s) { return s.IsClashing(shortcut); });
}

bool MenuItemData::RemoveClashingShortcuts(const clKeyboardShortcut& shortcut)
{
    if (!HasClashingShortcut(shortcut)) {
        return false;
    }

    auto shortcuts = GetShortcuts();
    std::erase_if(shortcuts, [&shortcut](const auto& s) { return s.IsClashing(shortcut); });
    SetShortcuts(shortcuts);
    return true;
}

wxString MenuItemData::GetShortcutsDisplayString() const
{
    wxString text;
    for (const auto& shortcut : GetShortcuts()) {
        if (!text.empty()) {
            text << ", ";
        }
        text << shortcut.DisplayString();
    }
    return text;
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

    // The steps of a two-step shortcut are separated by a space. The key names have no spaces in them
    const wxArrayString steps = ::wxStringTokenize(accelString, " ", wxTOKEN_STRTOK);
    if (steps.empty()) {
        return;
    }

    ParseStep(steps[0]);
    if (IsOk() && steps.size() > 1) {
        // Use the same format as ToString(), so the steps can be compared as text
        clKeyboardShortcut second_step;
        second_step.ParseStep(steps[1]);
        m_secondStep = second_step.ToString();
    }
}

void clKeyboardShortcut::ParseStep(const wxString& accelString)
{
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
    // An accelerator must contain a key code
    if (!IsOk()) {
        return "";
    }

    // The files and wxWidgets use "Ctrl-Shift-P". The user sees "Ctrl+Shift+P", like in other editors
    const wxString sep = for_ui ? "+" : "-";
    wxString str;
    if (m_control_type == WXK_CONTROL) {
#ifdef __WXMAC__
        if (for_ui) {
            str << "Cmd" << sep;

        } else {
            str << "Ctrl" << sep;
        }
#else
        str << "Ctrl" << sep;
#endif

    } else if (m_control_type == WXK_RAW_CONTROL) {
#ifdef __WXMAC__
        if (for_ui) {
            str << "Ctrl" << sep;
        } else {
            str << "RawCtrl" << sep;
        }
#else
        str << "Ctrl" << sep;
#endif
    }

    if (m_alt) {
        str << "Alt" << sep;
    }
    if (m_shift) {
        str << "Shift" << sep;
    }
    str << (for_ui ? GetKeyDisplayName(m_keyCode) : m_keyCode);
    if (IsChord()) {
        str << " " << GetSecondStep().to_string(for_ui);
    }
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

        auto where = accels.find(item->GetId());
        if (where == accels.end()) {
            continue;
        }

        UpdateLabel(item, where->second.GetShortcuts());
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

void clKeyboardManager::RemoveMissingCommands(wxMenu& menu) const
{
    std::set<int> missing;
    for (const wxString command : KeymapPresets::GetOptionalCommands()) {
        if (m_defaultAccelTable.count(command) == 0) {
            missing.insert(wxXmlResource::GetXRCID(command));
        }
    }

    // Work on a copy: the list of the menu changes while we remove items
    const std::vector<wxMenuItem*> items{menu.GetMenuItems().begin(), menu.GetMenuItems().end()};
    for (wxMenuItem* item : items) {
        if (item->GetSubMenu()) {
            const bool was_empty = item->GetSubMenu()->GetMenuItemCount() == 0;
            RemoveMissingCommands(*item->GetSubMenu());
            // A sub-menu that was already empty is filled later (for example: "Recent Files")
            if (!was_empty && item->GetSubMenu()->GetMenuItemCount() == 0) {
                menu.Destroy(item);
            }
        } else if (missing.count(item->GetId())) {
            menu.Destroy(item);
        }
    }

    // No separator at the start, at the end, or after another separator
    const std::vector<wxMenuItem*> left{menu.GetMenuItems().begin(), menu.GetMenuItems().end()};
    wxMenuItem* separator = nullptr;
    bool has_command = false;
    for (wxMenuItem* item : left) {
        if (!item->IsSeparator()) {
            has_command = true;
            separator = nullptr;
        } else if (!has_command || separator) {
            menu.Destroy(item);
        } else {
            separator = item;
        }
    }
    if (separator) {
        menu.Destroy(separator);
    }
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

clKeyboardShortcut::Vec_t clKeyboardManager::GetShortcutsForCommand(int command_id) const
{
    // Same lookup order as GetShortcutForCommand(wxString): user settings first, then the defaults
    for (const MenuItemDataMap_t* table : {&m_accelTable, &m_defaultAccelTable}) {
        for (const auto& [resource_id, menu_item] : *table) {
            if (wxXmlResource::GetXRCID(resource_id) == command_id) {
                return menu_item.GetShortcuts();
            }
        }
    }
    return {};
}

clKeyboardShortcut clKeyboardManager::GetShortcutForCommand(int command_id) const
{
    const auto shortcuts = GetShortcutsForCommand(command_id);
    return shortcuts.empty() ? clKeyboardShortcut{} : shortcuts[0];
}

std::shared_ptr<wxAcceleratorEntry> clKeyboardShortcut::ToAccelerator(const wxString& label) const
{
    if (!IsOk() || IsChord()) {
        return nullptr;
    }

    wxString dummyText;
    dummyText << label << "\t" << ToString();
    wxAcceleratorEntry* entry = wxAcceleratorEntry::Create(dummyText);
    return std::shared_ptr<wxAcceleratorEntry>(entry);
}
