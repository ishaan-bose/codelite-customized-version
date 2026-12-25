//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// Copyright            : (C) 2015 Eran Ifrah
// File name            : clKeyboardManager.h
//
// -------------------------------------------------------------------------
// A
//              _____           _      _     _ _
//             /  __ \         | |    | |   (_) |
//             | /  \/ ___   __| | ___| |    _| |_ ___
//             | |    / _ \ / _  |/ _ \ |   | | __/ _ )
//             | \__/\ (_) | (_| |  __/ |___| | ||  __/
//              \____/\___/ \__,_|\___\_____/_|\__\___|
//
//                                                  F i l e
//
//    This program is free software; you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation; either version 2 of the License, or
//    (at your option) any later version.
//
//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"
#include "macros.h"

#include <list>
#include <memory>
#include <set>
#include <vector>
#include <wx/accel.h>
#include <wx/event.h>
#include <wx/eventfilter.h>
#include <wx/frame.h>
#include <wx/longlong.h>
#include <wx/menu.h>
#include <wx/weakref.h>

class WXDLLIMPEXP_SDK clKeyboardShortcut
{
    wxKeyCode m_control_type = WXK_NONE;
    bool m_alt = false;
    bool m_shift = false;
    wxString m_keyCode;
    /// The second step of a two-step shortcut (for example: "Ctrl-S" for "Ctrl-K Ctrl-S"). Empty for a normal shortcut
    wxString m_secondStep;

    /**
     * @brief tokenize the accelerator string
     */
    wxArrayString Tokenize(const wxString& accelString) const;

    /**
     * @brief read one step (for example: "Ctrl-K") into this object. The second step is not changed
     */
    void ParseStep(const wxString& accelString);

protected:
    wxString to_string(bool for_ui) const;

public:
    clKeyboardShortcut() = default;
    explicit clKeyboardShortcut(wxKeyCode ctrl, bool alt, bool shift, const wxString& keyCode)
        : m_control_type(ctrl)
        , m_alt(alt)
        , m_shift(shift)
        , m_keyCode(keyCode)
    {
    }
    clKeyboardShortcut(const char* accelString) { FromString(wxString(accelString)); }
    clKeyboardShortcut(const wxString& accelString) { FromString(accelString); }

    /**
     * @brief please use the FromString() instead
     */
    clKeyboardShortcut& operator=(const char* accelString) = delete;
    clKeyboardShortcut& operator=(const wxString& accelString) = delete;

    /// The control key code (can be WXK_CONTROL, WXK_RAW_CONTROL or WXK_NONE)
    wxKeyCode GetControl() const { return m_control_type; }

    /// Is the Alt key part of the accelerator?
    bool GetAlt() const { return IsOk() && m_alt; }

    /// Is the Shift key part of the accelerator?
    bool GetShift() const { return IsOk() && m_shift; }

    /// The accelerator key code (e.g. 'C')
    const wxString& GetKeyCode() const { return m_keyCode; }

    /**
     * @brief equality operators
     */
    bool operator==(const clKeyboardShortcut& rhs) const;
    bool operator!=(const clKeyboardShortcut& rhs) const { return !(*this == rhs); }

    /**
     * @brief 'less than' operator (may be used in STL containers)
     */
    bool operator<(const clKeyboardShortcut& rhs) const;

    /**
     * @brief returns true if this shortcut is valid, false otherwise
     */
    bool IsOk() const;

    /**
     * @brief clear this accelerator
     */
    void Clear();

    /**
     * @brief construct this object from string representation
     * e.g.: Ctrl-Alt-1, or "Ctrl-K Ctrl-S" for a two-step shortcut (press Ctrl-K, release it and then press Ctrl-S)
     */
    void FromString(const wxString& accelString);
    /**
     * @brief return a string representation of this accelerator
     */
    wxString ToString() const;

    /// Similar to `ToString` but convert `rawctrl` & `ctrl` into `Ctrl` & `Cmd` accordingly
    wxString DisplayString() const;

    /// Return true if this is a two-step shortcut (for example: "Ctrl-K Ctrl-S")
    bool IsChord() const { return IsOk() && !m_secondStep.IsEmpty(); }

    /// The first step of a two-step shortcut. For a normal shortcut, this is the shortcut itself
    clKeyboardShortcut GetFirstStep() const;

    /// The second step of a two-step shortcut. Not valid (see `IsOk()`) for a normal shortcut
    clKeyboardShortcut GetSecondStep() const { return clKeyboardShortcut{m_secondStep}; }

    /// Return true if this shortcut and `other` can not be used together: they are the same, or one of them is the
    /// first step of the other
    bool IsClashing(const clKeyboardShortcut& other) const;

    /// Return true if `event` is the key combination of this shortcut. Always false for a two-step shortcut
    bool IsPressed(const wxKeyEvent& event) const;

    /// Convert this into wxAcceleratorEntry. Returns null if this shortcut is not valid, or if it is a two-step
    /// shortcut (an accelerator has one step)
    std::shared_ptr<wxAcceleratorEntry> ToAccelerator(const wxString& label) const;

    using Vec_t = std::vector<clKeyboardShortcut>;
    using Set_t = std::set<clKeyboardShortcut>;
};

struct WXDLLIMPEXP_SDK MenuItemData {
    wxString resourceID;
    wxString parentMenu; // For display purposes
    wxString action;
    clKeyboardShortcut accel;                   // The main shortcut, this is the one shown to the user
    clKeyboardShortcut::Vec_t more_accels = {}; // More shortcuts for the same command

    /// All the shortcuts of this command, the main one is first
    clKeyboardShortcut::Vec_t GetShortcuts() const;

    /// Replace all the shortcuts of this command. Shortcuts that are not valid and duplicates are ignored
    void SetShortcuts(const clKeyboardShortcut::Vec_t& shortcuts);

    /// Remove the shortcuts that can not be used together with `shortcut`. Returns true if something was removed
    bool RemoveClashingShortcuts(const clKeyboardShortcut& shortcut);

    /// Return true if one of the shortcuts can not be used together with `shortcut`
    bool HasClashingShortcut(const clKeyboardShortcut& shortcut) const;

    /// All the shortcuts as text, for example: "F2, Shift-F6"
    wxString GetShortcutsDisplayString() const;

    struct ClearParentMenu {
        void operator()(std::pair<const int, MenuItemData>& iter) { iter.second.parentMenu.Clear(); }
    };

    struct PrependPrefix {
        wxString m_prefix;
        PrependPrefix(const wxString& prefix)
            : m_prefix(prefix)
        {
        }
        void operator()(std::pair<const int, MenuItemData>& iter) { iter.second.action.Prepend(m_prefix); }
    };
};

using MenuItemDataMap_t = std::unordered_map<wxString, MenuItemData>;
using MenuItemDataIntMap_t = std::unordered_map<int, MenuItemData>;

/// Two commands that use the same shortcut, or a shortcut that is the first step of another one
struct WXDLLIMPEXP_SDK KeyboardShortcutClash {
    wxString resourceID;
    clKeyboardShortcut shortcut;
    wxString otherResourceID;
    clKeyboardShortcut otherShortcut;
    using Vec_t = std::vector<KeyboardShortcutClash>;
};

wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_KEYBOARD_ACCEL_INIT_DONE, clCommandEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_KEYBOARD_SHORTCUTS_UPDATED, clCommandEvent);
class WXDLLIMPEXP_SDK clKeyboardManager : public wxEvtHandler
{
private:
    using FrameList_t = std::list<wxFrame*>;
    bool m_initialized = false;
    MenuItemDataMap_t m_accelTable;        // a set of accelerators configured by user
    MenuItemDataMap_t m_defaultAccelTable; // a set of default accelerators
    wxStringSet_t m_keyCodes;
    clKeyboardShortcut::Set_t m_allShortcuts;
    wxString m_keymap; // the name of the active keymap preset

    // Two-step shortcuts
    std::vector<std::pair<clKeyboardShortcut, int>> m_chords; // shortcut -> command ID
    clKeyboardShortcut m_pendingStep;                         // the first step, while waiting for the second one
    wxLongLong m_pendingStepTime = 0;
    wxWeakRef<wxFrame> m_chordsFrame;
    std::unique_ptr<wxEventFilter> m_shortcutFilter; // see clCommandRunner::ShortcutFilter

    /**
     * @brief an internal struct used by the 2nd AddAccelerator() overload
     */
    struct AddAccelData {
        AddAccelData(const wxString& resourceID,
                     const wxString& action,
                     const clKeyboardShortcut& accel = {},
                     const clKeyboardShortcut::Vec_t& more_accels = {})
            : m_resourceID(resourceID)
            , m_action(action)
            , m_accel(accel)
            , m_more_accels(more_accels)
        {
        }
        wxString m_resourceID;
        wxString m_action;
        clKeyboardShortcut m_accel;
        clKeyboardShortcut::Vec_t m_more_accels;
    };

protected:
    /**
     * @brief return list of frames
     */
    void DoGetFrames(wxFrame* parent, clKeyboardManager::FrameList_t& frames);
    void DoUpdateMenu(wxMenu* menu, const MenuItemDataIntMap_t& accels, std::vector<wxAcceleratorEntry>& table);
    void DoUpdateFrame(wxFrame* frame, const MenuItemDataIntMap_t& accels);
    void DoUpdateChords(wxFrame* frame, const MenuItemDataIntMap_t& accels);
    /// Give the commands whose saved shortcut never reaches CodeLite on GNOME the new shortcuts of the keymap
    void ReplaceSystemShortcuts(const MenuItemDataMap_t& keymap_accels);
    void DoConvertToIntMap(const MenuItemDataMap_t& strMap, MenuItemDataIntMap_t& intMap);
    void DoFixMenuShortcuts(wxMenu* menu, const MenuItemDataIntMap_t& accels) const;

    clKeyboardManager();
    ~clKeyboardManager() override;

protected:
    void OnStartupCompleted(wxCommandEvent& event);
    void OnCharHook(wxKeyEvent& event);

    /**
     * @brief move the shortcuts of a file that was saved before the keymap presets had an "active" keymap
     */
    MenuItemDataMap_t MigrateOldBindings(const MenuItemDataMap_t& old_bindings);

public:
    static void Release();
    static clKeyboardManager* Get();

    /**
     * @brief return an array of all unassigned keyboard shortcuts
     */
    clKeyboardShortcut::Vec_t GetAllUnassignedKeyboardShortcuts() const;

    /**
     * @brief show a 'Add keyboard shortcut' dialog
     */
    int PopupNewKeyboardShortcutDlg(wxWindow* parent, MenuItemData& menuItemData);

    /**
     * @brief return true if the accelerator is already assigned, or if it can not be used because it is the first step
     * of a two-step shortcut (or the other way around)
     */
    bool Exists(const clKeyboardShortcut& accel) const;

    /**
     * @brief save the bindings to disk
     */
    void Save();

    /**
     * @brief load bindings from the file system
     */
    void Initialize();

    /**
     * @brief add keyboard shortcut by specifying the action ID + the shortcut combination
     * For example: AddAccelerator("wxID_COPY", _("Edit"), _("Copy the current selection"), "Ctrl-Shift-C");
     */
    void AddAccelerator(const wxString& resourceID,
                        const wxString& parentMenu,
                        const wxString& action,
                        const clKeyboardShortcut& accel = {});

    /**
     * @brief a convenience overload for AddAccelerator() method
     * For example:
     *    AddAccelerator(_("File"), { { "wxID_OPEN", _("Open"), "Ctrl-O" }, { "wxID_CLOSE", _("Close"), "Ctrl-W" } });
     * is equivalent to:
     *    AddAccelerator("wxID_OPEN", _("File"), _("Open"), "Ctrl-O");
     *    AddAccelerator("wxID_CLOSE", _("File"), _("Close"), "Ctrl-W");
     */
    void AddAccelerator(const wxString& parentMenu, const std::vector<AddAccelData>& table);

    /**
     * @brief replace all accelerators with 'accels'. `keymap` is the preset that they are based on: commands that are
     * added later (for example, by a new version) take their shortcuts from it. Pass an empty string to keep the
     * current one
     */
    void SetAccelerators(const MenuItemDataMap_t& accels, const wxString& keymap = wxEmptyString);

    /**
     * @brief return all the pairs of commands in `accels` whose shortcuts can not be used together
     */
    static KeyboardShortcutClash::Vec_t FindClashes(const MenuItemDataMap_t& accels);

    /**
     * @brief return true after the first step of a two-step shortcut (for example Ctrl-K Ctrl-S): the next key belongs
     * to the shortcut
     */
    bool IsWaitingForSecondStep() const;

    /**
     * @brief forget the first step of a two-step shortcut: the user does something else now
     */
    void CancelPendingStep();

    /**
     * @brief remove from `label` (the label of a menu item) the shortcut that this class added to it
     */
    static wxString RemoveShortcutFromLabel(const wxString& label);

    /**
     * @brief return all accelerators known to CodeLite
     */
    void GetAllAccelerators(MenuItemDataMap_t& accels) const;

    /**
     * @brief update accelerators
     */
    void Update();

    /**
     * @brief restore keyboard shortcuts to defaults
     */
    void RestoreDefaults();

    /**
     * @brief the names of the keymap presets (for example: "VS Code"). The first one is the default
     */
    static std::vector<wxString> GetKeymapPresets();

    /**
     * @brief the name of the keymap preset that the current shortcuts are based on
     */
    const wxString& GetActiveKeymap() const { return m_keymap; }

    /**
     * @brief return true if the user changed shortcuts: they are not the same as those of the active keymap preset
     */
    bool HasOwnShortcuts() const;

    /**
     * @brief return `accels` with the shortcuts of the keymap preset `preset`. Every command gets its classic
     * shortcut (the one passed to AddAccelerator()), and then the shortcuts of the preset are applied on top. A command
     * whose shortcut the preset uses for another command loses it. Nothing is saved or applied: pass the result to
     * SetAccelerators()
     */
    MenuItemDataMap_t GetKeymapPresetAccelerators(const wxString& preset, const MenuItemDataMap_t& accels) const;

    /**
     * @brief return keyboard shortcut for given XRCID
     */
    clKeyboardShortcut GetShortcutForCommand(const wxString& xrcid_string) const;

    /**
     * @brief return keyboard shortcut for the given command ID (e.g. wxID_COPY or XRCID("my_command"))
     */
    clKeyboardShortcut GetShortcutForCommand(int command_id) const;

    /**
     * @brief return all the keyboard shortcuts for the given command ID, the main one is first
     */
    clKeyboardShortcut::Vec_t GetShortcutsForCommand(int command_id) const;

    /**
     * @brief update the keyboard shortcuts shown in `menu` (sub-menus included).
     * The shortcut text of each item (the text after the tab character) is set to the shortcut assigned to the
     * item's ID: a missing or wrong shortcut text is replaced. If no shortcut is assigned to the item, any shortcut
     * text is removed. Items whose ID has no entry in the keyboard table are not changed.
     */
    void UpdateMenuShortcuts(wxMenu& menu);

    /**
     * @brief remove from `menu` (sub-menus included) the commands of plugins that are not loaded and of features that
     * do not exist, and then the empty sub-menus and the separators that are not needed anymore
     */
    void RemoveMissingCommands(wxMenu& menu) const;
};
