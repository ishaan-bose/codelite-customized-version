//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : acceltabledlg.h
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

#include "AccelTableBaseDlg.hpp"
#include "Keyboard/clKeyboardManager.h"

#include <map>
#include <vector>

struct AccelItemData : public wxClientData {
    MenuItemData m_menuItemData;
    AccelItemData(const MenuItemData& data)
        : m_menuItemData(data)
    {
    }
};

class AccelTableDlg : public AccelTableBaseDlg
{
    MenuItemDataMap_t m_accelMap;
    wxString m_keymap; // the keymap preset that m_accelMap is based on

protected:
    void OnEditUI(wxUpdateUIEvent& event) override;
    void OnDVItemActivated(wxDataViewEvent& event) override;

    // Handlers for AccelTableBaseDlg events
    void PopulateTable(const wxString& filter);
    void OnButtonOk(wxCommandEvent& e) override;
    void OnButtonDefaults(wxCommandEvent& e) override;
    void OnEditButton(wxCommandEvent& e) override;
    void OnText(wxCommandEvent& event) override;

    void DoItemActivated();
    bool IsMatchesFilter(const wxString& filter, const MenuItemData& item);
    AccelItemData* DoGetItemData(const wxDataViewItem& item);

    /// Tell the user why a letter without Ctrl or Alt can not be a shortcut
    bool CheckUsable(const clKeyboardShortcut& shortcut);
    /// Ask the user for a shortcut. Returns false if the user cancelled the dialog
    bool AskForShortcut(const MenuItemData& mid, bool two_steps, clKeyboardShortcut& shortcut);

    /// Remove `shortcut` from all the other commands, after asking the user. Returns false if the user said no
    bool TakeShortcutFromOthers(const wxString& resource_id, const clKeyboardShortcut& shortcut);
    void SelectCommand(const wxString& resource_id);

public:
    /** Constructor */
    AccelTableDlg(wxWindow* parent);
    ~AccelTableDlg() override = default;
};
