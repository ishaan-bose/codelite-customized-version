//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2014 Eran Ifrah
// file name            : perspectivemanager.cpp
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

#include "perspectivemanager.h"

#include "SecondarySideBar.hpp"
#include "SideBar.hpp"
#include "Theme/clTheme.hpp"
#include "clDockingManager.h"
#include "clStrings.h"
#include "cl_config.h"
#include "debuggerpane.h"
#include "dockablepanemenumanager.h"
#include "editor_config.h"
#include "file_logger.h"
#include "fileutils.h"
#include "frame.h"
#include "globals.h"
#include "macros.h"

#include <wx/aui/framemanager.h>
#include <wx/dir.h>
#include <wx/stdpaths.h>
#include <wx/wupdlock.h>

wxString DEBUG_LAYOUT = wxT("debug.layout");
wxString NORMAL_LAYOUT = wxT("default.layout");

namespace
{
/// Give the focus back to `window`, unless it is hidden by then: the focus would select its tab again
void RestoreFocus(wxWindow* window)
{
    if (window) {
        window->CallAfter([window]() {
            if (window->IsShownOnScreen()) {
                window->SetFocus();
            }
        });
    }
}

/// The size of the window when the layout was saved
wxString LayoutSizeKey(const wxString& name) { return "layout-size/" + name; }

/// The same layout has several names: "Default" and "default.layout". Use one of them everywhere, or two versions of it
/// are kept and the older one can win
wxString NormaliseName(const wxString& name)
{
    wxString result = name.Lower();
    if (!result.empty() && !result.EndsWith(".layout")) {
        result << ".layout";
    }
    return result;
}

const wxString CONFIG_HIDDEN_PANES = "layout/panes-hidden-by-toggle";
} // namespace

PerspectiveManager::PerspectiveManager()
    : m_active(NORMAL_LAYOUT)
    , m_aui(nullptr)
{
    wxString active = EditorConfigST::Get()->GetString(wxT("ActivePerspective"));
    if (active.IsEmpty() == false) {
        m_active = NormaliseName(active);
    }
    for (const wxString& pane : clConfig::Get().Read(CONFIG_HIDDEN_PANES, wxArrayString())) {
        m_panesHiddenByToggle.push_back(pane);
    }
}

PerspectiveManager::~PerspectiveManager()
{
    DisconnectEvents();
    FlushCacheToDisk();
}

void PerspectiveManager::DeleteAllPerspectives()
{
    wxArrayString files;
    wxDir::GetAllFiles(clStandardPaths::Get().GetUserDataDir() + wxT("/config/"), &files, wxT("*.layout"));

    {
        wxLogNull noLog;
        for (size_t i = 0; i < files.GetCount(); i++) {
            clRemoveFile(files.Item(i));
        }
    }
    m_perspectives.clear();
    SetPanesHiddenByToggle({});
}

void PerspectiveManager::LoadPerspective(const wxString& layout_name)
{
    if (layout_name.empty()) {
        clGetManager()->GetDockingManager()->Update();
        return;
    }
    const wxString name = NormaliseName(layout_name);
    // The new layout shows the other panes again: the panel is not maximised any more
    clMainFrame::Get()->GetOutputPane()->SetMaximised(false);
    m_active = name;
    wxString content;
    if (GetPerspective(name, &content)) {
        clDockingManager& docking = clMainFrame::Get()->GetDockingManager();
        docking.EndMaximised();
        docking.LoadPerspective(content);
        // The window can have another size than when the layout was saved: the panes keep their share of it
        const int width = clConfig::Get().Read(LayoutSizeKey(name) + "/width", 0);
        const int height = clConfig::Get().Read(LayoutSizeKey(name) + "/height", 0);
        if (width > 0 && height > 0) {
            docking.SetLayoutSize(wxSize(width, height));
        }
        docking.ScaleForZoom(clConfig::Get().Read(LayoutSizeKey(name) + "/zoom", 0));
        clMainFrame::Get()->GetWorkspacePane()->RestoreWidth();
        clMainFrame::Get()->GetSecondarySideBar()->RestoreWidth();
        m_active = name;
        EditorConfigST::Get()->SetString(wxT("ActivePerspective"), m_active);
    }

    // in case we are loading the debugger perspective, ensure that the debugger panes are visible
    if (name == DEBUG_LAYOUT) {
        DoEnsureDebuggerPanesAreVisible();
    }
    clGetManager()->GetDockingManager()->Update();
}

void PerspectiveManager::SavePerspective(const wxString& name, bool notify)
{
    const wxString pname = NormaliseName(name.empty() ? GetActive() : name);

    // Do not save the size of a maximised panel
    clDockingManager& docking = clMainFrame::Get()->GetDockingManager();
    clMainFrame::Get()->GetOutputPane()->SetMaximised(false);
    wxString currentLayout = docking.SavePerspective();
    clConfig::Get().Write(LayoutSizeKey(pname) + "/width", docking.GetLayoutSize().GetWidth());
    clConfig::Get().Write(LayoutSizeKey(pname) + "/height", docking.GetLayoutSize().GetHeight());
    clConfig::Get().Write(LayoutSizeKey(pname) + "/zoom", clTheme::ScaleDIP(100));
    SetPerspectiveToCache(pname, currentLayout);
    // Not only when CodeLite is closed: it may crash
    FileUtils::WriteFileContent(DoGetPathFromName(pname), currentLayout);
    bool save_required = (m_active != pname);
    m_active = pname;

    if (save_required) {
        EditorConfigST::Get()->SetString(wxT("ActivePerspective"), m_active);
    }

    if (notify) {
        wxCommandEvent evt(wxEVT_REFRESH_PERSPECTIVE_MENU);
        clMainFrame::Get()->GetEventHandler()->AddPendingEvent(evt);
    }
}

wxString PerspectiveManager::DoGetPathFromName(const wxString& name) const
{
    return clStandardPaths::Get().GetUserDataDir() + "/config/" + NormaliseName(name);
}

void PerspectiveManager::SavePerspectiveIfNotExists(const wxString& name)
{
    wxString file = DoGetPathFromName(name);
    if (!wxFileName::FileExists(file)) {
        SavePerspective(name, false);
    }
}

void PerspectiveManager::DoEnsureDebuggerPanesAreVisible() { ShowPane(PANE_DEBUGGER, true); }

void PerspectiveManager::OnPaneClosing(wxAuiManagerEvent& event)
{
    event.Skip();
    CHECK_COND_RET(m_aui);

    wxAuiPaneInfo& pane_info = m_aui->GetPane(PANE_OUTPUT);
    if (pane_info.IsOk() && pane_info.IsShown()) {
        // keep the last perspective where the output view
        // was visible
        m_buildPerspective = m_aui->SavePerspective();
    }
}

void PerspectiveManager::ConnectEvents(wxAuiManager* mgr)
{
    m_aui = mgr;
    CHECK_PTR_RET(mgr);
    CHECK_PTR_RET(mgr->GetFrame());

    mgr->GetFrame()->Bind(wxEVT_AUI_PANE_BUTTON, &PerspectiveManager::OnPaneClosing, this);
    mgr->GetFrame()->Bind(wxEVT_AUI_RENDER, &PerspectiveManager::OnAuiRender, this);
}

void PerspectiveManager::ShowOutputPane(const wxString& tab, bool show, bool take_focus)
{
    if (!ShowPane("Output View", show)) {
        return;
    }

    if (!show) {
        // Make sure we set a focus to something
        auto editor = clGetManager()->GetActiveEditor();
        if (editor)
            editor->GetCtrl()->CallAfter(&wxWindow::SetFocus);
        else {
            auto currentPage = clGetManager()->GetMainNotebook()->GetCurrentPage();
            if (currentPage)
                currentPage->CallAfter(&wxWindow::SetFocus);
        }
        return;
    }

    // show == true
    if (tab.empty()) {
        return;
    }

    auto pane = clMainFrame::Get()->GetOutputPane();
    auto notebook = pane->GetNotebook();

    int index = wxNOT_FOUND;
    for (size_t i = 0; i < notebook->GetPageCount(); ++i) {
        if (notebook->GetPageText(i) == tab) {
            index = i;
            break;
        }
    }

    if (index == wxNOT_FOUND) {
        return;
    }
    wxWindow* old_focus = wxWindow::FindFocus();
    notebook->ChangeSelection(index);
    // set the focus to the selected tab
    if (take_focus) {
        ::SetBestFocus(notebook->GetPage(index));
    } else {
        // On GTK port, wxNotebook::ChangeSelection steals the focus
        // whether we want it or not
        RestoreFocus(old_focus);
    }
}

void PerspectiveManager::ShowSideBar(bool left_sidebar, const wxString& tab, bool show, bool take_focus)
{
    const wxString pane_name = left_sidebar ? PANE_LEFT_SIDEBAR : PANE_RIGHT_SIDEBAR;
    if (!ShowPane(pane_name, show)) {
        return;
    }

    if (!show) {
        // Make sure we set a focus to something
        auto editor = clGetManager()->GetActiveEditor();
        CHECK_PTR_RET(editor);
        editor->GetCtrl()->CallAfter(&wxWindow::SetFocus);
        return;
    }

    // show == true
    if (tab.empty()) {
        return;
    }

    clSideBarCtrl* book{nullptr};
    if (left_sidebar) {
        book = clMainFrame::Get()->GetWorkspacePane()->GetNotebook();
    } else {
        book = clMainFrame::Get()->GetSecondarySideBar()->GetNotebook();
    }

    book->SetCollapsed(false);

    int index = wxNOT_FOUND;
    for (size_t i = 0; i < book->GetPageCount(); ++i) {
        if (book->GetPageText(i) == tab) {
            index = i;
            break;
        }
    }

    if (index == wxNOT_FOUND) {
        return;
    }

    wxWindow* old_focus = wxWindow::FindFocus();
    book->ChangeSelection(index);
    // set the focus to the selected tab
    if (take_focus) {
        ::SetBestFocus(book->GetPage(index));
    } else {
        // On GTK port, wxNotebook::ChangeSelection steals the focus
        // whether we want it or not
        RestoreFocus(old_focus);
    }
}

void PerspectiveManager::DisconnectEvents()
{
    if (m_aui && m_aui->GetFrame()) {
        m_aui->GetFrame()->Unbind(wxEVT_AUI_PANE_BUTTON, &PerspectiveManager::OnPaneClosing, this);
        m_aui->GetFrame()->Unbind(wxEVT_AUI_RENDER, &PerspectiveManager::OnAuiRender, this);
    }
    m_aui = nullptr;
}

void PerspectiveManager::OnAuiRender(wxAuiManagerEvent& event)
{
    event.Skip();
    //    CHECK_PTR_RET(m_aui);
    //    wxString name = GetActive().empty() ? NORMAL_LAYOUT : GetActive();
    //    SavePerspective(GetActive(), false);
}

bool PerspectiveManager::GetPerspective(const wxString& name, wxString* perspective) const
{
    const auto iter = m_perspectives.find(NormaliseName(name));
    if (iter != m_perspectives.end()) {
        *perspective = iter->second;
        return true;
    }

    wxString path = DoGetPathFromName(name);
    if (!wxFileName::FileExists(path)) {
        return false;
    }

    wxString content;
    if (!FileUtils::ReadFileContent(path, content)) {
        clWARNING() << "Failed to read perspective file:" << path << endl;
        return false;
    }
    *perspective = content;
    return true;
}

void PerspectiveManager::SetPerspectiveToCache(const wxString& name, const wxString& content)
{
    m_perspectives.insert_or_assign(NormaliseName(name), content);
}

void PerspectiveManager::FlushCacheToDisk()
{
    for (const auto& [name, value] : m_perspectives) {
        wxString path = DoGetPathFromName(name);
        FileUtils::WriteFileContent(path, value);
        clDEBUG() << "Saving perspective:" << name << "to file:" << path << endl;
    }
}

void PerspectiveManager::DoShowPane(wxAuiPaneInfo& pane_info)
{
    if (pane_info.IsOk() && !pane_info.IsShown() && m_aui && pane_info.best_size != wxDefaultSize) {
        clDockingManager::PrepareToShow(m_aui, pane_info, true);
        pane_info.MinSize(pane_info.best_size); // saved while hiding
        pane_info.Show();
        m_aui->Update();
        pane_info.MinSize(10, 5); // so it can't disappear if undocked
        m_aui->Update();
    }
}

void PerspectiveManager::DoHidePane(wxAuiPaneInfo& pane_info)
{
    if (pane_info.IsOk() && pane_info.IsShown() && m_aui) {
        clDockingManager::PrepareToShow(m_aui, pane_info, false);
        int width = 0;
        int height = 0;
        pane_info.window->GetSize(&width, &height);
        pane_info.BestSize(width, height); // save for later subsequent show
        pane_info.Hide();
        m_aui->Update();
    }
}

bool PerspectiveManager::ShowPane(wxAuiPaneInfo& pane, bool show)
{
    wxWindowUpdateLocker locker{m_aui->GetManagedWindow()};
    if (!show) {
        DoHidePane(pane);
    } else {
        DoShowPane(pane);
    }
    return true;
}

bool PerspectiveManager::ShowPane(const wxString& pane, bool show)
{
    CHECK_PTR_RET_FALSE(m_aui);

    wxAuiPaneInfo& aui_pane_info = m_aui->GetPane(pane);
    CHECK_COND_RET_FALSE(aui_pane_info.IsOk());
    return ShowPane(aui_pane_info, show);
}

bool PerspectiveManager::IsPaneVisible(const wxString& name) const
{
    CHECK_PTR_RET_FALSE(m_aui);
    wxAuiPaneInfo& aui_pane_info = m_aui->GetPane(name);
    return aui_pane_info.IsOk() && aui_pane_info.IsShown();
}

namespace
{
/// The panes that ToggleMainPanes() controls
std::vector<wxString> GetMainPanes() { return {PANE_LEFT_SIDEBAR, PANE_RIGHT_SIDEBAR, PANE_OUTPUT}; }
} // namespace

bool PerspectiveManager::HasContent(const wxString& pane) const
{
    if (pane == PANE_LEFT_SIDEBAR) {
        return clMainFrame::Get()->GetWorkspacePane()->GetNotebook()->GetPageCount() > 0;
    }
    if (pane == PANE_RIGHT_SIDEBAR) {
        return clMainFrame::Get()->GetSecondarySideBar()->GetNotebook()->GetPageCount() > 0;
    }
    return true;
}

void PerspectiveManager::SetPanesHiddenByToggle(const std::vector<wxString>& panes)
{
    m_panesHiddenByToggle = panes;
    wxArrayString names;
    for (const wxString& pane : panes) {
        names.Add(pane);
    }
    clConfig::Get().Write(CONFIG_HIDDEN_PANES, names);
}

void PerspectiveManager::ToggleMainPanes()
{
    CHECK_PTR_RET(m_aui);

    const std::vector<wxString> mainPanes = GetMainPanes();
    auto set_visible = [this](const wxString& pane, bool show) {
        if (pane == PANE_LEFT_SIDEBAR) {
            ShowSideBar(true, wxEmptyString, show, false);
        } else if (pane == PANE_RIGHT_SIDEBAR) {
            ShowSideBar(false, wxEmptyString, show, false);
        } else {
            ShowOutputPane(wxEmptyString, show, false);
        }
    };

    std::vector<wxString> visiblePanes;
    for (const wxString& pane : mainPanes) {
        if (IsPaneVisible(pane)) {
            visiblePanes.push_back(pane);
        }
    }

    wxWindowUpdateLocker locker{m_aui->GetManagedWindow()};
    if (!visiblePanes.empty()) {
        // Remember what is visible now, and hide all the panes
        SetPanesHiddenByToggle(visiblePanes);
        for (const wxString& pane : visiblePanes) {
            set_visible(pane, false);
        }
    } else {
        // Restore the panes that we hid. If we did not hide anything, show all of them. Not the empty ones
        const auto is_empty = [this](const wxString& pane) { return !HasContent(pane); };
        std::vector<wxString> panesToShow = m_panesHiddenByToggle;
        std::erase_if(panesToShow, is_empty);
        if (panesToShow.empty()) {
            panesToShow = mainPanes;
            std::erase_if(panesToShow, is_empty);
        }
        SetPanesHiddenByToggle({});
        for (const wxString& pane : panesToShow) {
            set_visible(pane, true);
        }
    }
}

bool PerspectiveManager::AreMainPanesHidden() const
{
    CHECK_PTR_RET_FALSE(m_aui);
    for (const wxString& pane : GetMainPanes()) {
        if (IsPaneVisible(pane)) {
            return false;
        }
    }
    return true;
}
