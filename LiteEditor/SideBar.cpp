//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : workspace_pane.cpp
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
#include "SideBar.hpp"

#include "SearchView.hpp"
#include "SecondarySideBar.hpp"
#include "Theme/clTheme.hpp"
#include "clProjectLibraries.hpp"
#include "clWorkspaceView.h"
#include "cl_config.h"
#include "codelite_events.h"
#include "editor_config.h"
#include "event_notifier.h"
#include "fileexplorer.h"
#include "frame.h"
#include "globals.h"
#include "openwindowspanel.h"
#include "pluginmanager.h"
#include "workspacetab.h"

#include <wx/app.h>
#include <wx/gauge.h>
#include <wx/menu.h>
#include <wx/sizer.h>
#include <wx/weakref.h>
#include <wx/wupdlock.h>
#include <wx/xrc/xmlres.h>

#ifdef __WXGTK20__
// We need this ugly hack to workaround a gtk2-wxGTK name-clash
// See http://trac.wxwidgets.org/ticket/10883
#define GSocket GlibGSocket
#include <gtk/gtk.h>
#undef GSocket
#endif

#define VIEW_NAME "Workspace View"
#define SECONDARY_VIEW_NAME "Secondary Sidebar"

namespace
{
wxString WorkspaceLabel() { return _("Workspace"); }
wxString ExplorerLabel() { return _("Explorer"); }
wxString TabsLabel() { return _("Tabs"); }
wxString LibrariesLabel() { return _("Libraries"); }
const wxString kConfigCollapsed = "sidebar/collapsed";
const wxString kConfigWidth = "sidebar/width-without-zoom"; // before it was collapsed
} // namespace

SideBar::SideBar(wxWindow* parent, const wxString& caption, wxAuiManager* mgr, long style)
    : m_caption(caption)
    , m_mgr(mgr)
{
    if (!wxPanel::Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, style)) {
        return;
    }
    SetBackgroundColour(clSystemSettings::GetDefaultPanelColour());
    CreateGUIControls();
    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &SideBar::OnInitDone, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &SideBar::OnSettingsChanged, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, [this, self = wxWeakRef<wxWindow>(this)](clCommandEvent& e) {
        e.Skip();
        if (!self) {
            // This window was deleted
            return;
        }
        SetBackgroundColour(clSystemSettings::GetDefaultPanelColour());
        Refresh();
    });
}

SideBar::~SideBar()
{
    EventNotifier::Get()->Unbind(wxEVT_INIT_DONE, &SideBar::OnInitDone, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &SideBar::OnSettingsChanged, this);
}

#define IS_DETACHED(name) (detachedPanes.Index(name) != wxNOT_FOUND) ? true : false

void SideBar::CreateGUIControls()
{
    wxBoxSizer* mainSizer = new wxBoxSizer(wxVERTICAL);
    SetSizer(mainSizer);

    long style = 0;
    if (EditorConfigST::Get()->GetOptions()->GetWorkspaceTabsDirection() == wxRIGHT) {
        style = wxBK_RIGHT;
    }

    m_book = new clSideBarCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, style);
    m_book->Bind(wxEVT_SIDEBAR_CONTEXT_MENU, &SideBar::OnContextMenu, this);
    m_book->Bind(wxEVT_SIDEBAR_COLLAPSED, &SideBar::OnCollapsed, this);
    m_book->Bind(wxEVT_SIDEBAR_STRIP_RESIZED, [this](clCommandEvent&) { RestoreWidth(); });
    m_book->Bind(wxEVT_SIDEBAR_PAGE_DRAGGED_OUT, &SideBar::OnPageDraggedOut, this);

    // Calculate the widest tab (the one with the 'Workspace' label)
    int xx, yy;
    wxFont fnt = clTheme::UIFont();
    wxWindow::GetTextExtent(WorkspaceLabel(), &xx, &yy, nullptr, nullptr, &fnt);

    mainSizer->Add(m_book, 1, wxEXPAND | wxALL, 0);

    // Add the parsing progress controls
    m_staticText = new wxStaticText(this, wxID_ANY, _("Parsing workspace..."));
    mainSizer->Add(m_staticText, 0, wxEXPAND | wxALL, 2);

    m_parsingProgress =
        new wxGauge(this, wxID_ANY, 100, wxDefaultPosition, wxSize(-1, 15), wxGA_HORIZONTAL | wxGA_SMOOTH);
    mainSizer->Add(m_parsingProgress, 0, wxEXPAND | wxALL, 1);
    m_parsingProgress->Hide();
    m_staticText->Hide();

    // the IManager instance
    IManager* mgr = PluginManager::Get();

    m_workspaceTab = new WorkspaceTab(m_book, WorkspaceLabel());
    m_book->AddPage(m_workspaceTab, WorkspaceLabel(), "workspace-button", true);

    m_tabs.emplace(WorkspaceLabel(), Tab(WorkspaceLabel(), m_workspaceTab));
    mgr->AddWorkspaceTab(WorkspaceLabel());

    // Add the explorer tab
    m_explorer = new FileExplorer(m_book, ExplorerLabel());
    m_book->AddPage(m_explorer, ExplorerLabel(), "file-explorer-button", false);

    m_tabs.emplace(ExplorerLabel(), Tab(ExplorerLabel(), m_explorer));
    mgr->AddWorkspaceTab(ExplorerLabel());

    // Add the search tab
    m_searchView = new SearchView(m_book);
    m_book->AddPage(m_searchView, SearchView::GetViewName(), "find", false);

    m_tabs.emplace(SearchView::GetViewName(), Tab(SearchView::GetViewName(), m_searchView));
    mgr->AddWorkspaceTab(SearchView::GetViewName());

    // Add the "File Explorer" view to the list of files managed by the workspace-view
    m_workspaceTab->GetView()->AddPage(m_explorer, ExplorerLabel(), false);

    // Add the Open Windows Panel (Tabs)
    // #ifndef __WXOSX__
    m_openWindowsPane = new OpenWindowsPanel(m_book, TabsLabel());
    m_book->AddPage(m_openWindowsPane, TabsLabel(), "tabs-button");

    m_tabs.emplace(TabsLabel(), Tab(TabsLabel(), m_openWindowsPane));
    mgr->AddWorkspaceTab(TabsLabel());
    // #endif

    // Add the libraries of the project
    auto* libraries = new clLibrariesPanel(m_book);
    m_book->AddPage(libraries, LibrariesLabel(), "libraries-button");
    m_tabs.emplace(LibrariesLabel(), Tab(LibrariesLabel(), libraries));
    mgr->AddWorkspaceTab(LibrariesLabel());

    if (m_book->GetPageCount() > 0) {
        m_book->SetSelection((size_t)0);
    }
    // A click on the Search icon: the user wants to type what to look for
    m_book->Bind(wxEVT_SIDEBAR_SELECTION_CHANGED, [this](clCommandEvent& event) {
        event.Skip();
        if (event.GetString() == SearchView::GetViewName()) {
            m_searchView->FocusFindBox();
        }
    });
    m_mgr->Update();
}

void SideBar::ClearProgress()
{
    m_parsingProgress->SetValue(0);
    m_parsingProgress->Hide();

    m_staticText->SetLabel(_("Parsing workspace..."));
    m_staticText->Hide();
    Layout();
}

void SideBar::UpdateProgress(int val)
{
    if (m_parsingProgress->IsShown() == false) {
        m_parsingProgress->Show();
        m_staticText->Show();
        Layout();
    }

    m_staticText->SetLabel(wxString::Format(_("Parsing workspace: %d%% completed"), val));
    m_parsingProgress->SetValue(val);
    m_parsingProgress->Update();
}

void SideBar::ApplySavedTabOrder(bool update_ui) const
{
    wxWindowUpdateLocker locker{m_book};
    wxArrayString tabs;
    int index = -1;
    if (!clConfig::Get().GetWorkspaceTabOrder(tabs, index))
        return;

    for (size_t i = 0; i < tabs.size(); ++i) {
        m_book->MovePageToIndex(tabs[i], i);
    }

    if (update_ui) {
        m_mgr->Update();
    }
}

void SideBar::SaveWorkspaceViewTabOrder() const
{
    wxArrayString panes;
    panes.reserve(m_book->GetPageCount());

    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        panes.Add(m_book->GetPageText(i));
    }
    clConfig::Get().SetWorkspaceTabOrder(panes, m_book->GetSelection());
}

bool SideBar::IsTabVisible(int flag)
{
    wxWindow* win(nullptr);
    wxString title;

    switch (flag) {
    case View_Show_Workspace_Tab:
        title = WorkspaceLabel();
        win = m_workspaceTab;
        break;
    case View_Show_Explorer_Tab:
        title = ExplorerLabel();
        win = m_explorer;
        break;
#ifndef __WXOSX__
    case View_Show_Tabs_Tab:
        title = TabsLabel();
        win = m_openWindowsPane;
        break;
#endif
    }

    if (!win || title.IsEmpty())
        return false;

    // if the control exists in the notebook, return true
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        if (m_book->GetPageText(i) == title) {
            return true;
        }
    }
    return win && win->IsShown();
}

void SideBar::OnInitDone(wxCommandEvent& event)
{
    event.Skip();
    if (m_book->GetPageCount() == 0) {
        return;
    }
    m_book->Realize();

    // Move tabs to the secondary bar if needed
    MoveToSecondarySideBar();
    m_book->SetCollapsed(clConfig::Get().Read(kConfigCollapsed, false));
    m_secondarySideBar->RestoreCollapsed();
}

void SideBar::SelectTab(const wxString& tabTitle)
{
    for (size_t i = 0; i < m_book->GetPageCount(); i++) {
        if (m_book->GetPageText(i) == tabTitle) {
            // requested to add a page which already exists
            m_book->SetSelection(i);
        }
    }
}

void SideBar::OnSettingsChanged(wxCommandEvent& event)
{
    event.Skip();

    auto direction = EditorConfigST::Get()->GetOptions()->GetWorkspaceTabsDirection();
    m_book->SetButtonPosition(direction);
    m_book->Realize();
}

void SideBar::ShowTab(const wxString& name, bool show)
{
    clCommandEvent show_event(wxEVT_SHOW_WORKSPACE_TAB);
    show_event.SetString(name);
    show_event.SetSelected(show);
    EventNotifier::Get()->ProcessEvent(show_event);
}

void SideBar::OnContextMenu(clContextMenuEvent& event)
{
    wxMenu menu;
    menu.Append(XRCID("sidebar-detach-tab"), _("Move to secondary sidebar"));

    int pos = event.GetSelection();
    menu.Bind(
        wxEVT_MENU,
        [pos, this](wxCommandEvent& e) {
            wxUnusedVar(e);
            MoveToSecondarySideBar(pos);
            clGetManager()->ShowPane(SECONDARY_VIEW_NAME, true);
        },
        XRCID("sidebar-detach-tab"));
    menu.Append(XRCID("sidebar-reset-order"), _("Reset order"));
    menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { m_book->ResetOrder(); }, XRCID("sidebar-reset-order"));
    m_book->PopupMenu(&menu);
}

void SideBar::SetSecondarySideBar(SecondarySideBar* ssb)
{
    m_secondarySideBar = ssb;
    m_book->SetOtherSideBar(ssb->GetNotebook(), wxRIGHT);
    ssb->GetNotebook()->SetOtherSideBar(m_book, wxLEFT);
}

void SideBar::OnPageDraggedOut(clCommandEvent& event)
{
    const int pos = m_book->GetPageIndex(event.GetString());
    if (pos != wxNOT_FOUND) {
        MoveToSecondarySideBar(pos);
        m_secondarySideBar->GetNotebook()->MovePageToIndex(event.GetString(), event.GetInt());
        clGetManager()->ShowPane(SECONDARY_VIEW_NAME, true);
    }
}

void SideBar::OnCollapsed(clCommandEvent& event)
{
    clConfig::Get().Write(kConfigCollapsed, event.IsSelected());
    if (event.IsSelected() && GetSize().GetWidth() > m_book->GetStripWidth()) {
        clConfig::Get().Write(kConfigWidth, GetSize().GetWidth() * 100 / clTheme::Scale(100));
    }
    RestoreWidth();
}

void SideBar::RestoreWidth()
{
    clDockingManager& docking = clMainFrame::Get()->GetDockingManager();
    if (m_book->IsCollapsed()) {
        docking.CollapsePane(this, m_book->GetStripWidth());
    } else if (!docking.GetPane(this).IsResizable()) {
        // The layout was saved while the side bar was collapsed
        docking.ExpandPane(this, clTheme::Scale(clConfig::Get().Read(kConfigWidth, kDefaultWidth)));
    }
}

void SideBar::MoveToSecondarySideBar(int pos)
{
    wxString label = m_book->GetPageText(pos);
    wxString bmp = m_book->GetPageBitmap(pos);
    wxWindow* win = m_book->GetPage(pos);

    m_book->RemovePage(pos);
    m_book->GetSizer()->Layout();

    // add it to the right side bar
    m_secondarySideBar->AddPage(win, bmp, label);

    if (m_book->GetPageCount() == 0) {
        // hide the sidebar
        clGetManager()->ShowPane(VIEW_NAME, false);
    }
}

void SideBar::MoveToSecondarySideBar()
{
    auto secondary_tabs = clConfig::Get().Read("secondary_side_bar.tabs", wxArrayString{});
    if (secondary_tabs.empty()) {
        clGetManager()->ShowPane(SECONDARY_VIEW_NAME, false);
        return;
    }

    for (const auto& tab_label : secondary_tabs) {
        int pos = m_book->GetPageIndex(tab_label);
        if (pos == wxNOT_FOUND) {
            continue;
        }
        MoveToSecondarySideBar(pos);
    }
    auto selection = clConfig::Get().Read("secondary_side_bar.selection", 0);
    m_secondarySideBar->SetSelection(selection);
}

void SideBar::AddPage(wxWindow* win, const wxString& bmpname, const wxString& label, bool selected)
{
    m_book->AddPage(win, label, bmpname, selected);
    m_book->GetSizer()->Layout();
    clGetManager()->ShowPane(VIEW_NAME, true);
}

void SideBar::GrabFocus() { m_book->GetToolBar()->CallAfter(&SideBarToolBar::SetFocus); }
