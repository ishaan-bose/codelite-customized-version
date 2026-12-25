//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : options_dlg2.h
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

#include "OptionsConfigPage.hpp"

#include <memory>
#include <utility>
#include <vector>
#include <wx/dialog.h>
#include <wx/simplebook.h>
#include <wx/srchctrl.h>

class SettingsPageList;

/// The Settings window: a search field at the top, the list of pages at the left, and the settings of a page
class PreferencesDialog : public wxDialog
{
public:
    explicit PreferencesDialog(wxWindow* parent);
    ~PreferencesDialog() override;

    bool IsRestartRequired() const;

    /// The name of the page and the name of each option, see clPropertiesPage::GetPropertyNames()
    std::vector<std::pair<wxString, wxString>> GetOptionNames() const;
    /// All the settings with a value
    std::vector<clSettingInfo> GetSettings() const;
    /// Change settings and save them, without showing this window
    void ChangeSettings(std::vector<clSettingsAccess::Change>& changes);
    /// Open the page that has this option, and select the option
    void ShowOption(const wxString& page, const wxString& name);

private:
    struct Page {
        wxString name;
        clPropertiesPage* window = nullptr;
        std::vector<std::unique_ptr<OptionsConfigPage>> parts;
    };

    /// Add a page that is made of one or more parts
    template <typename... Parts>
    void AddPage(const wxString& name)
    {
        Page page;
        page.name = name;
        page.window = new clPropertiesPage(m_book);
        page.window->SetDeferChanges(true);
        page.window->Begin();
        (page.parts.push_back(std::make_unique<Parts>(page.window, m_options)), ...);
        page.window->Finalize();
        m_book->AddPage(page.window, name);
        m_pages.push_back(std::move(page));
    }

    void AddPages();
    void SelectPage(size_t index);
    void DoSave();
    bool HasChanges() const;
    /// Ask what to do with the changes that are not saved. Returns false if the window must stay open
    bool CanClose();

    void OnPageSelected(wxCommandEvent& event);
    void OnSearch(wxCommandEvent& event);
    void OnCharHook(wxKeyEvent& event);
    void OnClose(wxCloseEvent& event);
    void OnButtonOK(wxCommandEvent& event);
    void OnButtonCancel(wxCommandEvent& event);
    void OnButtonApply(wxCommandEvent& event);
    void OnOpenWindow(wxCommandEvent& event);

    OptionsConfigPtr m_options;
    std::vector<Page> m_pages;
    wxSearchCtrl* m_search = nullptr;
    SettingsPageList* m_list = nullptr;
    wxSimplebook* m_book = nullptr; // the last page says that nothing was found
};
