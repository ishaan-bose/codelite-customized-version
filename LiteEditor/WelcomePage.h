//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2013 by Eran Ifrah
// file name            : WelcomePage.h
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

#include "wxcrafter.hpp"

#include <map>
#include <memory>
#include <vector>

class DataViewTypeHelper;
class clLinkButton;
class wxChoice;
class wxPanel;
class wxSizer;

enum class WorkspaceSource {
    BUILTIN,
    PLUGIN,
    FOLDER,
};

struct WelcomePageItemData {
    WorkspaceSource type = WorkspaceSource::BUILTIN;
    wxString path;
    wxString account; // for remote workspaces
    wxString name;
    wxString workspace_type;
    int image_index = wxNOT_FOUND;
};

class WelcomePage : public WelcomePageBase
{
public:
    WelcomePage(wxWindow* parent);
    ~WelcomePage() override;
    bool Show(bool show = true) override;
    wxWindow* GetList() { return m_dvTreeCtrlWorkspaces; }
    void SelectSomething();
    void GrabFocus();

protected:
    void OnCloseButtonClicked(wxCommandEvent& event) override;
    /// The left side: the first steps, the look and the keyboard. The right side: the list of the base class
    void CreateContent();
    /// The large button for a new C++ project, and what is good about it
    void AddNewProject(wxSizer* sizer);
    void AddBeginnerQuestion(wxSizer* sizer);
    void UpdateColours();
    void UpdateChoices();
    void OnShortcutsUpdated(clCommandEvent& event);
    void OnColoursSelected(wxCommandEvent& event);
    void OnKeyboardSelected(wxCommandEvent& event);
    /// Use the shortcuts of this keymap. Asks first when the user has own shortcuts
    void LoadKeymap(const wxString& preset);
    void OnWorkspaceActivated(wxDataViewEvent& event) override;
    void UpdateRecentWorkspaces();
    /// Sort `m_items` by the current sort column and fill the list. Each row keeps the index of its data in `m_items`
    void PopulateList();
    void OnColumnHeaderClick(wxDataViewEvent& event);
    const WelcomePageItemData* GetWorkspaceItemData(const wxDataViewItem& item) const;
    void OpenBuiltinWorkspace(const WelcomePageItemData* cd);
    void OpenPluginWorkspace(const WelcomePageItemData* cd);
    void DoSomethingSomething();
    void OnSize(wxSizeEvent& event) override;
    void OnThemeChanged(clCommandEvent& e);

    wxPanel* m_content = nullptr;
    wxWindow* m_newProject = nullptr;
    wxPanel* m_question = nullptr; // "New to C++?", until it is answered
    wxChoice* m_coloursChoice = nullptr;
    wxChoice* m_keyboardChoice = nullptr;
    std::vector<WelcomePageItemData> m_items;
    int m_sortColumn = wxNOT_FOUND; // wxNOT_FOUND: keep the original order
    bool m_sortAscending = true;
    std::unique_ptr<DataViewTypeHelper> m_typeHelper;
};

wxDECLARE_EVENT(wxEVT_WELCOMEPAGE_CLOSE_BUTTON_CLICKED, clCommandEvent);
