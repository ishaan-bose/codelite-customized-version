//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : acceltabledlg.cpp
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
#include "acceltabledlg.h"

#include "Keyboard/clCommandRunner.hpp"
#include "Keyboard/newkeyshortcutdlg.h"
#include "fileutils.h"
#include "globals.h"
#include "manager.h"
#include "pluginmanager.h"
#include "windowattrmanager.h"

#include <algorithm>
#include <wx/choicdlg.h>
#include <wx/ffile.h>
#include <wx/imaglist.h>
#include <wx/msgdlg.h>
#include <wx/stdpaths.h>
#include <wx/tokenzr.h>

//-------------------------------------------------------------------------------
//-------------------------------------------------------------------------------
//-------------------------------------------------------------------------------

AccelTableDlg::AccelTableDlg(wxWindow* parent)
    : AccelTableBaseDlg(parent)
{
    ::AdjustDataViewAlternateColour(m_dvListCtrl);
    clKeyboardManager::Get()->GetAllAccelerators(m_accelMap);
    m_keymap = clKeyboardManager::Get()->GetActiveKeymap();
    PopulateTable("");

    // center the dialog
    CentreOnParent();

    m_textCtrlFilter->SetFocus();

    SetName("AccelTableDlg");
    WindowAttrManager::Load(this);
}

void AccelTableDlg::PopulateTable(const wxString& filter)
{
    for (auto i = 0; i < m_dvListCtrl->GetItemCount(); ++i) {
        auto data = reinterpret_cast<AccelItemData*>(m_dvListCtrl->GetItemData(m_dvListCtrl->RowToItem(i)));
        wxDELETE(data);
    }

    m_dvListCtrl->DeleteAllItems();

    MenuItemDataMap_t filteredMap;
    if (filter.IsEmpty()) {
        filteredMap = m_accelMap;
    } else {
        for (const auto& p : m_accelMap) {
            if (!IsMatchesFilter(filter, p.second)) {
                continue;
            }
            filteredMap.insert(p);
        }
    }

    if (filteredMap.empty()) {
        return;
    }

    // Add core entries
    std::vector<std::tuple<wxString, wxString, AccelItemData*>> V;
    for (const auto& [_, mid] : filteredMap) {
        wxString desc = mid.parentMenu;
        if (!desc.IsEmpty()) {
            desc << " | ";
        }
        desc << mid.action;
        V.push_back(std::make_tuple(desc, mid.GetShortcutsDisplayString(), new AccelItemData(mid)));
    }

    // Sort the items in the list, based on the description
    std::sort(V.begin(), V.end());
    for (const std::tuple<wxString, wxString, AccelItemData*>& entry : V) {
        const wxString& desc = std::get<0>(entry);
        const wxString& shortcuts = std::get<1>(entry);
        AccelItemData* itemData = std::get<2>(entry);

        wxVector<wxVariant> cols;
        cols.push_back(shortcuts);
        cols.push_back(desc);
        m_dvListCtrl->AppendItem(cols, (wxUIntPtr)itemData);
    }
}

void AccelTableDlg::OnButtonOk(wxCommandEvent& e)
{
    const auto clashes = clKeyboardManager::FindClashes(m_accelMap);
    if (!clashes.empty()) {
        constexpr size_t MAX_CLASHES = 10;
        wxString message = _("These commands can not use their shortcuts together:\n\n");
        for (size_t i = 0; i < clashes.size() && i < MAX_CLASHES; ++i) {
            const auto& clash = clashes[i];
            message << wxString::Format("%s (%s) - %s (%s)\n",
                                        m_accelMap[clash.resourceID].action,
                                        clash.shortcut.DisplayString(),
                                        m_accelMap[clash.otherResourceID].action,
                                        clash.otherShortcut.DisplayString());
        }
        if (clashes.size() > MAX_CLASHES) {
            message << "...\n";
        }
        message << "\n" << _("Save anyway?");
        if (::wxMessageBox(message, "CodeLite", wxYES_NO | wxNO_DEFAULT | wxCENTER | wxICON_WARNING, this) != wxYES) {
            return;
        }
    }

    // apply changes
    clKeyboardManager::Get()->SetAccelerators(m_accelMap, m_keymap);
    EndModal(wxID_OK);
}

void AccelTableDlg::OnButtonDefaults(wxCommandEvent& e)
{
    wxUnusedVar(e);

    // Let the user choose the shortcuts to load
    const std::vector<wxString> presets = clKeyboardManager::GetKeymapPresets();
    wxArrayString choices;
    int active = 0;
    for (const wxString& preset : presets) {
        if (preset == m_keymap) {
            active = static_cast<int>(choices.size());
        }
        choices.Add(preset == presets[0] ? wxString::Format(_("%s (default)"), preset) : preset);
    }
    int sel = ::wxGetSingleChoiceIndex(_("Load the keyboard shortcuts of:\n(this replaces all the shortcuts in this "
                                         "list, click OK to apply them)"),
                                       _("Keymap Presets"),
                                       choices,
                                       active,
                                       this);
    if (sel == wxNOT_FOUND) {
        return;
    }

    m_keymap = presets[sel];
    m_accelMap = clKeyboardManager::Get()->GetKeymapPresetAccelerators(presets[sel], m_accelMap);
    m_textCtrlFilter->ChangeValue(""); // Clear the filter
    CallAfter(&AccelTableDlg::PopulateTable, wxString());
}

void AccelTableDlg::OnEditButton(wxCommandEvent& e)
{
    wxUnusedVar(e);
    DoItemActivated();
}

void AccelTableDlg::DoItemActivated()
{
    wxDataViewItem sel = m_dvListCtrl->GetSelection();
    CHECK_ITEM_RET(sel);

    AccelItemData* itemData = DoGetItemData(sel);
    if (!itemData) {
        return;
    }

    auto iter = m_accelMap.find(itemData->m_menuItemData.resourceID);
    if (iter == m_accelMap.end()) {
        return;
    }
    MenuItemData& mid = iter->second;
    auto shortcuts = mid.GetShortcuts();

    // A command can have several shortcuts: let the user choose what to change
    wxArrayString choices;
    for (const auto& shortcut : shortcuts) {
        choices.Add(wxString::Format(_("Change %s"), shortcut.DisplayString()));
    }
    const int add_index = static_cast<int>(choices.size());
    choices.Add(shortcuts.empty() ? _("Add a shortcut") : _("Add another shortcut"));
    const int add_two_steps_index = static_cast<int>(choices.size());
    choices.Add(_("Add a two-step shortcut (for example: Ctrl+K Ctrl+S)"));
    const int remove_index = static_cast<int>(choices.size());
    for (const auto& shortcut : shortcuts) {
        choices.Add(wxString::Format(_("Remove %s"), shortcut.DisplayString()));
    }

    const int sel_index = ::wxGetSingleChoiceIndex(mid.action, _("Keyboard Shortcut"), choices, 0, this);
    if (sel_index == wxNOT_FOUND) {
        return;
    }

    if (sel_index >= remove_index) {
        shortcuts.erase(shortcuts.begin() + (sel_index - remove_index));
    } else {
        const bool is_change = sel_index < add_index;
        clKeyboardShortcut shortcut = is_change ? shortcuts[sel_index] : clKeyboardShortcut{};
        const bool two_steps = is_change ? shortcut.IsChord() : sel_index == add_two_steps_index;
        if (!AskForShortcut(mid, two_steps, shortcut) || !TakeShortcutFromOthers(mid.resourceID, shortcut)) {
            return;
        }
        if (is_change) {
            shortcuts[sel_index] = shortcut; // SetShortcuts() ignores it if it is empty
        } else {
            shortcuts.push_back(shortcut);
        }
    }
    mid.SetShortcuts(shortcuts);

    // Other commands may have changed too
    const wxString resource_id = mid.resourceID;
    PopulateTable(m_textCtrlFilter->GetValue());
    SelectCommand(resource_id);
}

bool AccelTableDlg::CheckUsable(const clKeyboardShortcut& shortcut)
{
    if (clCommandRunner::IsUsableShortcut(shortcut)) {
        return true;
    }
    ::wxMessageBox(wxString::Format(_("'%s' can not be a shortcut: you need this key to type and to move in the text.\n"
                                      "Add Ctrl or Alt to it, or use a function key (F1 to F12)."),
                                    shortcut.DisplayString()),
                   wxT("CodeLite"),
                   wxOK | wxICON_WARNING | wxCENTER,
                   this);
    return false;
}

bool AccelTableDlg::AskForShortcut(const MenuItemData& mid, bool two_steps, clKeyboardShortcut& shortcut)
{
    MenuItemData step = mid;
    step.accel = shortcut.GetFirstStep();
    if (!two_steps) {
        if (clKeyboardManager::Get()->PopupNewKeyboardShortcutDlg(this, step) != wxID_OK) {
            return false;
        }
        shortcut = step.accel;
        return CheckUsable(shortcut);
    }

    step.action = mid.action + " - " + _("first key");
    if (clKeyboardManager::Get()->PopupNewKeyboardShortcutDlg(this, step) != wxID_OK || !step.accel.IsOk() ||
        !CheckUsable(step.accel)) {
        return false;
    }
    const wxString first_step = step.accel.ToString();

    step.action = mid.action + " - " + _("second key");
    step.accel = shortcut.GetSecondStep();
    if (clKeyboardManager::Get()->PopupNewKeyboardShortcutDlg(this, step) != wxID_OK || !step.accel.IsOk()) {
        return false;
    }
    shortcut.FromString(first_step + " " + step.accel.ToString());
    return true;
}

bool AccelTableDlg::TakeShortcutFromOthers(const wxString& resource_id, const clKeyboardShortcut& shortcut)
{
    wxString users;
    for (const auto& [id, item] : m_accelMap) {
        if (id == resource_id || !item.HasClashingShortcut(shortcut)) {
            continue;
        }
        users << "\n" << item.action << " (" << item.GetShortcutsDisplayString() << ")";
    }

    if (users.empty()) {
        return true;
    }

    if (::wxMessageBox(wxString::Format(_("'%s' can not be used together with the shortcuts of:\n%s\n\nWould you like "
                                          "to remove it from them?"),
                                        shortcut.DisplayString(),
                                        users),
                       wxT("CodeLite"),
                       wxYES_NO | wxCENTER | wxICON_QUESTION,
                       this) != wxYES) {
        return false;
    }

    for (auto& [id, item] : m_accelMap) {
        if (id != resource_id) {
            item.RemoveClashingShortcuts(shortcut);
        }
    }
    return true;
}

void AccelTableDlg::SelectCommand(const wxString& resource_id)
{
    for (int i = 0; i < m_dvListCtrl->GetItemCount(); ++i) {
        wxDataViewItem item = m_dvListCtrl->RowToItem(i);
        AccelItemData* data = DoGetItemData(item);
        if (data && data->m_menuItemData.resourceID == resource_id) {
            m_dvListCtrl->Select(item);
            m_dvListCtrl->EnsureVisible(item);
            break;
        }
    }
}

void AccelTableDlg::OnText(wxCommandEvent& event)
{
    wxUnusedVar(event);
    CallAfter(&AccelTableDlg::PopulateTable, m_textCtrlFilter->GetValue());
}

void AccelTableDlg::OnDVItemActivated(wxDataViewEvent& event)
{
    wxUnusedVar(event);
    DoItemActivated();
}

void AccelTableDlg::OnEditUI(wxUpdateUIEvent& event) { event.Enable(m_dvListCtrl->GetSelectedItemsCount()); }

bool AccelTableDlg::IsMatchesFilter(const wxString& filter, const MenuItemData& item)
{
    wxString lcFilter = filter.Lower();
    lcFilter.Trim().Trim(false);
    if (lcFilter.IsEmpty()) {
        return true;
    }

    wxString parentMenu = item.parentMenu;

    wxString haystack;
    haystack << parentMenu << " " << item.GetShortcutsDisplayString() << " " << item.action;
    // "ctrl-shift-p" also works, not only "Ctrl+Shift+P"
    for (const auto& shortcut : item.GetShortcuts()) {
        haystack << " " << shortcut.ToString();
    }
    return FileUtils::FuzzyMatch(filter, haystack);
}

AccelItemData* AccelTableDlg::DoGetItemData(const wxDataViewItem& item)
{
    return reinterpret_cast<AccelItemData*>(m_dvListCtrl->GetItemData(item));
}
