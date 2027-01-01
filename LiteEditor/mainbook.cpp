//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : mainbook.cpp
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
#include "mainbook.h"

#include "FindBar.h"
#include "Keyboard/clKeyboardManager.h"
#include "LSP/LSPManager.hpp"
#include "MarkdownEditor.hpp"
#include "WelcomePage.h"
#include "aui/clAuiBookSerialiser.hpp"
#include "clEditorFromPage.hpp"
#include "clFileSystemWatcher.h"
#include "clIdleEventThrottler.hpp"
#include "clImageViewer.h"
#include "clSFTPManager.hpp"
#include "clSystemSettings.h"
#include "clWorkspaceManager.h"
#include "cl_defs.h"
#include "editor_config.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "filechecklist.h"
#include "fileutils.h"
#include "findreplacedlg.h"
#include "frame.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "macros.h"
#include "manager.h"
#include "resources/clXmlResource.hpp"

#include <algorithm>
#include <iterator>
#include <set>
#include <unordered_map>
#include <wx/bitmap.h>
#include <wx/dcclient.h>
#include <wx/wupdlock.h>

// The split of the editor is kept in the session (wxWidgets can save it since 3.3)
#define CL_SAVE_EDITOR_SPLIT (MAINBOOK_AUIBOOK && wxCHECK_VERSION(3, 3, 0))

#if CL_SAVE_EDITOR_SPLIT
namespace
{
/// Translate the page numbers of one group of tabs. Pages without a new number are left out
void RenumberPages(wxAuiTabLayoutInfo& tab, const std::vector<int>& numbers)
{
    const auto renumber = [&numbers](int page) {
        return page >= 0 && page < static_cast<int>(numbers.size()) ? numbers[page] : wxNOT_FOUND;
    };
    for (std::vector<int>* pages : {&tab.pages, &tab.pinned}) {
        std::vector<int> result;
        for (int page : *pages) {
            if (renumber(page) != wxNOT_FOUND) {
                result.push_back(renumber(page));
            }
        }
        pages->swap(result);
    }
}

/// Saves the split with the page numbers of the session instead of those of the notebook. wxWidgets versions do not
/// agree on what `active` counts, so it is written here: the session number of the page that the group shows
class SessionSplitSaver : public clAuiSerializer
{
public:
    SessionSplitSaver(const std::vector<int>& numbers, const std::set<int>& shown)
        : m_numbers(numbers)
        , m_shown(shown)
    {
    }

    void SaveNotebookTabControl(const wxAuiTabLayoutInfo& tab) override
    {
        wxAuiTabLayoutInfo copy = tab;
        RenumberPages(copy, m_numbers);
        copy.active = 0;
        for (int page : copy.pages) {
            if (m_shown.count(page)) {
                copy.active = page;
            }
        }
        // A group can be left without pages, for example when it only has the Welcome page
        if (!copy.pages.empty()) {
            clAuiSerializer::SaveNotebookTabControl(copy);
        }
    }

private:
    const std::vector<int>& m_numbers;
    const std::set<int>& m_shown;
};

/// The reverse: from the page numbers of the session to those of the notebook after the files were opened again
class SessionSplitLoader : public clAuiDeserializer
{
public:
    SessionSplitLoader(const wxString& xml, const std::vector<int>& numbers)
        : clAuiDeserializer(xml)
        , m_numbers(numbers)
    {
    }

    std::vector<wxAuiTabLayoutInfo> LoadNotebookTabs(const wxString& name) override
    {
        std::vector<wxAuiTabLayoutInfo> result;
        bool has_main_group = false;
        for (wxAuiTabLayoutInfo& tab : clAuiDeserializer::LoadNotebookTabs(name)) {
            RenumberPages(tab, m_numbers);
            if (tab.pages.empty()) {
                // All its files are gone
                continue;
            }
            const int active = tab.active >= 0 && tab.active < static_cast<int>(m_numbers.size())
                                   ? m_numbers[tab.active]
                                   : wxNOT_FOUND;
            if (active != wxNOT_FOUND) {
                shown.push_back(active);
            }
            // For wxWidgets: the caller shows the right page afterwards
            tab.active = 0;
            has_main_group = has_main_group || tab.dock_direction == wxAUI_DOCK_CENTER;
            result.push_back(tab);
        }
        // Without the group in the middle, or with it alone, there is no split to make
        if (!has_main_group || result.size() < 2) {
            result.clear();
        }
        return result;
    }

    /// After LoadNotebookTabs(): the page of the notebook that each group shows
    std::vector<int> shown;

private:
    const std::vector<int>& m_numbers;
};
} // namespace
#endif

#if wxHAS_MINIMAP

#include "clSTCHelper.hpp"

class MyMiniMap : public clStyledTextCtrlMiniMap
{
public:
    MyMiniMap(wxWindow* parent, wxStyledTextCtrl* edit)
        : clStyledTextCtrlMiniMap(parent, edit, wxID_ANY, wxDefaultPosition, wxSize(1, 1))
        , m_edit(edit)
    {
        clSTCHelper::CopySettingsFrom(m_edit, this);

        // Set some bookmark colours.
        int marker = wxSTC_MARK_BOOKMARK;
        for (size_t bmt = smt_FIRST_BMK_TYPE; bmt <= smt_LAST_BMK_TYPE; ++bmt) {
            MarkerDefine(bmt, marker);
            MarkerSetBackground(bmt, *wxGREEN);
            MarkerSetForeground(bmt, *wxGREEN);
        }

        // all bookmarks
        for (size_t bmt = smt_FIRST_BMK_TYPE; bmt <= smt_line_marker; ++bmt) {
            MarkerSetAlpha(bmt, 30);
        }

        // Breakpoints
        for (size_t bmt = smt_FIRST_BP_TYPE; bmt <= smt_LAST_BP_TYPE; ++bmt) {
            MarkerSetBackground(smt_breakpoint, "RED");
            MarkerSetAlpha(smt_breakpoint, 30);
        }

        MarkerDefine(smt_warning, wxSTC_MARK_SHORTARROW);
        MarkerSetForeground(smt_error, wxColor(128, 128, 0));
        MarkerSetBackground(smt_warning, wxColor(255, 215, 0));
        MarkerSetAlpha(smt_warning, 80);

        MarkerDefine(smt_error, wxSTC_MARK_SHORTARROW);
        MarkerSetForeground(smt_error, wxColor(128, 0, 0));
        MarkerSetBackground(smt_error, wxColor(255, 0, 0));
        MarkerSetAlpha(smt_error, 80);

        // The map has no margins, so a marker colours the whole line. Hide the ones that are only margin icons
        for (int marker_id : {smt_run_main,
                              smt_logpoint,
                              smt_logpoint_disabled,
                              smt_hover_breakpoint,
                              smt_light_bulb,
                              smt_light_bulb_fix,
                              smt_git_added,
                              smt_git_modified,
                              smt_git_deleted}) {
            MarkerDefine(marker_id, wxSTC_MARK_EMPTY);
        }

        SetClientData(m_edit);
        Bind(wxEVT_SET_FOCUS, &MyMiniMap::OnSetFocus, this);
        Bind(wxEVT_MOUSEWHEEL, [this](wxMouseEvent& e) {
            e.Skip(false);
            m_edit->GetEventHandler()->ProcessEvent(e);
        });
    }

    ~MyMiniMap() override
    {
        Unbind(wxEVT_SET_FOCUS, &MyMiniMap::OnSetFocus, this);
        m_edit = nullptr;
    }

    // The map never takes the focus when asked to. wxSimplebook gives the focus to the page that it shows, and
    // OnSetFocus() would send it back to the editor later. That moves the focus to an editor that may no longer be the
    // current page, and wxAuiNotebook then selects its page: the page change shows another map, and so on, forever
    // (seen when renaming a symbol, which opens several editors)
    void SetFocus() override {}
    bool AcceptsFocus() const override { return false; }
    bool AcceptsFocusFromKeyboard() const override { return false; }

private:
    void OnSetFocus(wxFocusEvent& event)
    {
        if (event.GetWindow() == m_edit) {
            m_edit->CallAfter(&wxStyledTextCtrl::SetFocus);
        } else {
            event.Skip();
        }
    }

    wxStyledTextCtrl* m_edit{nullptr};
};
#endif

namespace
{
wxString create_platform_filepath(const wxString& fullpath)
{
#ifdef __WXMSW__
    wxString fixed_path = fullpath.Lower();
    fixed_path.Replace("\\", "/");
    return fixed_path;
#else
    return fullpath;
#endif
}

int FrameTimerId = wxNewId();
// return the wxBORDER_SIMPLE that matches the current application theme
wxBorder get_border_simple_theme_aware_bit()
{
#if defined(__WXMSW__)
    if (clSystemSettings::GetAppearance().IsDark()) {
        return wxBORDER_SIMPLE;
    } else {
        return wxBORDER_THEME;
    }
#elif defined(__WXMAC__)
    return wxBORDER_NONE;
#else
    return wxBORDER_DEFAULT;
#endif
} // get_border_simple_theme_aware_bit

/// Sets the flag to `true` for the lifetime of this object and sets it back to `false` when leaving the scope
class RestoringSessionLocker
{
public:
    explicit RestoringSessionLocker(bool& flag)
        : m_flag(flag)
    {
        m_flag = true;
    }
    ~RestoringSessionLocker() { m_flag = false; }

    RestoringSessionLocker(const RestoringSessionLocker&) = delete;
    RestoringSessionLocker& operator=(const RestoringSessionLocker&) = delete;

private:
    bool& m_flag;
};
} // namespace

#ifdef __WXMSW__
namespace
{
/// Without pages, nothing paints the area of the notebook on Windows: it keeps showing whatever was there before, such
/// as a copy of the bottom panel. Pushed on top of the handlers of the notebook, since its wxAuiManager swallows the
/// event
class EmptyNotebookPainter : public wxEvtHandler
{
public:
    explicit EmptyNotebookPainter(wxBookCtrlBase* book)
        : m_book(book)
    {
        Bind(wxEVT_PAINT, &EmptyNotebookPainter::OnPaint, this);
    }

private:
    void OnPaint(wxPaintEvent& event)
    {
        if (m_book->GetPageCount() != 0) {
            event.Skip();
            return;
        }
        wxPaintDC dc(m_book);
        dc.SetBackground(clSystemSettings::GetDefaultPanelColour());
        dc.Clear();
    }

    wxBookCtrlBase* m_book = nullptr;
};

#if wxCHECK_VERSION(3, 3, 0)
/// wxAuiTabCtrl paints nothing when it has no tab, and Windows then shows a black row
void PaintWhenEmpty(wxAuiTabCtrl* tabs)
{
    tabs->Bind(wxEVT_PAINT, [tabs](wxPaintEvent& event) {
        if (tabs->GetPageCount() != 0) {
            event.Skip();
            return;
        }
        wxPaintDC dc(tabs);
        dc.SetBackground(clSystemSettings::GetDefaultPanelColour());
        dc.Clear();
    });
}
#endif
} // namespace
#endif

MainBook::MainBook(wxWindow* parent)
{
    wxPanel::Create(
        parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, get_border_simple_theme_aware_bit() | wxTAB_TRAVERSAL);
    Hide();
#if wxHAS_MINIMAP
    m_showMiniMap = clConfig::Get().Read("mainbook.show_minimap", m_showMiniMap);
#endif
    CreateGuiControls();
    ConnectEvents();
    m_localHistory = std::make_unique<clLocalHistory>();
}

void MainBook::CreateGuiControls()
{
    wxBoxSizer* sz = new wxBoxSizer(wxVERTICAL);
    SetSizer(sz);
    long style = kNotebook_NewButton | kNotebook_AllowDnD | kNotebook_CloseButtonOnActiveTab |
                 kNotebook_ShowFileListButton | kNotebook_EnableNavigationEvent | kNotebook_MouseMiddleClickClosesTab;
    if (!EditorConfigST::Get()->GetOptions()->IsTabHasXButton()) {
        style &= ~kNotebook_CloseButtonOnActiveTab;
    }

#if wxHAS_MINIMAP
    m_mainView = new wxPanel(this, wxID_ANY);
    GetSizer()->Add(m_mainView, wxSizerFlags(1).Expand().Border(wxALL, 0));

    m_mainView->SetSizer(new wxBoxSizer(wxHORIZONTAL));
    m_book = new MainNotebook(m_mainView, wxID_ANY, wxDefaultPosition, wxDefaultSize, style);
    m_miniMapsBook = new wxSimplebook(m_mainView);
    m_miniMapsBook->SetSize(FromDIP(wxSize(200, -1)));
    m_miniMapsBook->SetSizeHints(FromDIP(wxSize(200, -1)));
    m_mainView->GetSizer()->Add(m_book, wxSizerFlags(1).Expand().Border(wxALL, 0));
    m_mainView->GetSizer()->Add(m_miniMapsBook, wxSizerFlags(0).Expand().Border(wxALL, 0));
#else
    // load the notebook style from the configuration settings
    m_book = new MainNotebook(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, style);
    sz->Add(m_book, 1, wxEXPAND);
#endif

#if MAINBOOK_AUIBOOK
    m_book->SetCanHaveCloseButton(true);
#endif
#ifdef __WXMSW__
    m_emptyPainter = std::make_unique<EmptyNotebookPainter>(m_book);
    m_book->PushEventHandler(m_emptyPainter.get());
#if MAINBOOK_AUIBOOK && wxCHECK_VERSION(3, 3, 0)
    // The notebook destroys its tab row with the last page and creates a new one later
    m_book->Bind(wxEVT_CREATE, [this](wxWindowCreateEvent& event) {
        event.Skip();
        // The event is sent from inside the constructor: look at the class of the window after it
        CallAfter([window = wxWeakRef<wxWindow>(event.GetWindow())]() {
            if (auto* tabs = dynamic_cast<wxAuiTabCtrl*>(window.get())) {
                PaintWhenEmpty(tabs);
                tabs->Refresh();
            }
        });
    });
    for (wxAuiTabCtrl* tabs : m_book->GetAllTabCtrls()) {
        PaintWhenEmpty(tabs);
    }
#endif
#endif
    sz->Layout();
}

void MainBook::ConnectEvents()
{
    m_book->Bind(wxEVT_BOOK_PAGE_CLOSING, &MainBook::OnPageClosing, this);
    m_book->Bind(wxEVT_BOOK_PAGE_CLOSED, &MainBook::OnPageClosed, this);
    m_book->Bind(wxEVT_BOOK_PAGE_CHANGED, &MainBook::OnPageChanged, this);
    m_book->Bind(wxEVT_BOOK_PAGE_CHANGING, &MainBook::OnPageChanging, this);
    m_book->Bind(wxEVT_BOOK_PAGE_CLOSE_BUTTON, &MainBook::OnClosePage, this);
    m_book->Bind(wxEVT_BOOK_NEW_PAGE, &MainBook::OnMouseDClick, this);
    m_book->Bind(wxEVT_BOOK_TAB_DCLICKED, &MainBook::OnTabDClicked, this);
    m_book->Bind(wxEVT_BOOK_TAB_MOVED, &MainBook::OnTabMoved, this);
    m_book->Bind(wxEVT_BOOK_TAB_CONTEXT_MENU, &MainBook::OnTabLabelContextMenu, this);

    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_LOADED, &MainBook::OnWorkspaceLoaded, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_CLOSED, &MainBook::OnWorkspaceClosed, this);
    EventNotifier::Get()->Bind(wxEVT_PROJ_FILE_ADDED, &MainBook::OnProjectFileAdded, this);
    EventNotifier::Get()->Bind(wxEVT_PROJ_FILE_REMOVED, &MainBook::OnProjectFileRemoved, this);
    EventNotifier::Get()->Bind(wxEVT_DEBUG_ENDED, &MainBook::OnDebugEnded, this);
    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &MainBook::OnInitDone, this);

    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &MainBook::OnThemeChanged, this);
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &MainBook::OnBitmapsUpdated, this);
    EventNotifier::Get()->Bind(wxEVT_PATH_MOVED, &MainBook::OnPathMoved, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &MainBook::OnEditorSettingsChanged, this);
    EventNotifier::Get()->Bind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &MainBook::OnColoursAndFontsChanged, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_SETTINGS_CHANGED, &MainBook::OnSettingsChanged, this);

    EventNotifier::Get()->Bind(wxEVT_EDITOR_MODIFIED, &MainBook::OnEditorModified, this);
    EventNotifier::Get()->Bind(wxEVT_FILE_SAVED, &MainBook::OnEditorSaved, this);
    // we handle a "load file" as if the file was saved
    EventNotifier::Get()->Bind(wxEVT_FILE_LOADED, &MainBook::OnEditorSaved, this);
    EventNotifier::Get()->Bind(wxEVT_SESSION_LOADED, &MainBook::OnSessionLoaded, this);
    Bind(wxEVT_IDLE, &MainBook::OnIdle, this);
    clFileSystemWatcher::Get().Start();
    clDEBUG() << "File System Watcher Started" << endl;
}

MainBook::~MainBook()
{
    if (m_emptyPainter) {
        m_book->RemoveEventHandler(m_emptyPainter.get());
    }
    clFileSystemWatcher::Get().Clear();
    clDEBUG() << "File System Watcher Stopped" << endl;

    m_book->Unbind(wxEVT_BOOK_PAGE_CLOSING, &MainBook::OnPageClosing, this);
    m_book->Unbind(wxEVT_BOOK_PAGE_CLOSED, &MainBook::OnPageClosed, this);
    m_book->Unbind(wxEVT_BOOK_PAGE_CHANGED, &MainBook::OnPageChanged, this);
    m_book->Unbind(wxEVT_BOOK_PAGE_CHANGING, &MainBook::OnPageChanging, this);
    m_book->Unbind(wxEVT_BOOK_PAGE_CLOSE_BUTTON, &MainBook::OnClosePage, this);
    m_book->Unbind(wxEVT_BOOK_NEW_PAGE, &MainBook::OnMouseDClick, this);
    m_book->Unbind(wxEVT_BOOK_TAB_DCLICKED, &MainBook::OnTabDClicked, this);
    m_book->Unbind(wxEVT_BOOK_TAB_MOVED, &MainBook::OnTabMoved, this);
    m_book->Unbind(wxEVT_BOOK_TAB_CONTEXT_MENU, &MainBook::OnTabLabelContextMenu, this);
    if (m_welcomePage) {
        m_welcomePage->Unbind(wxEVT_WELCOMEPAGE_CLOSE_BUTTON_CLICKED, &MainBook::OnHideWelcomePage, this);
    }
    EventNotifier::Get()->Bind(wxEVT_SESSION_LOADED, &MainBook::OnSessionLoaded, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &MainBook::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &MainBook::OnBitmapsUpdated, this);
    EventNotifier::Get()->Unbind(wxEVT_PATH_MOVED, &MainBook::OnPathMoved, this);

    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_LOADED, &MainBook::OnWorkspaceLoaded, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_CLOSED, &MainBook::OnWorkspaceClosed, this);
    EventNotifier::Get()->Unbind(wxEVT_PROJ_FILE_ADDED, &MainBook::OnProjectFileAdded, this);
    EventNotifier::Get()->Unbind(wxEVT_PROJ_FILE_REMOVED, &MainBook::OnProjectFileRemoved, this);
    EventNotifier::Get()->Unbind(wxEVT_DEBUG_ENDED, &MainBook::OnDebugEnded, this);
    EventNotifier::Get()->Unbind(wxEVT_INIT_DONE, &MainBook::OnInitDone, this);

    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &MainBook::OnEditorSettingsChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &MainBook::OnColoursAndFontsChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_SETTINGS_CHANGED, &MainBook::OnSettingsChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_MODIFIED, &MainBook::OnEditorModified, this);
    EventNotifier::Get()->Unbind(wxEVT_FILE_SAVED, &MainBook::OnEditorSaved, this);
    EventNotifier::Get()->Unbind(wxEVT_FILE_LOADED, &MainBook::OnEditorSaved, this);

    Unbind(wxEVT_IDLE, &MainBook::OnIdle, this);
    if (m_findBar) {
        EventNotifier::Get()->Unbind(wxEVT_ALL_EDITORS_CLOSED, &MainBook::OnAllEditorClosed, this);
        EventNotifier::Get()->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &MainBook::OnEditorChanged, this);
    }
}

void MainBook::OnMouseDClick(wxBookCtrlEvent& e)
{
    wxUnusedVar(e);
    NewEditor();
}

void MainBook::OnPageClosing(wxBookCtrlEvent& e)
{
    e.Skip();
    auto win = m_book->GetPage(e.GetSelection());
    clEditor* editor = clEditorFromPage(win);
    if (editor) {
        if (AskUserToSave(editor)) {
            if (!IsPreview(editor)) {
                RememberClosedTab(editor);
            }
            SendCmdEvent(wxEVT_EDITOR_CLOSING, (IEditor*)editor);
#if wxHAS_MINIMAP
            // Remove the mini-map associated with this editor.
            int where = FindMiniMapIndexForEditor(editor->GetCtrl());
            if (where != wxNOT_FOUND) {
                m_miniMapsBook->DeletePage(where);
            }
#endif
        } else {
            e.Veto();
        }

    } else {

        // Unknown type, ask the plugins - maybe they know about this type
        wxNotifyEvent closeEvent(wxEVT_NOTIFY_PAGE_CLOSING);
        closeEvent.SetClientData(win);
        closeEvent.SetEventObject(this);
        EventNotifier::Get()->ProcessEvent(closeEvent);
        if (!closeEvent.IsAllowed()) {
            e.Veto();
        }
    }
}

void MainBook::RememberClosedTab(clEditor* editor)
{
    constexpr size_t MAX_CLOSED_TABS = 20;
    ClosedTab tab;
    tab.local_path = editor->GetFileName().GetFullPath();
    tab.line = editor->GetCurrentLine();
    if (editor->IsRemoteFile()) {
        tab.remote_path = editor->GetRemoteData()->GetRemotePath();
        tab.account = editor->GetRemoteData()->GetAccountName();
    } else if (!wxFileName::FileExists(tab.local_path)) {
        // A new file that was never saved
        return;
    }

    m_closedTabs.push_back(tab);
    if (m_closedTabs.size() > MAX_CLOSED_TABS) {
        m_closedTabs.erase(m_closedTabs.begin());
    }
}

void MainBook::ReopenClosedTab()
{
    while (!m_closedTabs.empty()) {
        const ClosedTab tab = m_closedTabs.back();
        m_closedTabs.pop_back();
        if (!tab.remote_path.empty()) {
#if USE_SFTP
            IEditor* editor = clSFTPManager::Get().OpenFile(tab.remote_path, tab.account);
            if (editor) {
                editor->CenterLine(tab.line);
                return;
            }
#endif
            continue;
        }

        // Skip the files that were deleted, or that are already open
        if (wxFileName::FileExists(tab.local_path) && FindEditor(tab.local_path) == nullptr) {
            OpenFile(tab.local_path, wxEmptyString, tab.line);
            return;
        }
    }
}

void MainBook::SplitEditor()
{
#if MAINBOOK_AUIBOOK
    if (wxWindow* page = m_book->GetCurrentPage()) {
        KeepTab(page);
        m_book->SplitWithNeighbour(page, wxRIGHT);
    }
#endif
}

void MainBook::OnPageClosed(wxBookCtrlEvent& e)
{
    e.Skip();
    SelectPage(m_book->GetCurrentPage());
    ScheduleUpdateTabFolders();

    // any editors left open?
    clEditor* editor = nullptr;
    for (size_t i = 0; i < m_book->GetPageCount() && editor == nullptr; i++) {
        editor = clEditorFromPage(m_book->GetPage(i));
    }

    if (m_book->GetPageCount() == 0) {
        SendCmdEvent(wxEVT_ALL_EDITORS_CLOSED);
        ShowQuickBar(false);
        // update the title bar
        clMainFrame::Get()->SetFrameTitle(nullptr);
    }
    DoUpdateNotebookTheme();

#if wxHAS_MINIMAP
    SelectMinimapForEditor(clEditorFromPage(m_book->GetCurrentPage()));
#endif
}

void MainBook::OnProjectFileAdded(clCommandEvent& e)
{
    e.Skip();
    const wxArrayString& files = e.GetStrings();
    for (size_t i = 0; i < files.GetCount(); i++) {
        clEditor* editor = FindEditor(files.Item(i));
        if (editor) {
            wxString fileName = FileUtils::RealPath(editor->GetFileName().GetFullPath());
            if (files.Index(fileName) != wxNOT_FOUND) {
                editor->SetProject(ManagerST::Get()->GetProjectNameByFile(fileName));
            }
        }
    }
}

void MainBook::OnProjectFileRemoved(clCommandEvent& e)
{
    e.Skip();
    const wxArrayString& files = e.GetStrings();
    for (size_t i = 0; i < files.GetCount(); ++i) {
        clEditor* editor = FindEditor(files.Item(i));
        if (editor && files.Index(FileUtils::RealPath(editor->GetFileName().GetFullPath())) != wxNOT_FOUND) {
            editor->SetProject(wxEmptyString);
        }
    }
}

void MainBook::OnWorkspaceLoaded(clWorkspaceEvent& e)
{
    e.Skip();
    CloseAll(false); // get ready for session to be restored by clearing out existing pages
    CallAfter(&MainBook::ShowWelcomePage, false);
}

void MainBook::OnWorkspaceClosed(clWorkspaceEvent& e)
{
    e.Skip();
    CloseAll(false); // make sure no unsaved files
    clStatusBar* sb = clGetManager()->GetStatusBar();
    if (sb) {
        sb->SetSourceControlBitmap(wxNullBitmap, wxEmptyString, wxEmptyString, wxEmptyString);
    }
    ShowWelcomePage(true);
}

bool MainBook::AskUserToSave(clEditor* editor)
{
    if (!editor || !editor->GetModify())
        return true;

    // unsaved changes
    wxString msg = wxString::Format(
        editor->IsMissingOnDisk() ? _("'%s' was deleted on the disk. Save it again?") : _("Save changes to '%s'?"),
        editor->GetFileName().GetFullName());
    long style = wxYES_NO | wxICON_WARNING;
    if (!ManagerST::Get()->IsShutdownInProgress()) {
        style |= wxCANCEL;
    }

    int answer = clMessageBox(msg, _("Confirm"), style, clMainFrame::Get());
    switch (answer) {
    case wxYES:
        return editor->SaveFile();
    case wxNO:
        editor->SetSavePoint();
        return true;
    case wxCANCEL:
        return false;
    }

    return true; // to avoid compiler warnings
}

void MainBook::ClearFileHistory()
{
    size_t count = m_recentFiles.GetCount();
    for (size_t i = 0; i < count; i++) {
        m_recentFiles.RemoveFileFromHistory(0);
    }
    clConfig::Get().ClearRecentFiles();
}

void MainBook::GetRecentlyOpenedFiles(wxArrayString& files) { files = clConfig::Get().GetRecentFiles(); }

void MainBook::ShowNavBar(bool s)
{
    if (m_navBar) {
        m_navBar->DoShow(s);
    }
}

void MainBook::SaveSession(SessionEntry& session) { CreateSession(session); }

void MainBook::DoRestoreSession(const SessionEntry& session)
{
#if MAINBOOK_AUIBOOK
    clAuiBookEventsDisabler events_disabler{m_book};
#endif

    size_t sel = session.GetSelectedTab();
    clEditor* active_editor = nullptr;
    const auto& vTabInfoArr = session.GetTabInfoArr();

    // Moving the focus to an editor makes its tab the selected one. Don't do that for every file we open, or the user
    // sees the selection jumping between the tabs until the load is done
    std::vector<wxWindow*> restored_pages;
    {
        RestoringSessionLocker restoring_locker{m_restoringSession};
        for (size_t i = 0; i < vTabInfoArr.size(); i++) {
            const TabInfo& ti = vTabInfoArr[i];
            int first_visible_line = ti.GetFirstVisibleLine();
            int current_line = ti.GetCurrentLine();
            const wxArrayString& bookmarks = ti.GetBookmarks();
            const std::vector<int>& folds = ti.GetCollapsedFolds();

            bool is_selected = sel == i;
            m_reloadingDoRaise = (i == vTabInfoArr.size() - 1); // Raise() when opening only the last editor

            /// prepare a callback to be executed once the file is visible on screen
            auto cb = [first_visible_line, current_line, is_selected, bookmarks, folds](IEditor* editor) {
                auto ctrl = editor->GetCtrl();
                ctrl->SetFirstVisibleLine(first_visible_line);
                editor->SetCaretAt(ctrl->PositionFromLine(current_line));

                clEditor* cl_editor = dynamic_cast<clEditor*>(ctrl);
                if (cl_editor) {
                    cl_editor->LoadMarkersFromArray(bookmarks);
                    cl_editor->LoadCollapsedFoldsFromArray(folds);
                }

                if (is_selected) {
                    editor->SetActive();
                }
            };
            auto editor = OpenFileAsync(ti.GetFileName(), std::move(cb));
            restored_pages.push_back(editor ? PageOf(editor) : nullptr);
            if (editor && ti.IsReadOnly()) {
                // The file is already loaded: lock it now, so that the tab shows the lock icon also before the user
                // visits it
                MarkEditorReadOnly(editor, true);
            }
            if (editor && ti.IsPinned()) {
                PinTab(editor, true);
            }
            if (sel == i) {
                active_editor = editor;
            }
        }
    }

#if CL_SAVE_EDITOR_SPLIT
    if (!session.GetTabLayout().empty()) {
        std::vector<int> numbers;
        for (wxWindow* page : restored_pages) {
            numbers.push_back(page ? m_book->GetPageIndex(page) : wxNOT_FOUND);
        }
        try {
            SessionSplitLoader loader{session.GetTabLayout(), numbers};
            m_book->LoadLayout("editors", loader);
            for (int page : loader.shown) {
                m_book->SetSelection(page);
            }
        } catch (const std::exception& e) {
            clWARNING() << "Could not restore the split of the editor:" << e.what() << endl;
        }
    }
#endif
    SelectPage(active_editor);

#if MAINBOOK_AUIBOOK
    // now that all the pages have been loaded into the book, ensure that our Ctrl-TAB window
    // will display all of them
    m_book->UpdateHistory();
#endif
}

void MainBook::RestoreSession(const SessionEntry& session)
{
    if (session.GetTabInfoArr().empty())
        return; // nothing to restore

    CloseAll(false);
    CallAfter(&MainBook::DoRestoreSession, session);
}

wxWindow* MainBook::PageOf(wxWindow* win) const
{
    // `win` is a page, or a window inside a page (the editor of a Markdown page)
    for (; win != nullptr && win != m_book; win = win->GetParent()) {
        if (m_book->GetPageIndex(win) != wxNOT_FOUND) {
            return win;
        }
    }
    return nullptr;
}

int MainBook::PageIndexOf(wxWindow* win) const
{
    wxWindow* page = PageOf(win);
    return page == nullptr ? static_cast<int>(wxNOT_FOUND) : m_book->GetPageIndex(page);
}

clEditor* MainBook::EditorOf(wxWindow* win) const
{
    wxWindow* page = PageOf(win);
    return clEditorFromPage(page != nullptr ? page : win);
}

clEditor* MainBook::GetActiveEditor()
{
    if (m_book == nullptr) {
        return nullptr;
    }

    if (!GetCurrentPage()) {
        return nullptr;
    }
    return clEditorFromPage(GetCurrentPage());
}

void MainBook::GetAllTabs(clTab::Vec_t& tabs)
{
    tabs.clear();
    clTabInfo::Vec_t tabsInfo;
    m_book->GetAllTabs(tabsInfo);

    // Convert into "clTab" array
    for (size_t index = 0; index < tabsInfo.size(); ++index) {
        const auto& tabInfo = tabsInfo[index];
        clTab t;
        t.bitmap = m_book->GetPageBitmap(index);
        t.text = tabInfo->GetLabel();
        t.window = tabInfo->GetWindow();

        clEditor* editor = clEditorFromPage(t.window);
        if (editor) {
            t.isFile = true;
            t.isModified = editor->GetModify();
            t.filename = editor->GetFileName();
        }
        tabs.push_back(t);
    }
}

clEditor::Vec_t MainBook::GetAllEditors()
{
    clEditor::Vec_t editors;
    editors.reserve(m_book->GetPageCount());

    // Collect booked editors
    for (wxWindow* page : m_book->GetPagesInDisplayOrder()) {
        clEditor* editor = clEditorFromPage(page);
        if (editor) {
            editors.push_back(editor);
        }
    }
    return editors;
}

int MainBook::FindEditorIndexByFullPath(const wxString& fullpath)
{
#ifdef __WXGTK__
    // On gtk either fileName or the editor filepath (or both) may be (or their paths contain) symlinks
    wxString fileNameDest = FileUtils::RealPath(fullpath, true);
#endif

    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        clEditor* editor = clEditorFromPage(m_book->GetPage(i));
        if (editor) {
            // are we a remote path?
            if (editor->IsRemoteFile()) {
                if (editor->GetRemoteData()->GetRemotePath() == fullpath ||
                    editor->GetRemoteData()->GetLocalPath() == fullpath) {
                    return i;
                }
            } else {
                // local path
                wxString unixStyleFile(FileUtils::RealPath(editor->GetFileName().GetFullPath()));
                wxString nativeFile(unixStyleFile);
#ifdef __WXMSW__
                unixStyleFile.Replace(wxT("\\"), wxT("/"));
#endif

#ifdef __WXGTK__
                // On Unix files are case sensitive
                if (nativeFile.Cmp(fullpath) == 0 || unixStyleFile.Cmp(fullpath) == 0 ||
                    unixStyleFile.Cmp(fileNameDest) == 0)
#else
                // Compare in no case sensitive manner
                if (nativeFile.CmpNoCase(fullpath) == 0 || unixStyleFile.CmpNoCase(fullpath) == 0)
#endif
                {
                    return i;
                }

#if defined(__WXGTK__)
                // Try again, dereferencing the editor fpath
                wxString editorDest = FileUtils::RealPath(unixStyleFile, true);
                if (editorDest.Cmp(fullpath) == 0 || editorDest.Cmp(fileNameDest) == 0) {
                    return i;
                }
#endif
            }
        }
    }
    return wxNOT_FOUND;
}

clEditor* MainBook::FindEditor(const wxString& fileName)
{
    int index = FindEditorIndexByFullPath(fileName);
    if (index != wxNOT_FOUND) {
        return clEditorFromPage(m_book->GetPage(index));
    }
    return nullptr;
}

wxWindow* MainBook::FindPage(const wxString& text)
{
    for (size_t i = 0; i < m_book->GetPageCount(); i++) {
        clEditor* editor = clEditorFromPage(m_book->GetPage(i));
        if (editor && FileUtils::RealPath(editor->GetFileName().GetFullPath()).CmpNoCase(text) == 0) {
            // The page of the editor, it can be a window that hosts the editor
            return m_book->GetPage(i);
        }

        if (m_book->GetPageText(i) == text) {
            return m_book->GetPage(i);
        }
    }
    return nullptr;
}

clEditor* MainBook::NewEditor()
{
    static int fileCounter = 0;

    wxString fileNameStr(_("Untitled"));
    fileNameStr << ++fileCounter;
    wxFileName fileName(fileNameStr);

#if !CL_USE_NATIVEBOOK
    // A Nice trick: hide the notebook, open the editor
    // and then show it
    bool hidden(false);
    if (m_book->GetPageCount() == 0)
        hidden = GetSizer()->Hide(m_book);
#endif

    clEditor* editor = new clEditor(m_book);
    editor->SetFileName(fileName);
    AddBookPage(editor, fileName.GetFullName(), fileName.GetFullPath(), wxNOT_FOUND, true, wxNOT_FOUND);

#if !CL_USE_NATIVEBOOK
    if (m_book->GetSizer()) {
        m_book->GetSizer()->Layout();
    }

    // SHow the notebook
    if (hidden)
        GetSizer()->Show(m_book);
#endif

    editor->SetActive();
    return editor;
}

static bool IsFileExists(const wxFileName& filename)
{
#ifdef __WXMSW__
    /*    wxString drive  = filename.GetVolume();
        if(drive.Length()>1)
            return false;*/

    return filename.FileExists();
#else
    return filename.FileExists();
#endif
}

clEditor* MainBook::OpenRemoteFile(const wxString& local_path,
                                   const wxString& remote_path,
                                   const wxString& ssh_account,
                                   const wxString& tooltip)
{
    if (!IsFileExists(local_path)) {
        clDEBUG() << "Failed to open:" << local_path << ". No such file or directory" << endl;
        return nullptr;
    }

    if (FileExtManager::GetType(local_path) == FileExtManager::TypeBmp) {
        // a bitmap file, open it using an image viewer
        DoOpenImageViewer(local_path);
        return nullptr;
    }

    clEditor* cur_active_editor = GetActiveEditor();
    BrowseRecord jumpfrom = cur_active_editor ? cur_active_editor->CreateBrowseRecord() : BrowseRecord();

    // locate an existing editor
    auto editor = FindEditor(local_path);
    if (!editor) {
        // create a new one
        editor = new clEditor(m_book);
        editor->CreateRemote(local_path, remote_path, ssh_account);

        int sel = m_book->GetSelection();

        wxString label = CreateLabel(local_path);
        label.Replace("\\", "/");

        AddBookPage(editor, label, tooltip.empty() ? remote_path : tooltip, wxNOT_FOUND, false, sel + 1);
        editor->SetSyntaxHighlight();
        SelectPage(editor);
    } else {
        editor->SetActive();
    }

    BrowseRecord jumpto = editor->CreateBrowseRecord();
    NavMgr::Get()->StoreCurrentLocation(jumpfrom, jumpto);

    return editor;
}

clEditor* MainBook::OpenFile(const wxString& file_name,
                             const wxString& projectName,
                             int lineno,
                             long position,
                             OF_extra extra /*=OF_AddJump*/,
                             bool preserveSelection /*=true*/,
                             int bmp /*= wxNullBitmap*/,
                             const wxString& tooltip /* wxEmptyString */)
{
    wxFileName fileName(FileUtils::RealPath(file_name));

    if (fileName.IsRelative()) {
        if (clWorkspaceManager::Get().IsWorkspaceOpened()) {
            wxFileName wsPath = clWorkspaceManager::Get().GetWorkspace()->GetDir();
            fileName.MakeAbsolute(wsPath.GetFullPath());
        }
    }
    fileName.MakeAbsolute();

#ifdef __WXMSW__
    // Handle cygwin paths
    wxString curpath = fileName.GetFullPath();
    static wxRegEx reCygdrive("/cygdrive/([A-Za-z])");
    if (reCygdrive.Matches(curpath)) {
        // Replace the /cygdrive/c with volume C:
        wxString volume = reCygdrive.GetMatch(curpath, 1);
        volume << ":";
        reCygdrive.Replace(&curpath, volume);
        fileName = curpath;
    }
#endif

    if (!IsFileExists(fileName)) {
        clDEBUG() << "Failed to open:" << fileName << ". No such file or directory";
        return nullptr;
    }

    if (FileExtManager::GetType(fileName.GetFullPath()) == FileExtManager::TypeBmp) {
        // a bitmap file, open it using an image viewer
        DoOpenImageViewer(fileName, (extra & OF_Preview) && EditorConfigST::Get()->GetOptions()->IsPreviewTabs());
        return nullptr;
    }

    wxString projName = projectName;
    if (projName.IsEmpty()) {
        wxString filePath(fileName.GetFullPath());
        // try to match a project name to the file. otherwise, CC may not work
        projName = ManagerST::Get()->GetProjectNameByFile(filePath);
        // If (in Linux) the project contains a *symlink* this filepath, not the realpath,
        // filePath will have been changed by GetProjectNameByFile() to that symlink.
        // So update fileName in case
        fileName = wxFileName(filePath);
    }

    clEditor* editor = GetActiveEditor();
    BrowseRecord jumpfrom = editor ? editor->CreateBrowseRecord() : BrowseRecord();

    const bool preview = (extra & OF_Preview) && EditorConfigST::Get()->GetOptions()->IsPreviewTabs();
    if (preview && !m_openingPreview) {
        // The user goes through the list of the files: the keyboard stays there
        m_openingPreview = true;
        m_focusBeforePreview = wxWindow::FindFocus();
        CallAfter(&MainBook::RestoreFocus);
    }

    editor = FindEditor(fileName.GetFullPath());
    if (editor) {
        editor->SetProject(projName);
        if (!preview && !(extra & OF_Background)) {
            KeepTab(editor);
        }
    } else if (fileName.IsOk() == false) {
        return nullptr;

    } else if (!fileName.FileExists()) {
        return nullptr;

    } else {
#if !CL_USE_NATIVEBOOK
        // A Nice trick: hide the notebook, open the editor
        // and then show it
        bool hidden(false);
        if (m_book->GetPageCount() == 0)
            hidden = GetSizer()->Hide(m_book);
#endif
        // The window that goes into the book: the editor, or a window that has the editor inside it
        wxWindow* page = nullptr;
        if (FileExtManager::GetType(fileName.GetFullPath()) == FileExtManager::TypeMarkdown) {
            // A Markdown file: a page that shows the document, or the editor
            page = new MarkdownEditor(m_book, [](wxWindow* parent) -> IEditor* { return new clEditor(parent); });
            editor = clEditorFromPage(page);
        } else {
            editor = new clEditor(m_book);
            page = editor;
        }
        editor->SetEditorBitmap(bmp);
        editor->Create(projName, fileName);

        int sel = m_book->GetSelection();

        wxString label = CreateLabel(fileName);
        if ((extra & OF_PlaceNextToCurrent) && (sel != wxNOT_FOUND)) {
            AddBookPage(page, label, tooltip.IsEmpty() ? fileName.GetFullPath() : tooltip, bmp, false, sel + 1);
        } else {
            AddBookPage(page, label, tooltip.IsEmpty() ? fileName.GetFullPath() : tooltip, bmp, false, wxNOT_FOUND);
        }
        if (preview) {
            MakePreview(page);
        }
        editor->SetSyntaxHighlight();
        ManagerST::Get()->GetBreakpointsMgr()->RefreshBreakpointsForEditor(editor);

        // mark the editor as read only if needed
        MarkEditorReadOnly(editor);

#if !CL_USE_NATIVEBOOK
        // Show the notebook
        if (hidden)
            GetSizer()->Show(m_book);
#endif

        if (position == wxNOT_FOUND && lineno == wxNOT_FOUND && editor->GetContext()->GetName() == wxT("C++")) {
            // try to find something interesting in the file to put the caret at
            // for now, just skip past initial blank lines and comments
            for (lineno = 0; lineno < editor->GetLineCount(); lineno++) {
                switch (editor->GetStyleAt(editor->PositionFromLine(lineno))) {
                case wxSTC_C_DEFAULT:
                case wxSTC_C_COMMENT:
                case wxSTC_C_COMMENTDOC:
                case wxSTC_C_COMMENTLINE:
                case wxSTC_C_COMMENTLINEDOC:
                    continue;
                }
                // if we got here, it's a line to stop on
                break;
            }
            if (lineno == editor->GetLineCount()) {
                lineno = 1; // makes sure a navigation record gets saved
            }
        }
    }

    if (extra & OF_Background) {
        return editor;
    }

    if (position != wxNOT_FOUND || lineno != wxNOT_FOUND) {
        // The caller wants to go to a place of the file: it must see the editor (and not the rendered document)
        if (auto* host = clEditorHostFromPage(PageOf(editor))) {
            host->ShowHostedEditor();
        }
    }

    if (position != wxNOT_FOUND) {
        editor->SetEnsureCaretIsVisible(position, preserveSelection);
        editor->SetLineVisible(editor->LineFromPosition(position));

    } else if (lineno != wxNOT_FOUND) {
        editor->CallAfter(&clEditor::CenterLine, lineno, wxNOT_FOUND);
    }

    if (m_reloadingDoRaise) {
        if (GetActiveEditor() == editor) {
            if (m_openingPreview) {
                DoSelectPage(editor);
            } else {
                editor->SetActive();
            }
        } else {
            SelectPage(editor);
        }
    }

    // Add this file to the history. Don't check for uniqueness:
    // if it's already on the list, wxFileHistory will move it to the top
    // Also, sync between the history object and the configuration file
    m_recentFiles.AddFileToHistory(fileName.GetFullPath());
    clConfig::Get().AddRecentFile(fileName.GetFullPath());

    if (extra & OF_AddJump) {
        BrowseRecord jumpto = editor->CreateBrowseRecord();
        NavMgr::Get()->StoreCurrentLocation(jumpfrom, jumpto);
    }

    if (editor && !m_restoringSession && !m_openingPreview) {
        // Grab the focus to the newly opened editor.
        editor->CallAfter(&clEditor::SetActive);
    }
    return editor;
}

bool MainBook::AddBookPage(
    wxWindow* win, const wxString& text, const wxString& tooltip, int bmp, bool selected, int insert_at_index)
{
    ShowWelcomePage(false);
    if (m_book->GetPageIndex(win) != wxNOT_FOUND)
        return false;
    if (insert_at_index == wxNOT_FOUND) {
        m_book->AddPage(win, text, selected, bmp);
    } else {
        if (!m_book->InsertPage(insert_at_index, win, text, selected, bmp)) {
            // failed to insert, append it
            m_book->AddPage(win, text, selected, bmp);
        }
    }

    if (!tooltip.IsEmpty()) {
        m_book->SetPageToolTip(m_book->GetPageIndex(win), tooltip);
    }
    ScheduleUpdateTabFolders();
    return true;
}

bool MainBook::SelectPage(wxWindow* win)
{
    if (win == nullptr) {
        return false;
    }

    int index = PageIndexOf(win);
    if (index != wxNOT_FOUND && m_welcomePage && m_welcomePage->IsShown()) {
        ShowWelcomePage(false); // it covers all the tabs
    }
    if (index != wxNOT_FOUND && m_book->GetSelection() != index) {
#if !CL_USE_NATIVEBOOK
        m_book->ChangeSelection(index);
#else
        m_book->SetSelection(index);
#endif
    }
    return DoSelectPage(win);
}

bool MainBook::UserSelectFiles(std::vector<std::pair<wxFileName, bool>>& files,
                               const wxString& title,
                               const wxString& caption,
                               bool cancellable)
{
    if (files.empty())
        return true;

    FileCheckList dlg(clMainFrame::Get(), wxID_ANY, title);
    dlg.SetCaption(caption);
    dlg.SetFiles(files);
    dlg.SetCancellable(cancellable);
    bool res = dlg.ShowModal() == wxID_OK;
    files = dlg.GetFiles();
    return res;
}

bool MainBook::SaveAll(bool askUser, bool includeUntitled)
{
    // turn the 'saving all' flag on so we could 'Veto' all focus events
    clEditor::Vec_t editors = GetAllEditors();

    std::vector<std::pair<wxFileName, bool>> files;
    size_t n = 0;
    for (size_t i = 0; i < editors.size(); i++) {
        if (!editors[i]->GetModify())
            continue;

        if (!includeUntitled && !editors[i]->GetFileName().FileExists())
            continue; // don't save new documents that have not been saved to disk yet

        files.push_back(std::make_pair(editors[i]->GetFileName(), true));
        editors[n++] = editors[i];
    }
    editors.resize(n);

    bool res = !askUser || UserSelectFiles(files,
                                           _("Save Modified Files"),
                                           _("Some files are modified.\nChoose the files you would like to save."));
    if (res) {
        for (size_t i = 0; i < files.size(); i++) {
            if (files[i].second) {
                editors[i]->SaveFile();
            }
        }
    }
    // And notify the plugins to save their tabs (this function only cover editors)
    clCommandEvent saveAllEvent(wxEVT_SAVE_ALL_EDITORS);
    EventNotifier::Get()->AddPendingEvent(saveAllEvent);
    return res;
}

void MainBook::ReloadExternallyModified()
{
    if (m_isWorkspaceReloading)
        return;

    DoReloadExternallyModified();
}

void MainBook::DoReloadExternallyModified()
{
    // Another program (a formatter, git, an AI agent) changed the file on the disk: take its text without asking
    for (clEditor* editor : GetAllEditors()) {
        const time_t diskTime = editor->GetFileLastModifiedTime();
        if (editor->IsRemoteFile() || editor->IsMissingOnDisk() || !editor->GetFileName().FileExists() ||
            editor->IsAskingToOverwrite() || diskTime == editor->GetEditorLastModifiedTime()) {
            continue;
        }

        // A last check: see if the content of the file has actually changed. This avoids unnecessary reloads
        // after e.g. git stash
        if (!editor->IsChangedOnDisk()) {
            editor->SetEditorLastModifiedTime(diskTime);
            continue;
        }

        const bool hadUnsavedChanges = editor->GetModify();
        // The undo history is kept, so the user can get the old text back. It is gone when the tab is closed, and the
        // editor counts as saved now, so keep a copy too
        const bool isKept =
            hadUnsavedChanges && m_localHistory &&
            m_localHistory->KeepUnsaved(editor->GetFileName().GetFullPath(), editor->GetCtrl()->GetText());
        editor->ReloadFromDisk(true);
        if (hadUnsavedChanges) {
            wxString message =
                wxString::Format(_("Another program changed '%s'. Ctrl+Z brings your unsaved changes back"),
                                 editor->GetFileName().GetFullName());
            if (isKept) {
                message << _(", and Local History has them too");
            }
            clGetManager()->SetStatusMessage(message, 10);
        }
    }
}

bool MainBook::ClosePage(wxWindow* page)
{
    int pos = PageIndexOf(page);
    if (pos != wxNOT_FOUND && m_book->GetPage(pos) == m_welcomePage) {
        m_book->RemovePage(pos, false);
        return true;
    } else {
        return pos != wxNOT_FOUND && m_book->DeletePage(pos, true);
    }
}

bool MainBook::CloseAllButThis(wxWindow* page)
{
    // `page` can be an editor, or the page that hosts it
    wxWindow* keep_page = PageOf(page);
    std::vector<clEditor*> editors = GetAllEditors();
    std::erase_if(
        editors, [this, keep_page](clEditor* editor) { return PageOf(editor) == keep_page || IsPinned(editor); });
    return CloseEditors(editors);
}

bool MainBook::CloseEditors(const std::vector<clEditor*>& editors)
{
    wxBusyCursor bc;
    wxWindowUpdateLocker locker{m_book};

    std::vector<std::pair<wxFileName, bool>> files;
    std::unordered_map<wxString, clEditor*> M;
    for (clEditor* editor : editors) {
        if (editor->IsEditorModified()) {
            const wxFileName& fn = editor->GetFileName();
            files.push_back({fn, true});
            M[fn.GetFullPath()] = editor;
        }
    }

    if (!files.empty() &&
        !UserSelectFiles(
            files, _("Save Modified Files"), _("Some files are modified.\nChoose the files you would like to save."))) {
        return false;
    }

    for (const auto& p : files) {
        wxString fullpath = p.first.GetFullPath();
        if (p.second) {
            M[fullpath]->SaveFile();
        } else {
            M[fullpath]->SetSavePoint();
        }
    }

    for (clEditor* editor : editors) {
        ClosePage(editor, true);
    }
    return true;
}

bool MainBook::CloseAll(bool cancellable)
{
    wxBusyCursor bc;
    clWindowUpdateLocker locker{m_book};

    clEditor::Vec_t editors = GetAllEditors();

    // filter list of editors for any that need to be saved
    std::vector<std::pair<wxFileName, bool>> files;
    size_t n = 0;
    for (size_t i = 0; i < editors.size(); ++i) {
        if (editors[i]->GetModify()) {
            files.push_back({editors[i]->GetFileName(), true});
            editors[n++] = editors[i];
        }
    }
    editors.resize(n);

    if (!UserSelectFiles(files,
                         _("Save Modified Files"),
                         _("Some files are modified.\nChoose the files you would like to save."),
                         cancellable)) {
        return false;
    }

    // Files selected to be save, we save. The rest we mark as 'unmodified'
    for (size_t i = 0; i < files.size(); i++) {
        if (files[i].second) {
            editors[i]->SaveFile();
        } else {
            editors[i]->SetSavePoint();
        }
    }

    // Delete the files without notifications (it will be faster)
#if MAINBOOK_AUIBOOK
    clAuiBookEventsDisabler events_disabler{m_book};
#endif

    SendCmdEvent(wxEVT_ALL_EDITORS_CLOSING);

    m_reloadingDoRaise = false;
    m_book->DeleteAllPages();
    m_reloadingDoRaise = true;

    // Since we got no more editors opened,
    // send a wxEVT_ALL_EDITORS_CLOSED event
    SendCmdEvent(wxEVT_ALL_EDITORS_CLOSED);

    // Update the quick-find-bar
    clGetManager()->SetStatusMessage("");

    // Update the frame's title
    clMainFrame::Get()->SetFrameTitle(nullptr);

    DoHandleFrameMenu(nullptr);

    // OutputTabWindow::OnEditUI will crash on >=wxGTK-2.9.3 if we don't set the focus somewhere that still exists
    // This workaround doesn't seem to work if applied earlier in the function :/
    m_book->SetFocus();

    return true;
}

wxString MainBook::GetPageTitle(wxWindow* page) const
{
    int selection = PageIndexOf(page);
    if (selection != wxNOT_FOUND)
        return m_book->GetPageText(selection);
    return wxEmptyString;
}

void MainBook::SetPageTitle(wxWindow* page, const wxString& name)
{
    int selection = PageIndexOf(page);
    if (selection == wxNOT_FOUND) {
        return;
    }

    wxString current_text = m_book->GetPageText(selection);
    if (current_text == name) {
        return;
    }
    m_book->SetPageText(selection, name);
    ScheduleUpdateTabFolders();
}

void MainBook::ApplySettingsChanges()
{
    DoUpdateEditorsThemes();
    clEditor::Vec_t allEditors = GetAllEditors();
    for (auto editor : allEditors) {
        editor->UpdateOptions();
    }

    clMainFrame::Get()->UpdateAUI();
    clMainFrame::Get()->ShowOrHideCaptions();
}

void MainBook::ApplyTabLabelChanges()
{
    // We only want to do this if there *is* a change, and it's hard to be sure
    // by looking.  So store any previous state in:
    static std::optional<int> previousShowParentPath{std::nullopt};

    if (!previousShowParentPath.has_value() ||
        EditorConfigST::Get()->GetOptions()->GetTabShowPath() != previousShowParentPath.value()) {
        previousShowParentPath = EditorConfigST::Get()->GetOptions()->GetTabShowPath();

        std::vector<clEditor*> editors = GetAllEditors();
        for (size_t i = 0; i < editors.size(); i++) {
            SetPageTitle(editors[i], editors[i]->GetRemotePathOrLocal(), editors[i]->IsEditorModified());
        }
    }
}

void MainBook::UnHighlightAll()
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->UnHighlightAll();
    }
}

void MainBook::DelAllBreakpointMarkers()
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->DelAllBreakpointMarkers();
    }
}

void MainBook::SetViewEOL(bool visible)
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->SetViewEOL(visible);
    }
}

void MainBook::HighlightWord(bool hl)
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->HighlightWord(hl);
    }
}

void MainBook::ShowWhitespace(int ws)
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->SetViewWhiteSpace(ws);
    }
}

void MainBook::UpdateColours()
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->UpdateColours();
    }
}

void MainBook::UpdateBreakpoints()
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->UpdateBreakpoints();
    }
    ManagerST::Get()->GetBreakpointsMgr()->RefreshBreakpointMarkers();
}

void MainBook::MarkEditorReadOnly(clEditor* editor, std::optional<bool> readOnly)
{
    if (!editor) {
        return;
    }

    bool markReadOnly;
    if (readOnly.has_value())
        markReadOnly = *readOnly;
    else
        markReadOnly = (!editor->IsEditable()) || FileUtils::IsFileReadOnly(editor->GetFileName());
    if (markReadOnly && editor->GetModify()) {
        // an attempt to mark a modified file as read-only
        // ask the user to save his changes before
        ::clMessageBox(_("Please save your changes before marking the file as read only"),
                       "CodeLite",
                       wxOK | wxCENTER | wxICON_WARNING,
                       this);
        return;
    }

    if (readOnly.has_value())
        editor->SetReadOnly(readOnly.value());

    int where = PageIndexOf(editor);
    CHECK_COND_RET(where != wxNOT_FOUND);

    UpdateTabIcon(editor);
}

void MainBook::UpdateTabIcon(clEditor* editor)
{
    const int where = PageIndexOf(editor);
    if (where == wxNOT_FOUND) {
        return;
    }
    BitmapLoader* icons = clGetManager()->GetStdIcons();
    const bool read_only =
        !editor->IsEditable() || (!editor->IsMissingOnDisk() && FileUtils::IsFileReadOnly(editor->GetFileName()));
    m_book->SetPageBitmap(
        where,
        read_only ? icons->LoadBitmap("lock") : icons->GetBitmapForFile(editor->GetFileName().GetFullName(), false));
}

void MainBook::OnBitmapsUpdated(clCommandEvent& e)
{
    e.Skip();
    for (clEditor* editor : GetAllEditors()) {
        UpdateTabIcon(editor);
    }
}

long MainBook::GetBookStyle() { return 0; }

bool MainBook::DoSelectPage(wxWindow* win)
{
    if (win == nullptr) {
        return false;
    }

    clEditor* editor = EditorOf(win);
    // The event of the changed page can come after RestoreFocus(): the keyboard still stays in the list of the files
    const wxWindow* focus = wxWindow::FindFocus();
    const bool keep_focus = m_openingPreview || (IsPreview(win) && focus && focus != m_book &&
                                                 !m_book->IsDescendant(const_cast<wxWindow*>(focus)));
    if (editor && !keep_focus) {
        // SetActive() moves the focus to what is visible, also for a page that hosts the editor
        editor->SetActive();
    } else if (editor && !editor->IsDetached()) {
        // The keyboard stays in the list of the files, but the title is for the visible file
        clMainFrame::Get()->SetFrameTitle(editor);
    }

    // Remove context menu if needed
    DoHandleFrameMenu(editor);

    if (!editor) {
        clMainFrame::Get()->SetFrameTitle(nullptr);
        clMainFrame::Get()->GetStatusBar()->SetLinePosColumn(wxEmptyString);
        EventNotifier::Get()->SendCommandEvent(wxEVT_CMD_PAGE_CHANGED, win);

        // update the find bar STC control
        auto stc = dynamic_cast<wxStyledTextCtrl*>(win);
        if (stc) {
            m_findBar->SetEditor(stc);
        }

    } else {
        wxCommandEvent event(wxEVT_ACTIVE_EDITOR_CHANGED);
        event.SetString(FileUtils::RealPath(editor->GetFileName().GetFullPath()));
#ifdef __WXGTK__
        EventNotifier::Get()->ProcessEvent(event);
#else
        EventNotifier::Get()->AddPendingEvent(event);
#endif
    }
    return true;
}

void MainBook::OnPageChanged(wxBookCtrlEvent& e)
{
    e.Skip();
    int newSel = e.GetSelection();
    if (newSel != wxNOT_FOUND && m_reloadingDoRaise) {
        wxWindow* win = m_book->GetPage((size_t)newSel);
        if (win) {
            SelectPage(win);
        }
    }

    // Cancel any tooltip
    clEditor::Vec_t editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); ++i) {
        // Cancel any calltip when switching from the editor
        editors.at(i)->DoCancelCalltip();
    }
    DoUpdateNotebookTheme();
#if wxHAS_MINIMAP
    SelectMinimapForCurrentPage();
#endif
}

#if wxHAS_MINIMAP
clStyledTextCtrlMiniMap* MainBook::CreateMinimapForEditor(wxStyledTextCtrl* ctrl)
{
    auto minimap = new MyMiniMap(m_miniMapsBook, ctrl);
    return minimap;
}

void MainBook::ShowMiniMap(bool show)
{
    if (show) {
        if (!m_miniMapsBook->IsShown()) {
            m_miniMapsBook->Show();
            SendSizeEvent();
        }
    } else {
        if (m_miniMapsBook->IsShown()) {
            m_miniMapsBook->Hide();
            SendSizeEvent();
        }
    }
}

void MainBook::SelectMinimapForCurrentPage()
{
    wxWindow* curpage = m_book->GetCurrentPage();
    auto editor = curpage == nullptr ? nullptr : clEditorFromPage(curpage);
    if (editor) {
        // an editor
        auto ctrl = editor->GetCtrl();
        SelectMinimapForEditor(ctrl);
    } else {
        SelectMinimapForEditor(nullptr);
    }
}

clStyledTextCtrlMiniMap* MainBook::SelectMinimapForEditor(wxStyledTextCtrl* ctrl)
{
    if (ctrl == nullptr || !m_showMiniMap) {
        // Hide the minimap view
        ShowMiniMap(false);

        // For performance reason, if we don't show the mini-map, delete all the mini-maps.
        if (m_miniMapsBook->GetPageCount()) {
            m_miniMapsBook->DeleteAllPages();
        }
        return nullptr;
    }

    auto where = FindMiniMapIndexForEditor(ctrl);
    if (where != wxNOT_FOUND) {
        ShowMiniMap(true);
        m_miniMapsBook->SetSelection(where);
        return dynamic_cast<clStyledTextCtrlMiniMap*>(m_miniMapsBook->GetPage(where));
    }

    // If we reached here, we could not locate a mini-map for the editor, add one.
    auto minimap = CreateMinimapForEditor(ctrl);
    static size_t counter{0};
    wxString title = "Minimap_" + std::to_string(++counter);
    m_miniMapsBook->AddPage(minimap, title, false);
    CallAfter(&MainBook::MiniMapChangeSelection, minimap);

    // And finally, ensure that the mini-map view is visible.
    ShowMiniMap(true);
    return minimap;
}

void MainBook::MiniMapChangeSelection(wxWindow* win)
{
    int where = m_miniMapsBook->FindPage(win);
    if (where != wxNOT_FOUND) {
        m_miniMapsBook->ChangeSelection(where);
    }
}

int MainBook::FindMiniMapIndexForEditor(wxStyledTextCtrl* ctrl)
{
    if (m_miniMapsBook->GetPageCount() == 0) {
        return wxNOT_FOUND;
    }

    // Locate the mini-map associated with this editor and select it.
    for (size_t index = 0; index < m_miniMapsBook->GetPageCount(); ++index) {
        auto page = m_miniMapsBook->GetPage(index);

        auto minimap = dynamic_cast<clStyledTextCtrlMiniMap*>(page);
        if (minimap == nullptr) {
            continue;
        }

        if (reinterpret_cast<wxWindow*>(minimap->GetClientData()) == ctrl) {
            return static_cast<int>(index);
        }
    }
    return wxNOT_FOUND;
}

void MainBook::SetShowMiniMap(bool b)
{
    m_showMiniMap = b;
    clConfig::Get().Write("mainbook.show_minimap", m_showMiniMap);
    auto ctrl = !m_showMiniMap ? nullptr : dynamic_cast<wxStyledTextCtrl*>(m_book->GetCurrentPage());
    SelectMinimapForEditor(ctrl);
}

bool MainBook::IsMiniMapInSync()
{
    if (!m_miniMapsBook->IsShown()) {
        return true;
    }

    auto ctrl = clEditorFromPage(m_book->GetCurrentPage());
    if (ctrl == nullptr) {
        // No editor? the mini-map should be hidden.
        return m_miniMapsBook->IsShown() == false;
    }

    auto stc = ctrl->GetCtrl();
    int where = FindMiniMapIndexForEditor(stc);
    if (where == wxNOT_FOUND) {
        return false;
    }
    return where == m_miniMapsBook->GetSelection();
}

#endif

void MainBook::DoUpdateNotebookTheme() {}
wxWindow* MainBook::GetCurrentPage()
{
    CHECK_PTR_RET_NULL(m_book);
    return m_book->GetCurrentPage();
}

int MainBook::GetCurrentPageIndex()
{
    if (m_book == nullptr) {
        return wxNOT_FOUND;
    };
    return m_book->GetSelection();
}

void MainBook::OnClosePage(wxBookCtrlEvent& e)
{
    CHECK_PTR_RET(m_book);

    clWindowUpdateLocker locker(this);
    int where = e.GetSelection();
    if (where == wxNOT_FOUND) {
        return;
    }
    wxWindow* page = m_book->GetPage((size_t)where);
    if (page) {
        ClosePage(page);
    }
}

void MainBook::OnDebugEnded(clDebugEvent& e) { e.Skip(); }

void MainBook::DoHandleFrameMenu(clEditor* editor) { wxUnusedVar(editor); }

void MainBook::OnPageChanging(wxBookCtrlEvent& e)
{
    CHECK_PTR_RET(m_book);
    clEditor* editor = GetActiveEditor();
    if (editor) {
        editor->CallTipCancel();
    }
    e.Skip();
}

void MainBook::SetViewWordWrap(bool b)
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->SetWrapMode(b ? wxSTC_WRAP_WORD : wxSTC_WRAP_NONE);
    }
}

void MainBook::OnInitDone(wxCommandEvent& e)
{
    e.Skip();
    m_initDone = true;
    // Show the welcome page, but only if there are no open files
    if (GetPageCount() == 0) {
        ShowWelcomePage(true);
    }
}

wxWindow* MainBook::GetPage(size_t page) { return m_book->GetPage(page); }

bool MainBook::ClosePage(const wxString& text)
{
    int numPageClosed(0);
    bool closed = ClosePage(FindPage(text));
    while (closed) {
        ++numPageClosed;
        closed = ClosePage(FindPage(text));
    }
    return numPageClosed > 0;
}

size_t MainBook::GetPageCount() const { return m_book->GetPageCount(); }

void MainBook::OnWorkspaceReloadEnded(clWorkspaceEvent& e)
{
    e.Skip();
    m_isWorkspaceReloading = false;
}

void MainBook::OnWorkspaceReloadStarted(clWorkspaceEvent& e)
{
    e.Skip();
    m_isWorkspaceReloading = true;
}

void MainBook::ClosePageVoid(wxWindow* win) { ClosePage(win); }

void MainBook::CloseAllButThisVoid(wxWindow* win) { CloseAllButThis(win); }

void MainBook::CloseAllVoid(bool cancellable)
{
    // Leave the pinned tabs. Without them there is a faster way
    std::vector<wxWindow*> pages = m_book->GetPagesInDisplayOrder();
    if (std::any_of(pages.begin(), pages.end(), [this](wxWindow* page) { return IsPinned(page); })) {
        std::vector<clEditor*> editors = GetAllEditors();
        std::erase_if(editors, [this](clEditor* editor) { return IsPinned(editor); });
        if (CloseEditors(editors)) {
            for (wxWindow* page : pages) {
                // The pages without an editor, for example an image
                if (m_book->GetPageIndex(page) != wxNOT_FOUND && !IsPinned(page)) {
                    ClosePage(page);
                }
            }
        }
        return;
    }

    CloseAll(cancellable);
    if (!clWorkspaceManager::Get().IsWorkspaceOpened()) {
        ShowWelcomePage(true);
    }
}

void MainBook::CreateSession(SessionEntry& session)
{
    std::vector<clEditor*> editors = GetAllEditors();

    // Remove editors which belong to the SFTP
    std::vector<clEditor*> editorsTmp;
    for (clEditor* editor : editors) {
        IEditor* ieditor = dynamic_cast<IEditor*>(editor);
        if (ieditor->GetClientData("sftp") == nullptr) {
            editorsTmp.push_back(editor);
        }
    }

    editors.swap(editorsTmp);

    session.SetSelectedTab(0);
    std::vector<TabInfo> vTabInfoArr;
    for (size_t i = 0; i < editors.size(); i++) {

        if (editors[i] == GetActiveEditor()) {
            session.SetSelectedTab(vTabInfoArr.size());
        }
        TabInfo oTabInfo;
        oTabInfo.SetPinned(IsPinned(editors[i]));
        oTabInfo.SetFileName(editors[i]->GetFileName().GetFullPath());
        oTabInfo.SetFirstVisibleLine(editors[i]->GetFirstVisibleLine());
        oTabInfo.SetCurrentLine(editors[i]->GetCurrentLine());

        wxArrayString astrBookmarks;
        editors[i]->StoreMarkersToArray(astrBookmarks);
        oTabInfo.SetBookmarks(astrBookmarks);

        std::vector<int> folds;
        editors[i]->StoreCollapsedFoldsToArray(folds);
        oTabInfo.SetCollapsedFolds(folds);
        oTabInfo.SetReadOnly(!editors[i]->IsEditable());

        vTabInfoArr.push_back(oTabInfo);
    }
    session.SetTabInfoArr(vTabInfoArr);

#if CL_SAVE_EDITOR_SPLIT
    session.SetTabLayout(wxEmptyString);
    if (m_book->GetAllTabCtrls().size() > 1) {
        // For each page of the notebook: its number in the session
        std::vector<int> numbers(m_book->GetPageCount(), wxNOT_FOUND);
        for (size_t i = 0; i < editors.size(); i++) {
            const int page = PageIndexOf(editors[i]);
            if (page != wxNOT_FOUND) {
                numbers[page] = static_cast<int>(i);
            }
        }
        std::set<int> shown;
        for (wxAuiTabCtrl* tabs : m_book->GetAllTabCtrls()) {
            const int active = tabs->GetActivePage();
            const int page = active == wxNOT_FOUND ? wxNOT_FOUND : PageIndexOf(tabs->GetWindowFromIdx(active));
            if (page != wxNOT_FOUND && numbers[page] != wxNOT_FOUND) {
                shown.insert(numbers[page]);
            }
        }
        SessionSplitSaver saver{numbers, shown};
        m_book->SaveLayout("editors", saver);
        session.SetTabLayout(saver.GetXML());
    }
#endif

    // Set the "Find In Files" file mask for this workspace
    FindReplaceData frd;
    frd.SetName("FindInFilesData");
    clConfig::Get().ReadItem(frd);
    session.SetFindInFilesMask(frd.GetSelectedMask());
}

void MainBook::ShowTabBar(bool b) { wxUnusedVar(b); }

void MainBook::CloseTabsToTheRight(wxWindow* win)
{
    wxBusyCursor bc;
    // clWindowUpdateLocker locker(this);

    // Only the tabs of the same group are at the right of this one
    const std::vector<wxWindow*> pages = m_book->GetPagesOfGroup(PageOf(win));
    auto iter = std::find(pages.begin(), pages.end(), PageOf(win));
    if (iter == pages.end()) {
        return;
    }

    std::vector<wxWindow*> tabsToClose;
    std::copy_if(
        iter + 1, pages.end(), std::back_inserter(tabsToClose), [this](wxWindow* page) { return !IsPinned(page); });
    // start from right to left
    std::reverse(tabsToClose.begin(), tabsToClose.end());
    if (tabsToClose.empty())
        return;

    wxWindowUpdateLocker locker{m_book};
    for (size_t i = 0; i < tabsToClose.size(); ++i) {
        ClosePage(tabsToClose.at(i));
    }
    if (m_book->GetSizer()) {
        m_book->GetSizer()->Layout();
    }
}

void MainBook::MovePage(bool movePageRight) { m_book->MoveCurrentTab(movePageRight); }

void MainBook::OnThemeChanged(clCommandEvent& e)
{
    e.Skip();
#if 0
    SetBackgroundColour(clSystemSettings::GetDefaultPanelColour());
#if !CL_USE_NATIVEBOOK
    m_book->SetBackgroundColour(clSystemSettings::GetDefaultPanelColour());
    DoUpdateNotebookTheme();
#endif
    // force a redrawing of the main notebook
    m_book->SetStyle(m_book->GetStyle());
#endif
}

void MainBook::OnEditorSettingsChanged(wxCommandEvent& e)
{
    e.Skip();
    DoUpdateNotebookTheme();
}

void MainBook::OnTabDClicked(wxBookCtrlEvent& e)
{
    e.Skip();
    KeepTab(m_book->GetPage(e.GetSelection()));
}

void MainBook::OnTabMoved(wxBookCtrlEvent& e)
{
    e.Skip();
    if (e.GetSelection() != wxNOT_FOUND) {
        KeepTab(m_book->GetPage(e.GetSelection()));
    }
}

bool MainBook::IsPreview(wxWindow* win) const
{
    wxWindow* page = PageOf(win);
    return page && m_book->GetTabState(page).preview;
}

wxWindow* MainBook::GetPreviewPage() const
{
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        if (m_book->GetTabState(m_book->GetPage(i)).preview) {
            return m_book->GetPage(i);
        }
    }
    return nullptr;
}

void MainBook::KeepTab(wxWindow* win)
{
    if (IsPreview(win)) {
        wxWindow* page = PageOf(win);
        clTabState state = m_book->GetTabState(page);
        state.preview = false;
        m_book->SetTabState(page, state);
    }
}

bool MainBook::IsPinned(wxWindow* win) const { return m_book->IsPinned(PageIndexOf(win)); }

void MainBook::PinTab(wxWindow* win, bool pin)
{
    if (wxWindow* page = PageOf(win)) {
        KeepTab(page);
        m_book->PinWindow(page, pin);
    }
}

void MainBook::RestoreFocus()
{
    m_openingPreview = false;
    wxWindow* focus = wxWindow::FindFocus();
    if (m_focusBeforePreview && m_focusBeforePreview != focus && !m_book->IsDescendant(m_focusBeforePreview)) {
        m_focusBeforePreview->SetFocus();
    }
    m_focusBeforePreview = nullptr;
}

void MainBook::ScheduleUpdateTabFolders()
{
    if (!m_tabFoldersPending) {
        m_tabFoldersPending = true;
        CallAfter(&MainBook::UpdateTabFolders);
    }
}

void MainBook::UpdateTabFolders()
{
    m_tabFoldersPending = false;

    std::unordered_map<wxString, std::vector<clEditor*>> editors_by_label;
    for (clEditor* editor : GetAllEditors()) {
        editors_by_label[GetPageTitle(editor)].push_back(editor);
    }

    for (const auto& [label, editors] : editors_by_label) {
        // The end of the path that is different for each file
        std::vector<wxString> folders(editors.size());
        if (editors.size() > 1) {
            constexpr size_t kMaxParts = 10;
            for (size_t parts = 1; parts <= kMaxParts; ++parts) {
                for (size_t i = 0; i < editors.size(); ++i) {
                    folders[i] = FileUtils::GetFileNameWithDirPart(editors[i]->GetRemotePathOrLocal(), parts);
                    folders[i] = folders[i].BeforeLast('/');
                }
                if (std::set<wxString>(folders.begin(), folders.end()).size() == folders.size()) {
                    break;
                }
            }
        }
        for (size_t i = 0; i < editors.size(); ++i) {
            wxWindow* page = PageOf(editors[i]);
            clTabState state = m_book->GetTabState(page);
            state.description = folders[i];
            m_book->SetTabState(page, state);
        }
    }
}

void MainBook::MakePreview(wxWindow* page)
{
    wxWindow* old_preview = GetPreviewPage();
    clTabState state = m_book->GetTabState(page);
    state.preview = true;
    m_book->SetTabState(page, state);
    if (old_preview) {
        m_book->PlaceTabAfter(page, old_preview);
        SelectPage(page);
        ClosePage(old_preview);
    }
}

void MainBook::DoOpenImageViewer(const wxFileName& filename, bool preview)
{
    // The image is open already?
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        wxWindow* page = m_book->GetPage(i);
        if (dynamic_cast<clImageViewer*>(page) && m_book->GetPageToolTip(i) == filename.GetFullPath()) {
            if (!preview) {
                KeepTab(page);
            }
            SelectPage(page);
            return;
        }
    }

    clImageViewer* imageViewer = new clImageViewer(m_book, filename);
    size_t pos = m_book->GetPageCount();
    m_book->AddPage(imageViewer, filename.GetFullName(), true);
    m_book->SetPageToolTip(pos, filename.GetFullPath());
    if (preview) {
        MakePreview(imageViewer);
    }
    if (GetWelcomePage(false) && GetWelcomePage(false)->IsShown())
        ShowWelcomePage(false);
}

void MainBook::OnPathMoved(clFileSystemEvent& event)
{
    event.Skip();
    const wxString old_path = event.GetPath();
    const wxString new_path = event.GetNewpath();
    const wxString old_folder = old_path + wxFileName::GetPathSeparator();
    for (clEditor* editor : GetAllEditors()) {
        if (editor->IsRemoteFile()) {
            continue;
        }
        const wxString path = editor->GetFileName().GetFullPath();
        wxString new_file;
        if (path == old_path) {
            new_file = new_path;
        } else if (path.StartsWith(old_folder)) {
            new_file = new_path + wxFileName::GetPathSeparator() + path.Mid(old_folder.length());
        } else {
            continue;
        }

        editor->FileMoved(new_file);
        wxWindow* page = PageOf(editor);
        m_book->SetPageToolTip(PageIndexOf(page), new_file);
        SetPageTitle(page, new_file, editor->GetModify());
    }
    ScheduleUpdateTabFolders();
    clMainFrame::Get()->SetFrameTitle(GetActiveEditor());
}

void MainBook::OnTabLabelContextMenu(wxBookCtrlEvent& e)
{
    e.Skip();
    wxWindow* book = static_cast<wxWindow*>(e.GetEventObject());
    if (book == m_book) {
        e.Skip(false);
        // trigger the context menu for the tab that it was used on
        DoShowTabLabelContextMenu(e.GetSelection());
    }
}

bool MainBook::ClosePage(IEditor* editor, bool notify)
{
    wxWindow* page = dynamic_cast<wxWindow*>(editor->GetCtrl());
    if (!page)
        return false;
    int pos = PageIndexOf(page);
    return (pos != wxNOT_FOUND) && (m_book->DeletePage(pos, true));
}

void MainBook::DoOpenFile(const wxString& filename, const wxString& content)
{
    clEditor* editor = OpenFile(filename);
    if (editor && !content.IsEmpty()) {
        editor->SetText(content);
    }
}

void MainBook::OnColoursAndFontsChanged(clCommandEvent& e)
{
    e.Skip();
    DoUpdateEditorsThemes();
}

void MainBook::DoUpdateEditorsThemes()
{
    std::vector<clEditor*> editors = GetAllEditors();
    for (size_t i = 0; i < editors.size(); i++) {
        editors[i]->SetSyntaxHighlight(editors[i]->GetContext()->GetName());
    }

    if (GetActiveEditor()) {
        // request for new semantics tokens for the active editor
        LSP::Manager::GetInstance().SemanticTokens(GetActiveEditor());
    }

#if wxHAS_MINIMAP
    for (size_t i = 0; i < m_miniMapsBook->GetPageCount(); ++i) {
        auto page = m_miniMapsBook->GetPage(i);
        clStyledTextCtrlMiniMap* mm = dynamic_cast<clStyledTextCtrlMiniMap*>(page);
        if (mm == nullptr || mm->GetClientData() == nullptr) {
            return;
        }

        // Copy the settings from the main editor to the minimap.
        auto editor = reinterpret_cast<wxStyledTextCtrl*>(mm->GetClientData());
        clSTCHelper::CopySettingsFrom(editor, mm);
    }
#endif
}

void MainBook::OnSettingsChanged(wxCommandEvent& e)
{
    e.Skip();
    ApplyTabLabelChanges();

#if !MAINBOOK_AUIBOOK
    m_book->EnableStyle(kNotebook_CloseButtonOnActiveTab, EditorConfigST::Get()->GetOptions()->IsTabHasXButton());
    m_book->EnableStyle(
        kNotebook_MouseScrollSwitchTabs, EditorConfigST::Get()->GetOptions()->IsMouseScrollSwitchTabs());
#endif
}

clEditor* MainBook::OpenFile(const BrowseRecord& rec)
{
    clEditor* editor = OpenFile(rec.filename, rec.project, wxNOT_FOUND, wxNOT_FOUND, OF_None, true);
    if (editor) {
        // Determine the best position for the caret
        editor->CenterLine(rec.lineno, rec.column);
    }
    return editor;
}

void MainBook::DoShowTabLabelContextMenu(size_t tabIdx)
{
    if (tabIdx >= m_book->GetPageCount()) {
        return;
    }

    clEditor* editor = clEditorFromPage(m_book->GetPage(tabIdx));
    wxMenu* contextMenu{nullptr};
    if (editor == nullptr)
        contextMenu = clXmlResource::Get().LoadMenu(wxT("non_editor_tab_right_click"));
    else
        contextMenu = clXmlResource::Get().LoadMenu(wxT("editor_tab_right_click"));

    if (auto* pin_item = contextMenu->FindItem(XRCID("pin_tab"))) {
        pin_item->SetItemLabel(m_book->IsPinned(tabIdx) ? _("Unpin Tab") : _("Pin Tab"));
    }
    if (editor && !editor->IsEditorModified()) {
        // Nothing to save. Keep the menu short
        contextMenu->Destroy(XRCID("save_file"));
    }

    // Notify the plugins about the tab label context menu
    clContextMenuEvent event(wxEVT_CONTEXT_MENU_TAB_LABEL);
    event.SetMenu(contextMenu);
    event.SetEditor(m_book->GetPage(tabIdx));
    EventNotifier::Get()->ProcessEvent(event);

    contextMenu->SetClientData((void*)m_book->GetPage(tabIdx));
    contextMenu = event.GetMenu();

    clKeyboardManager::Get()->UpdateMenuShortcuts(*contextMenu);
    m_book->PopupMenu(contextMenu);
    wxDELETE(contextMenu);
}

void MainBook::InitWelcomePage()
{
    m_welcomePage = GetWelcomePage(true);
    ShowWelcomePage(true);
}

void MainBook::DoShowWindow(wxWindow* win, bool show)
{
    wxUnusedVar(win);
    wxUnusedVar(show);
}

void MainBook::ShowWelcomePage(bool show)
{
    CHECK_PTR_RET(m_welcomePage);
    if (show) {
#if wxHAS_MINIMAP
        GetSizer()->Show(m_mainView, false);
#else
        GetSizer()->Show(m_book, false);
#endif
        GetSizer()->Show(m_welcomePage, true);
        m_welcomePage->SelectSomething();

    } else {
#if wxHAS_MINIMAP
        GetSizer()->Show(m_mainView, true);
#else
        GetSizer()->Show(m_book, true);
#endif
        GetSizer()->Show(m_welcomePage, false);
    }
    GetSizer()->Layout();
}

void MainBook::ShowQuickBarForPlugins()
{
    // Implement this
    if (m_findBar) {
        m_findBar->ShowForPlugins();
    }
}

void MainBook::ShowQuickBar(bool show_it)
{
    if (m_findBar) {
        if (show_it) {
            if (m_findBar->IsShown())
                return;

            m_findBar->Show(true);

        } else {
            // hide it
            if (!m_findBar->IsShown())
                return;

            m_findBar->Show(false);
        }
    }
}

void MainBook::ShowQuickBar(const wxString& findWhat, bool showReplace)
{
    if (m_findBar) {
        m_findBar->Show(findWhat, showReplace);
    }
}

void MainBook::OnEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    IEditor* editor = GetActiveEditor();

#if wxHAS_MINIMAP
    auto minimap = SelectMinimapForEditor(editor == nullptr ? nullptr : editor->GetCtrl());
    if (minimap && editor) {
        clSTCHelper::CopySettingsFrom(editor->GetCtrl(), minimap);
    }
#endif

    if (editor) {
        m_findBar->SetEditor(editor->GetCtrl());
        return;
    }
    m_findBar->SetEditor(nullptr);
}

void MainBook::OnAllEditorClosed(wxCommandEvent& event)
{
    event.Skip();
    m_findBar->SetEditor(nullptr);

#if wxHAS_MINIMAP
    if (m_miniMapsBook->GetPageCount()) {
        m_miniMapsBook->DeleteAllPages();
    }
    SelectMinimapForEditor(nullptr);
#endif
}

void MainBook::SetFindBar(FindBar* findBar)
{
    if (m_findBar)
        return;
    m_findBar = findBar;
    EventNotifier::Get()->Bind(wxEVT_ALL_EDITORS_CLOSED, &MainBook::OnAllEditorClosed, this);
    EventNotifier::Get()->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &MainBook::OnEditorChanged, this);
}

void MainBook::SetPageTitle(wxWindow* win, const wxFileName& filename, bool modified)
{
    wxWindow* page = PageOf(win);
    if (page == nullptr) {
        return;
    }
    clTabState state = m_book->GetTabState(page);
    state.modified = modified;
    if (modified) {
        // The file is not only looked at
        state.preview = false;
    }
    m_book->SetTabState(page, state);
    clEditor* editor = EditorOf(page);
    wxString label = CreateLabel(filename);
    if (editor && editor->IsMissingOnDisk()) {
        label << " " << _("(deleted)");
    }
    SetPageTitle(page, label);
    if (editor) {
        // "Save as" can change the type of the file
        UpdateTabIcon(editor);
    }
}

wxString MainBook::CreateLabel(const wxFileName& fn) const
{
    return FileUtils::GetFileNameWithDirPart(fn.GetFullPath(), EditorConfigST::Get()->GetOptions()->GetTabShowPath());
}

int MainBook::GetBitmapIndexOrAdd(const wxString& name)
{
    wxUnusedVar(name);
    return wxNOT_FOUND;
}

WelcomePage* MainBook::GetWelcomePage(bool createIfMissing)
{
    if (m_welcomePage == nullptr && createIfMissing) {
        m_welcomePage = new WelcomePage(this);
        m_welcomePage->Hide();
        GetSizer()->Add(m_welcomePage, 1, wxEXPAND);
        m_welcomePage->Bind(wxEVT_WELCOMEPAGE_CLOSE_BUTTON_CLICKED, &MainBook::OnHideWelcomePage, this);
    }
    return m_welcomePage;
}

clEditor* MainBook::OpenFileAsync(const wxString& file_name, std::function<void(IEditor*)>&& callback)
{
    wxString real_path = FileUtils::RealPath(file_name, true);

    // The file does not exist
    if (!wxFileName::Exists(real_path)) {
        // Try a remote approach
        clDEBUG() << "The file:" << real_path << "does not exist locally. Trying to remote downloading it" << endl;
        clCommandEvent event_download{wxEVT_DOWNLOAD_FILE};
        event_download.SetFileName(file_name); // we use the original path

        if (EventNotifier::Get()->ProcessEvent(event_download)) {
            clDEBUG() << "Remote file:" << file_name << "successfully downloaded into:" << event_download.GetFileName()
                      << endl;
            real_path = event_download.GetFileName();
        }
    }

    auto editor = FindEditor(real_path);
    if (editor) {
        push_callback(std::move(callback), real_path);
        bool is_active = GetActiveEditor() == editor;
        if (!is_active) {
            // make this file the active
            int index = PageIndexOf(editor);
            m_book->SetSelection(index);
        }
    } else {
        editor = OpenFile(file_name);
        if (editor) {
            push_callback(std::move(callback), real_path);
        }
    }

    if (editor && !m_restoringSession) {
        // Deferred. The focus goes to what is visible: for a page that hosts the editor it can be the document
        editor->CallAfter([editor, this]() {
            if (auto* host = clEditorHostFromPage(PageOf(editor))) {
                host->FocusContent();
            } else {
                editor->SetFocus();
            }
        });
    }
    return editor;
}

void MainBook::push_callback(std::function<void(IEditor*)>&& callback, const wxString& fullpath)
{
    // register a callback for this insert
    wxString key = create_platform_filepath(fullpath);
    if (m_callbacksTable.count(key) == 0) {
        m_callbacksTable.insert({key, {}});
    }
    m_callbacksTable[key].emplace_back(std::move(callback));
}

bool MainBook::has_callbacks(const wxString& fullpath) const
{
    wxString key = create_platform_filepath(fullpath);
    return !m_callbacksTable.empty() && (m_callbacksTable.count(key) > 0);
}

void MainBook::execute_callbacks_for_file(const wxString& fullpath)
{
    wxString key = create_platform_filepath(fullpath);
    if (!has_callbacks(key)) {
        return;
    }

    auto& V = m_callbacksTable[key];
    if (V.empty()) {
        return; // cant really happen
    }

    IEditor* editor = FindEditor(fullpath);
    CHECK_PTR_RET(editor);

    for (auto& callback : V) {
        callback(editor);
    }

    // remove the callbacks
    m_callbacksTable.erase(key);
}

void MainBook::OnIdle(wxIdleEvent& event)
{
    event.Skip();

    // The interval between idle events can not be under 200ms
    static clIdleEventThrottler event_throttler{200};
    if (!event_throttler.CanHandle()) {
        return;
    }

#if wxHAS_MINIMAP
    // Make sure that the mini-map & the main edit are in-sync
    if (!IsMiniMapInSync()) {
        SelectMinimapForCurrentPage();
    }
#endif

    // avoid processing if not really needed
    if (!m_initDone || (m_book->GetPageCount() == 0) || m_callbacksTable.empty()) {
        return;
    }

    auto editor = GetActiveEditor();
    CHECK_PTR_RET(editor);

    execute_callbacks_for_file(FileUtils::RealPath(editor->GetFileName().GetFullPath(), true));
}

void MainBook::OnEditorModified(clCommandEvent& event) { event.Skip(); }

void MainBook::OnEditorSaved(clCommandEvent& event) { event.Skip(); }

void MainBook::OnSessionLoaded(clCommandEvent& event) { event.Skip(); }

void MainBook::OnHideWelcomePage(clCommandEvent& event)
{
    wxUnusedVar(event);
    ShowWelcomePage(false);
}
