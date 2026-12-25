//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2014 Eran Ifrah
// file name            : WelcomePage.cpp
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

#include "WelcomePage.h"

#include "DataViewTypeHelper.h"
#include "Keyboard/clKeyboardManager.h"
#include "Theme/clTheme.hpp"
#include "UnicodeSymbols.hpp"
#include "bitmap_loader.h"
#include "clStartPanel.hpp"
#include "clSystemSettings.h"
#include "cl_config.h"
#include "drawingutils.h"
#include "event_notifier.h"
#include "fileextmanager.h"
#include "frame.h"
#include "imanager.h"
#include "macros.h"
#include "manager.h"

#include <algorithm>
#include <wx/arrstr.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

wxDEFINE_EVENT(wxEVT_WELCOMEPAGE_CLOSE_BUTTON_CLICKED, clCommandEvent);

namespace
{

// The columns of the workspaces list
constexpr unsigned kColName = 0;
constexpr unsigned kColAccount = 1;
constexpr unsigned kColType = 2;
constexpr unsigned kColPath = 3;
const wxString kLocalHost = "localhost";
const wxString kBeginnerAnswer = "welcome/new-to-cpp";

/// Symbol shown before the account name: a house for this machine, a network symbol for a remote one
wxString GetAccountSymbol(bool is_local) { return GetUnicodeSymbol(is_local ? IconType::kHouse : IconType::kNetwork); }

/// The account name. A workspace without an account is a workspace on this machine
wxString GetAccountName(const WelcomePageItemData& cd) { return cd.account.empty() ? kLocalHost : cd.account; }

/// The text of the cell of `cd` in column `column`
wxString GetCellText(const WelcomePageItemData& cd, unsigned column)
{
    switch (column) {
    case kColName:
        return cd.name;
    case kColAccount:
        return GetAccountSymbol(cd.account.empty()) + " " + GetAccountName(cd);
    case kColType:
        return cd.workspace_type;
    case kColPath:
        return cd.path;
    default:
        return wxEmptyString;
    }
}

/// The text to sort by. Same as the cell text, but without the account symbol
wxString GetSortKey(const WelcomePageItemData& cd, unsigned column)
{
    return column == kColAccount ? GetAccountName(cd) : GetCellText(cd, column);
}

} // namespace

WelcomePage::WelcomePage(wxWindow* parent)
    : WelcomePageBase(parent)
{
    CreateContent();
    ::AdjustDataViewAlternateColour(m_dvTreeCtrlWorkspaces);
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &WelcomePage::OnThemeChanged, this);
    EventNotifier::Get()->Bind(wxEVT_KEYBOARD_SHORTCUTS_UPDATED, &WelcomePage::OnShortcutsUpdated, this);

    m_closeButton->SetBitmap(clGetManager()->GetStdIcons()->LoadBitmap("file_close", 24));

    // Add the columns only if the base class did not create them
    if (m_dvTreeCtrlWorkspaces->GetColumnCount() == 0) {
        m_dvTreeCtrlWorkspaces->AppendIconTextColumn(
            _("Name"), wxDATAVIEW_CELL_INERT, wxCOL_WIDTH_AUTOSIZE, wxALIGN_LEFT, wxDATAVIEW_COL_RESIZABLE);
        m_dvTreeCtrlWorkspaces->AppendTextColumn(
            _("Account"), wxDATAVIEW_CELL_INERT, wxCOL_WIDTH_AUTOSIZE, wxALIGN_LEFT, wxDATAVIEW_COL_RESIZABLE);
        m_dvTreeCtrlWorkspaces->AppendTextColumn(
            _("Type"), wxDATAVIEW_CELL_INERT, wxCOL_WIDTH_AUTOSIZE, wxALIGN_LEFT, wxDATAVIEW_COL_RESIZABLE);
        m_dvTreeCtrlWorkspaces->AppendTextColumn(
            _("Path"), wxDATAVIEW_CELL_INERT, wxCOL_WIDTH_AUTOSIZE, wxALIGN_LEFT, wxDATAVIEW_COL_RESIZABLE);
    }

    // All the columns can be sorted by clicking their header. The sorting is done by us (see OnColumnHeaderClick), as
    // the default sorting of the control cannot compare the "Name" column (icon + text)
    for (unsigned i = 0; i < m_dvTreeCtrlWorkspaces->GetColumnCount(); ++i) {
        m_dvTreeCtrlWorkspaces->GetColumn(i)->SetSortable(true);
    }
    m_dvTreeCtrlWorkspaces->Bind(wxEVT_DATAVIEW_COLUMN_HEADER_CLICK, &WelcomePage::OnColumnHeaderClick, this);
    m_typeHelper = std::make_unique<DataViewTypeHelper>(m_dvTreeCtrlWorkspaces);

    UpdateColours();
    UpdateRecentWorkspaces();
#if CL_USE_NATIVEBOOK
    Show();
#endif
    GetSizer()->Layout();
    SelectSomething();
}

void WelcomePage::CreateContent()
{
    // The panels of the base class are replaced by two columns
    m_mainPanel->Hide();
    GetSizer()->Detach(m_mainPanel);
    m_content = new wxPanel(this);
    m_dvTreeCtrlWorkspaces->GetContainingSizer()->Detach(m_dvTreeCtrlWorkspaces);
    m_dvTreeCtrlWorkspaces->Reparent(m_content);
    m_closeButton->GetContainingSizer()->Detach(m_closeButton);
    m_closeButton->Reparent(m_content);
    m_closeButton->SetWindowStyleFlag(wxBORDER_NONE | wxBU_EXACTFIT);
    m_closeButton->SetMinSize(wxSize(clTheme::Scale(28), clTheme::Scale(28)));
    m_closeButton->SetToolTip(_("Close"));

    const int padding = clTheme::Get(clThemeSize::kPadding);
    const auto add_title = [this, padding](wxSizer* sizer, const wxString& text) {
        auto* title = new wxStaticText(m_content, wxID_ANY, text);
        title->SetFont(title->GetFont().Larger().Bold());
        sizer->Add(title, wxSizerFlags().Border(wxTOP | wxBOTTOM, padding));
    };

    auto* left = new wxBoxSizer(wxVERTICAL);
    const auto add_link = [this, left](const wxString& bitmap, const wxString& text) {
        auto* link = new clLinkButton(m_content, wxID_ANY, bitmap, text);
        left->Add(link, wxSizerFlags().Expand());
        return link;
    };
    const auto add_command = [&](const wxString& bitmap, const wxString& text, const wxString& command) {
        auto* link = add_link(bitmap, text);
        link->Bind(wxEVT_BUTTON, [command](wxCommandEvent&) { clStartPanel::RunCommand(command); });
        return link;
    };
    const auto add_web_page = [&](const wxString& bitmap, const wxString& text, const wxString& url) {
        add_link(bitmap, text)->Bind(wxEVT_BUTTON, [url](wxCommandEvent&) { wxLaunchDefaultBrowser(url); });
    };

    add_title(left, _("Start"));
    AddBeginnerQuestion(left);
    AddNewProject(left);
    add_command("plus", _("Other project types..."), "new_workspace");
    add_command("file_new", _("New File"), "new_file");
    add_command("file_open", _("Open File..."), "open_file");
    add_command("folder-yellow-opened", _("Open Folder..."), "open_folder");
    add_command("workspace-button", _("Open Workspace..."), "switch_to_workspace");

    add_title(left, _("Look and keyboard"));
    auto* grid = new wxFlexGridSizer(2, padding, padding);
    grid->AddGrowableCol(1);
    m_coloursChoice = new wxChoice(m_content, wxID_ANY);
    m_keyboardChoice = new wxChoice(m_content, wxID_ANY);
    grid->Add(new wxStaticText(m_content, wxID_ANY, _("Colours")), wxSizerFlags().CenterVertical());
    grid->Add(m_coloursChoice, wxSizerFlags().Expand());
    grid->Add(new wxStaticText(m_content, wxID_ANY, _("Keyboard shortcuts")), wxSizerFlags().CenterVertical());
    grid->Add(m_keyboardChoice, wxSizerFlags().Expand());
    left->Add(grid, wxSizerFlags().Expand().Border(wxLEFT, padding));
    // GTK chooses the next entry when the wheel is turned over a closed list. That would change a setting by accident
    for (wxChoice* choice : {m_coloursChoice, m_keyboardChoice}) {
        choice->Bind(wxEVT_MOUSEWHEEL, [](wxMouseEvent&) {});
    }
    m_coloursChoice->Bind(wxEVT_CHOICE, &WelcomePage::OnColoursSelected, this);
    m_keyboardChoice->Bind(wxEVT_CHOICE, &WelcomePage::OnKeyboardSelected, this);

    add_title(left, _("Help"));
    add_web_page("git", _("CodeLite on GitHub"), "https://github.com/eranif/codelite");
    add_web_page("user", _("Chat on Gitter"), "https://gitter.im/eranif/codelite");

    auto* right = new wxBoxSizer(wxVERTICAL);
    add_title(right, _("Recent"));
    right->Add(m_dvTreeCtrlWorkspaces, wxSizerFlags(1).Expand());

    auto* columns = new wxBoxSizer(wxHORIZONTAL);
    columns->Add(left, wxSizerFlags(2).Expand().Border(wxALL, 3 * padding));
    columns->Add(right, wxSizerFlags(5).Expand().Border(wxALL, 3 * padding));

    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(m_closeButton, wxSizerFlags().Right().Border(wxTOP | wxRIGHT, padding));
    sizer->Add(columns, wxSizerFlags(1).Expand());
    m_content->SetSizer(sizer);
    GetSizer()->Add(m_content, wxSizerFlags(1).Expand());
    // The base class asks for a size that is too large for a small window
    SetMinClientSize(wxDefaultSize);
}

void WelcomePage::AddBeginnerQuestion(wxSizer* sizer)
{
    if (clConfig::Get().Read(kBeginnerAnswer, wxString()) != wxString()) {
        return;
    }
    const int padding = clTheme::Get(clThemeSize::kPadding);
    m_question = new wxPanel(m_content);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    auto* text = new wxStaticText(m_question, wxID_ANY, _("New to C++?"));
    auto* yes = new wxButton(m_question, wxID_ANY, _("Yes, Help Me Start"));
    auto* no = new wxButton(m_question, wxID_ANY, _("No"));
    row->Add(text, wxSizerFlags().CenterVertical());
    row->Add(yes, wxSizerFlags().CenterVertical().Border(wxLEFT, padding));
    row->Add(no, wxSizerFlags().CenterVertical().Border(wxLEFT, padding));
    m_question->SetSizer(row);
    sizer->Add(m_question, wxSizerFlags().Border(wxBOTTOM, padding));

    const auto answer = [this](const wxString& value) {
        clConfig::Get().Write(kBeginnerAnswer, value);
        // The button that was clicked is inside, so it can not be deleted now
        m_question->Hide();
        m_content->Layout();
    };
    yes->Bind(wxEVT_BUTTON, [answer](wxCommandEvent&) {
        answer("yes");
        clStartPanel::RunCommand("new_cpp_project");
    });
    no->Bind(wxEVT_BUTTON, [answer](wxCommandEvent&) { answer("no"); });
}

void WelcomePage::AddNewProject(wxSizer* sizer)
{
    const int padding = clTheme::Get(clThemeSize::kPadding);
    auto* button = new wxButton(m_content, wxID_ANY, _("New C++ Project"));
    button->SetFont(button->GetFont().Larger().Bold());
    button->SetMinSize(wxSize(-1, clTheme::Scale(44)));
    button->SetBackgroundColour(clTheme::Get(clThemeColour::kAccent));
    button->SetForegroundColour(clTheme::Get(clThemeColour::kAccentText));
    button->Bind(wxEVT_BUTTON, [](wxCommandEvent&) { clStartPanel::RunCommand("new_cpp_project"); });
    m_newProject = button;
    sizer->Add(button, wxSizerFlags().Expand());

    auto* text = new wxStaticText(m_content,
                                  wxID_ANY,
                                  _("Recommended. F5 builds and starts it, and libraries are downloaded and set up "
                                    "for you."));
    text->SetForegroundColour(clTheme::Get(clThemeColour::kDimText));
    text->Wrap(text->GetCharWidth() * 40);
    sizer->Add(text, wxSizerFlags().Border(wxTOP | wxBOTTOM, padding));
}

void WelcomePage::UpdateColours()
{
#ifndef __WXMAC__
    const wxColour background = clSystemSettings::GetDefaultPanelColour();
    SetBackgroundColour(background);
    m_content->SetBackgroundColour(background);
    m_closeButton->SetBackgroundColour(background);
#endif
}

void WelcomePage::UpdateChoices()
{
    m_coloursChoice->Clear();
    m_coloursChoice->Append(_("Follow the system"));
    m_coloursChoice->Append(clThemeManager::Get().GetSchemes());
    m_coloursChoice->Append(_("Colours of the desktop"));
    const wxString& scheme = clThemeManager::Get().GetSettings().app_scheme;
    if (scheme == clThemeSettings::FOLLOW_SYSTEM) {
        m_coloursChoice->SetSelection(0);
    } else if (scheme == clThemeSettings::DESKTOP) {
        m_coloursChoice->SetSelection(m_coloursChoice->GetCount() - 1);
    } else {
        m_coloursChoice->SetStringSelection(scheme);
    }

    m_keyboardChoice->Clear();
    for (const wxString& preset : clKeyboardManager::GetKeymapPresets()) {
        m_keyboardChoice->Append(preset);
    }
    if (!m_keyboardChoice->SetStringSelection(clKeyboardManager::Get()->GetActiveKeymap())) {
        // The shortcuts are not loaded yet. The first preset is the default
        m_keyboardChoice->SetSelection(0);
    }
}

void WelcomePage::OnColoursSelected(wxCommandEvent& event)
{
    const int selection = event.GetSelection();
    clThemeSettings settings = clThemeManager::Get().GetSettings();
    if (selection == 0) {
        settings.app_scheme = clThemeSettings::FOLLOW_SYSTEM;
    } else if (selection == static_cast<int>(m_coloursChoice->GetCount()) - 1) {
        settings.app_scheme = clThemeSettings::DESKTOP;
    } else {
        settings.app_scheme = m_coloursChoice->GetString(selection);
    }
    // The change updates this page too: wait until the choice closed its list
    CallAfter([settings]() { clThemeManager::Get().SetSettings(settings); });
}

void WelcomePage::OnKeyboardSelected(wxCommandEvent& event)
{
    // The choice must close its list before a question is shown
    CallAfter(&WelcomePage::LoadKeymap, m_keyboardChoice->GetString(event.GetSelection()));
}

void WelcomePage::LoadKeymap(const wxString& preset)
{
    auto* keyboard = clKeyboardManager::Get();
    if (preset == keyboard->GetActiveKeymap()) {
        return;
    }
    if (keyboard->HasOwnShortcuts() &&
        ::wxMessageBox(wxString::Format(_("You changed some keyboard shortcuts yourself. The shortcuts of \"%s\" "
                                          "replace them.\n\nReplace your own shortcuts?"),
                                        preset),
                       _("Keyboard shortcuts"),
                       wxYES_NO | wxNO_DEFAULT | wxCENTER | wxICON_QUESTION,
                       wxGetTopLevelParent(this)) != wxYES) {
        UpdateChoices();
        return;
    }
    MenuItemDataMap_t accels;
    keyboard->GetAllAccelerators(accels);
    keyboard->SetAccelerators(keyboard->GetKeymapPresetAccelerators(preset, accels), preset);
}

WelcomePage::~WelcomePage()
{
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &WelcomePage::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_KEYBOARD_SHORTCUTS_UPDATED, &WelcomePage::OnShortcutsUpdated, this);
}

void WelcomePage::OnShortcutsUpdated(clCommandEvent& event)
{
    event.Skip();
    UpdateChoices();
}

void WelcomePage::OnSize(wxSizeEvent& event) { event.Skip(); }

void WelcomePage::OnThemeChanged(clCommandEvent& e)
{
    e.Skip();

    UpdateColours();
    // The icons are part of the rows, reload them
    UpdateRecentWorkspaces();
    Refresh();
}

void WelcomePage::UpdateRecentWorkspaces()
{
    m_items.clear();
    UpdateChoices();

    // get the recently opened workspaces (local)
    wxArrayString files;
    ManagerST::Get()->GetRecentlyOpenedWorkspaces(files);

    // request workspaces from the plugins
    clRecentWorkspaceEvent other_workspaces_event{wxEVT_RECENT_WORKSPACE};
    EventNotifier::Get()->ProcessEvent(other_workspaces_event);

    for (const wxString& filepath : files) {
        wxFileName fn{filepath};
        if (!fn.FileExists()) {
            // exclude non existing files
            continue;
        }

        wxString workspace_type;
        auto type = FileExtManager::GetType(fn.GetFullPath());
        int image_index = clGetManager()->GetStdIcons()->GetMimeImageId(type);
        switch (type) {
        case FileExtManager::TypeWorkspaceFileSystem:
            workspace_type = _("File System");
            break;
        case FileExtManager::TypeWorkspaceDocker:
            workspace_type = _("Docker");
            break;
        case FileExtManager::TypeWorkspacePHP:
            workspace_type = _("PHP");
            break;
        case FileExtManager::TypeWorkspace:
            workspace_type = _("C/C++");
            break;
        default:
            workspace_type = _("Other");
            image_index = clGetManager()->GetStdIcons()->GetMimeImageId(FileExtManager::TypeWorkspaceFileSystem);
            break;
        }

        WelcomePageItemData cd;
        cd.type = WorkspaceSource::BUILTIN;
        cd.path = fn.GetFullPath();
        cd.name = fn.GetName();
        cd.workspace_type = workspace_type;
        cd.image_index = image_index;
        m_items.push_back(cd);
    }

    // Add the plugin base workspaces
    const int plugin_image_index =
        clGetManager()->GetStdIcons()->GetMimeImageId(FileExtManager::TypeWorkspaceFileSystem);
    for (const auto& w : other_workspaces_event.GetWorkspaces()) {
        WelcomePageItemData cd;
        cd.type = WorkspaceSource::PLUGIN;
        cd.path = w.path;
        cd.account = w.m_account;

        cd.name = cd.path;
        cd.name.Replace("\\", "/");
        cd.name = cd.name.AfterLast('/');
        cd.name = cd.name.BeforeLast('.');
        cd.workspace_type = w.m_category;
        cd.image_index = plugin_image_index;
        m_items.push_back(cd);
    }

    for (const wxString& folder : clStartPanel::GetRecentFolders()) {
        WelcomePageItemData cd;
        cd.type = WorkspaceSource::FOLDER;
        cd.path = folder;
        cd.name = wxFileName(folder, wxEmptyString).GetDirs().empty()
                      ? folder
                      : wxFileName(folder, wxEmptyString).GetDirs().Last();
        cd.workspace_type = _("Folder");
        cd.image_index = clGetManager()->GetStdIcons()->GetMimeImageId(FileExtManager::TypeFolder);
        m_items.push_back(cd);
    }
    PopulateList();
}

void WelcomePage::PopulateList()
{
    // Sort the items. The rows keep the index of their data in `m_items`, so sort before adding them
    if (m_sortColumn != wxNOT_FOUND) {
        const unsigned column = static_cast<unsigned>(m_sortColumn);
        const bool ascending = m_sortAscending;
        std::stable_sort(m_items.begin(),
                         m_items.end(),
                         [column, ascending](const WelcomePageItemData& a, const WelcomePageItemData& b) {
                             const int res = GetSortKey(a, column).CmpNoCase(GetSortKey(b, column));
                             return ascending ? res < 0 : res > 0;
                         });
    }

    m_dvTreeCtrlWorkspaces->Freeze();
    m_dvTreeCtrlWorkspaces->DeleteAllItems();

    const auto* bitmaps = clGetManager()->GetStdIcons()->GetStandardMimeBitmapListPtr();
    for (size_t i = 0; i < m_items.size(); ++i) {
        const WelcomePageItemData& cd = m_items[i];

        // Build the "Name" cell: icon + text
        wxIcon icon;
        if (bitmaps != nullptr && cd.image_index >= 0 && static_cast<size_t>(cd.image_index) < bitmaps->size()) {
            icon.CopyFromBitmap(bitmaps->at(cd.image_index));
        }
        wxVariant name_cell;
        name_cell << wxDataViewIconText(cd.name, icon);

        wxVector<wxVariant> cols;
        cols.resize(kColPath + 1);
        cols[kColName] = name_cell;
        cols[kColAccount] = wxVariant(GetCellText(cd, kColAccount));
        cols[kColType] = wxVariant(cd.workspace_type);
        cols[kColPath] = wxVariant(cd.path);
        m_dvTreeCtrlWorkspaces->AppendItem(cols, static_cast<wxUIntPtr>(i));
    }
    m_dvTreeCtrlWorkspaces->Thaw();
}

void WelcomePage::OnColumnHeaderClick(wxDataViewEvent& event)
{
    // Do not call event.Skip(): we handle the sorting
    const int column = event.GetColumn();
    if (column < 0 || static_cast<unsigned>(column) >= m_dvTreeCtrlWorkspaces->GetColumnCount()) {
        return;
    }

    // Clicking the current sort column toggles the order, any other column is sorted in ascending order
    m_sortAscending = (column == m_sortColumn) ? !m_sortAscending : true;
    m_sortColumn = column;

    // Show the sort indicator on the column
    for (unsigned i = 0; i < m_dvTreeCtrlWorkspaces->GetColumnCount(); ++i) {
        auto* col = m_dvTreeCtrlWorkspaces->GetColumn(i);
        if (static_cast<int>(i) == m_sortColumn) {
            col->SetSortOrder(m_sortAscending);
        } else {
            col->UnsetAsSortKey();
        }
    }
    PopulateList();
}

void WelcomePage::OnWorkspaceActivated(wxDataViewEvent& event)
{
    event.Skip();
    auto cd = GetWorkspaceItemData(event.GetItem());
    CHECK_PTR_RET(cd);

    switch (cd->type) {
    case WorkspaceSource::BUILTIN:
        OpenBuiltinWorkspace(cd);
        break;
    case WorkspaceSource::PLUGIN:
        OpenPluginWorkspace(cd);
        break;
    case WorkspaceSource::FOLDER:
        clStartPanel::OpenFolder(cd->path);
        break;
    }
}

const WelcomePageItemData* WelcomePage::GetWorkspaceItemData(const wxDataViewItem& item) const
{
    CHECK_COND_RET_NULL(item.IsOk());

    // The row index in m_items is kept as the item data
    const size_t index = static_cast<size_t>(m_dvTreeCtrlWorkspaces->GetItemData(item));
    CHECK_COND_RET_NULL(index < m_items.size());
    return &m_items[index];
}

void WelcomePage::OpenBuiltinWorkspace(const WelcomePageItemData* cd)
{
    // post an event to the main frame requesting a workspace open
    wxCommandEvent evtOpenworkspace(wxEVT_MENU, XRCID("switch_to_workspace"));
    evtOpenworkspace.SetString(cd->path);
    evtOpenworkspace.SetEventObject(clMainFrame::Get());
    clMainFrame::Get()->GetEventHandler()->AddPendingEvent(evtOpenworkspace);
}

void WelcomePage::OpenPluginWorkspace(const WelcomePageItemData* cd)
{
    clWorkspaceEvent open_event{wxEVT_WORKSPACE_PLUGIN_OPEN};
    open_event.SetIsRemote(!cd->account.empty());
    open_event.SetFileName(cd->path);
    open_event.SetRemoteAccount(cd->account);
    EventNotifier::Get()->AddPendingEvent(open_event);
}

bool WelcomePage::Show(bool show)
{
    UpdateRecentWorkspaces();
    return wxControl::Show(show);
}

void WelcomePage::SelectSomething() { CallAfter(&WelcomePage::DoSomethingSomething); }

void WelcomePage::DoSomethingSomething() { m_newProject->SetFocus(); }

void WelcomePage::GrabFocus() { CallAfter(&WelcomePage::SetFocus); }

void WelcomePage::OnCloseButtonClicked(wxCommandEvent& event)
{
    clCommandEvent event_close{wxEVT_WELCOMEPAGE_CLOSE_BUTTON_CLICKED};
    GetEventHandler()->AddPendingEvent(event_close);
}
