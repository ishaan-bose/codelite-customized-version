//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : options_dlg2.cpp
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

#include "options_dlg2.h"

#include "EditorOptionsGeneralEdit.h"
#include "EditorOptionsGeneralGuidesPanel.h"
#include "Theme/clTheme.hpp"
#include "codelite_events.h"
#include "drawingutils.h"
#include "editoroptionsgeneralindentationpanel.h"
#include "editoroptionsgeneralsavepanel.h"
#include "editorsettingsappearance.h"
#include "editorsettingsbookmarkspanel.h"
#include "editorsettingscaret.h"
#include "editorsettingscomments.h"
#include "editorsettingsdockingwidows.h"
#include "editorsettingsfiles.h"
#include "editorsettingsfolding.h"
#include "editorsettingsmiscpanel.h"
#include "editorsettingspython.h"
#include "editorsettingsterminal.h"
#include "editorsettingswindow.h"
#include "editorsettingswindows.h"
#include "event_notifier.h"
#include "frame.h"
#include "globals.h"

#include <algorithm>
#include <wx/dc.h>
#include <wx/msgdlg.h>
#include <wx/stattext.h>
#include <wx/tokenzr.h>
#include <wx/vlbox.h>
#include <wx/wupdlock.h>

namespace
{
const wxString CONFIG_LAST_PAGE = "SettingsLastPage";
}

/// The names of the pages. During a search, also the number of settings that were found on each page
class SettingsPageList : public wxVListBox
{
public:
    explicit SettingsPageList(wxWindow* parent)
        : wxVListBox(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
    {
        SetBackgroundColour(clTheme::Get(clThemeColour::kPanelBg));
        Bind(wxEVT_MOTION, [this](wxMouseEvent& event) {
            event.Skip();
            SetHover(VirtualHitTest(event.GetY()));
        });
        Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent& event) {
            event.Skip();
            SetHover(wxNOT_FOUND);
        });
    }

    void Add(const wxString& name)
    {
        m_names.Add(name);
        m_counts.push_back(0);
        SetItemCount(m_names.size());
    }

    void SetSearch(bool active, const std::vector<size_t>& counts)
    {
        m_searching = active;
        m_counts = counts;
        Refresh();
    }

private:
    /// Not a fixed minimum size: this one follows the zoom and the font
    wxSize DoGetBestClientSize() const override
    {
        int width = 0;
        for (const wxString& name : m_names) {
            width = std::max(width, GetTextExtent(name).x);
        }
        // Room for the number of results
        return {width + 4 * clTheme::Get(clThemeSize::kPadding) + GetTextExtent("000").x, clTheme::Scale(100)};
    }

    void SetHover(int item)
    {
        if (item != m_hover) {
            m_hover = item;
            Refresh();
        }
    }

    wxCoord OnMeasureItem(size_t) const override
    {
        return GetCharHeight() + 2 * clTheme::Get(clThemeSize::kPadding) + clTheme::Get(clThemeSize::kRow) / 4;
    }

    void OnDrawBackground(wxDC& dc, const wxRect& rect, size_t n) const override
    {
        const bool selected = IsSelected(n);
        if (!selected && static_cast<int>(n) != m_hover) {
            return;
        }
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(clTheme::Get(selected ? clThemeColour::kSelectionBg : clThemeColour::kHoverBg));
        dc.DrawRoundedRectangle(wxRect(rect).Deflate(0, 1), clTheme::Get(clThemeSize::kRadius));
    }

    void OnDrawItem(wxDC& dc, const wxRect& rect, size_t n) const override
    {
        const int padding = clTheme::Get(clThemeSize::kPadding);
        const bool empty = m_searching && m_counts[n] == 0;
        dc.SetFont(GetFont());
        dc.SetTextForeground(clTheme::Get(IsSelected(n) ? clThemeColour::kSelectionText
                                          : empty       ? clThemeColour::kDisabledText
                                                        : clThemeColour::kText));
        const int y = rect.y + (rect.height - dc.GetCharHeight()) / 2;
        int right = rect.GetRight() - padding;
        if (m_searching && !empty) {
            const wxString count = wxString() << m_counts[n];
            right -= dc.GetTextExtent(count).x;
            dc.DrawText(count, right, y);
            right -= padding;
        }
        wxString name;
        DrawingUtils::TruncateText(m_names[n], right - rect.x - padding, dc, name);
        dc.DrawText(name, rect.x + padding, y);
    }

    wxArrayString m_names;
    std::vector<size_t> m_counts;
    bool m_searching = false;
    int m_hover = wxNOT_FOUND;
};

PreferencesDialog::PreferencesDialog(wxWindow* parent)
    : wxDialog(
          parent, wxID_ANY, _("Settings"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_options(EditorConfigST::Get()->GetOptions())
{
    // Do not paint while the pages are added and the dialog is sized and themed (the dialog flickers white otherwise)
    wxWindowUpdateLocker locker{this};
    SetName("SettingsWindow");

    const int padding = clTheme::Get(clThemeSize::kPadding);
    m_search = new wxSearchCtrl(this, wxID_ANY);
    m_search->SetDescriptiveText(_("Search settings"));
    m_search->ShowCancelButton(true);

    m_list = new SettingsPageList(this);
    m_book = new wxSimplebook(this);
    AddPages();
    for (const Page& page : m_pages) {
        m_list->Add(page.name);
    }

    auto nothing_found = new wxPanel(m_book);
    nothing_found->SetSizer(new wxBoxSizer(wxVERTICAL));
    nothing_found->GetSizer()->Add(
        new wxStaticText(nothing_found, wxID_ANY, _("No setting has these words. Try a shorter word.")),
        wxSizerFlags().Border(wxALL, 16));
    m_book->AddPage(nothing_found, wxEmptyString);

    auto content = new wxBoxSizer(wxHORIZONTAL);
    content->Add(m_list, wxSizerFlags().Expand());
    content->AddSpacer(padding);
    content->Add(m_book, wxSizerFlags(1).Expand());

    // clDialogStyle arranges the buttons
    auto buttons = new wxBoxSizer(wxHORIZONTAL);
    for (int id : {wxID_APPLY, wxID_CANCEL, wxID_OK}) {
        buttons->Add(new wxButton(this, id));
    }

    auto sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(m_search, wxSizerFlags().Expand().Border(wxALL));
    sizer->Add(content, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT));
    sizer->Add(buttons, wxSizerFlags().Expand().Border(wxALL));
    SetSizer(sizer);
    clSetDialogBestSizeAndPosition(*this);

    const wxString last_page = clConfig::Get().Read(CONFIG_LAST_PAGE, wxString());
    const auto where = std::ranges::find(m_pages, last_page, &Page::name);
    SelectPage(where == m_pages.end() ? 0 : where - m_pages.begin());

    m_list->Bind(wxEVT_LISTBOX, &PreferencesDialog::OnPageSelected, this);
    m_search->Bind(wxEVT_TEXT, &PreferencesDialog::OnSearch, this);
    m_search->Bind(wxEVT_SEARCHCTRL_CANCEL_BTN, [this](wxCommandEvent&) { m_search->Clear(); });
    Bind(wxEVT_CHAR_HOOK, &PreferencesDialog::OnCharHook, this);
    Bind(wxEVT_CLOSE_WINDOW, &PreferencesDialog::OnClose, this);
    Bind(wxEVT_BUTTON, &PreferencesDialog::OnButtonOK, this, wxID_OK);
    Bind(wxEVT_BUTTON, &PreferencesDialog::OnButtonCancel, this, wxID_CANCEL);
    Bind(wxEVT_BUTTON, &PreferencesDialog::OnButtonApply, this, wxID_APPLY);
    Bind(wxEVT_UPDATE_UI, [this](wxUpdateUIEvent& event) { event.Enable(HasChanges()); }, wxID_APPLY);
    Bind(wxEVT_SETTINGS_OPEN_WINDOW, &PreferencesDialog::OnOpenWindow, this);

    MSWSetWindowDarkTheme(this);
    m_search->SetFocus();
}

PreferencesDialog::~PreferencesDialog()
{
    const int selection = m_list->GetSelection();
    if (selection != wxNOT_FOUND) {
        clConfig::Get().Write(CONFIG_LAST_PAGE, m_pages[selection].name);
    }
}

void PreferencesDialog::AddPages()
{
    AddPage<EditorSettingsAppearance, EditorSettingsWindow>(_("Appearance"));
    AddPage<EditorOptionsGeneralGuidesPanel,
            EditorOptionsGeneralEdit,
            EditorSettingsCaret,
            EditorSettingsFolding,
            EditorSettingsBookmarksPanel>(_("Editor"));
    AddPage<EditorOptionsGeneralSavePanel, EditorSettingsFiles>(_("Files and Saving"));
    AddPage<EditorSettingsComments, EditorOptionsGeneralIndentationPanel, EditorSettingsPython>(_("Code"));
    AddPage<EditorSettingsDockingWindows>(_("Tabs and Search"));
    AddPage<EditorSettingsTerminal>(_("Terminal"));
    AddPage<EditorSettingsMiscPanel>(_("System"));
    AddPage<EditorSettingsWindows>(_("More Settings"));
}

bool PreferencesDialog::IsRestartRequired() const
{
    return std::ranges::any_of(m_pages, [](const Page& page) {
        return std::ranges::any_of(page.parts, [](const auto& part) { return part->IsRestartRequired(); });
    });
}

bool PreferencesDialog::HasChanges() const
{
    return std::ranges::any_of(m_pages, [](const Page& page) {
        return page.window->IsModified() ||
               std::ranges::any_of(page.parts, [](const auto& part) { return part->HasUnsavedChanges(); });
    });
}

void PreferencesDialog::SelectPage(size_t index)
{
    m_pages[m_list->GetSelection() == wxNOT_FOUND ? 0 : m_list->GetSelection()].window->EndEdit();
    m_list->SetSelection(static_cast<int>(index));
    m_book->ChangeSelection(index);
}

std::vector<std::pair<wxString, wxString>> PreferencesDialog::GetOptionNames() const
{
    std::vector<std::pair<wxString, wxString>> names;
    for (const Page& page : m_pages) {
        for (const wxString& name : page.window->GetPropertyNames()) {
            names.emplace_back(page.name, name);
        }
    }
    return names;
}

std::vector<clSettingInfo> PreferencesDialog::GetSettings() const
{
    std::vector<clSettingInfo> settings;
    for (const Page& page : m_pages) {
        for (clSettingInfo& info : page.window->GetProperties()) {
            info.page = page.name;
            settings.push_back(std::move(info));
        }
    }
    return settings;
}

void PreferencesDialog::ChangeSettings(std::vector<clSettingsAccess::Change>& changes)
{
    bool changed = false;
    for (clSettingsAccess::Change& change : changes) {
        change.error = _("There is no such setting");
        for (const Page& page : m_pages) {
            if (page.window->GetPropertyNames().Index(change.name) != wxNOT_FOUND) {
                change.error = page.window->SetProperty(change.name, change.value);
                changed = changed || change.error.empty();
                break;
            }
        }
    }
    if (changed) {
        DoSave();
    }
}

void PreferencesDialog::ShowOption(const wxString& page, const wxString& name)
{
    const auto where = std::ranges::find(m_pages, page, &Page::name);
    if (where != m_pages.end()) {
        SelectPage(where - m_pages.begin());
        // The rows have a place only once the window is shown
        CallAfter([window = where->window, name]() { window->ShowProperty(name); });
    }
}

void PreferencesDialog::OnPageSelected(wxCommandEvent& event)
{
    if (event.GetInt() != wxNOT_FOUND) {
        SelectPage(event.GetInt());
    }
}

void PreferencesDialog::OnSearch(wxCommandEvent& event)
{
    wxUnusedVar(event);
    wxWindowUpdateLocker locker{m_book};
    const long caret = m_search->GetInsertionPoint();
    const wxString text = m_search->GetValue().Trim().Trim(false);
    std::vector<size_t> counts;
    for (const Page& page : m_pages) {
        // The name of a page finds all of it
        const bool is_name = text.length() > 2 && page.name.Lower().StartsWith(text.Lower());
        counts.push_back(page.window->SetFilter(is_name ? wxString() : text));
    }
    m_list->SetSearch(!text.empty(), counts);

    // Stay on the same page if it has a result
    const int selection = m_list->GetSelection();
    size_t index = selection == wxNOT_FOUND ? 0 : selection;
    if (!text.empty() && counts[index] == 0) {
        index = std::ranges::find_if(counts, [](size_t count) { return count > 0; }) - counts.begin();
    }
    if (index < m_pages.size()) {
        SelectPage(index);
    } else {
        m_book->ChangeSelection(m_pages.size());
    }
    // A page that is shown takes the focus: the user must be able to go on typing
    m_search->SetFocus();
    m_search->SetInsertionPoint(caret);
}

void PreferencesDialog::OnCharHook(wxKeyEvent& event)
{
    const bool in_search = wxWindow::FindFocus() && m_search->IsDescendant(wxWindow::FindFocus());
    if (event.GetKeyCode() == WXK_ESCAPE && event.GetModifiers() == wxMOD_NONE) {
        if (in_search && !m_search->IsEmpty()) {
            m_search->Clear();
        } else {
            Close();
        }
    } else if (event.GetModifiers() == wxMOD_CONTROL && event.GetKeyCode() == 'F') {
        m_search->SetFocus();
        m_search->SelectAll();
    } else if (in_search && (event.GetKeyCode() == WXK_DOWN || event.GetKeyCode() == WXK_RETURN)) {
        // From the search to the results
        if (m_list->GetSelection() != wxNOT_FOUND) {
            m_pages[m_list->GetSelection()].window->SetFocusOnFirstRow();
        }
    } else {
        event.Skip();
    }
}

bool PreferencesDialog::CanClose()
{
    for (const Page& page : m_pages) {
        page.window->EndEdit();
    }
    if (!HasChanges()) {
        return true;
    }
    const int answer = wxMessageBox(_("Save the changes that you made to the settings?"),
                                    _("Settings"),
                                    wxYES_NO | wxCANCEL | wxICON_QUESTION,
                                    this);
    if (answer == wxYES) {
        DoSave();
    }
    return answer != wxCANCEL;
}

void PreferencesDialog::OnClose(wxCloseEvent& event)
{
    if (CanClose()) {
        EndModal(wxID_CANCEL);
    } else if (event.CanVeto()) {
        event.Veto();
    }
}

void PreferencesDialog::OnButtonOK(wxCommandEvent& event)
{
    wxUnusedVar(event);
    DoSave();
    EndModal(wxID_OK);
}

void PreferencesDialog::OnButtonCancel(wxCommandEvent& event)
{
    wxUnusedVar(event);
    EndModal(wxID_CANCEL);
}

void PreferencesDialog::OnButtonApply(wxCommandEvent& event)
{
    wxUnusedVar(event);
    DoSave();
}

void PreferencesDialog::OnOpenWindow(wxCommandEvent& event)
{
    // The other window can change some of the same settings: close this one first
    if (!CanClose()) {
        return;
    }
    wxCommandEvent command{wxEVT_MENU, event.GetInt()};
    command.SetEventObject(clMainFrame::Get());
    clMainFrame::Get()->GetEventHandler()->QueueEvent(command.Clone());
    EndModal(wxID_CANCEL);
}

void PreferencesDialog::DoSave()
{
    for (const Page& page : m_pages) {
        page.window->ApplyChanges();
        page.window->ClearModified();
    }

    EditorConfigST::Get()->SetOptions(m_options);

    // save the modifications to the disk
    EditorConfigST::Get()->Save();

    // Notify plugins about settings changed
    wxCommandEvent event(wxEVT_EDITOR_CONFIG_CHANGED);
    EventNotifier::Get()->ProcessEvent(event);

    // The "settings changed" event applies the settings that need the main frame: the labels of the tabs (the number
    // of directory parts), the frame title, the captions and so on. It was replaced by the event above by mistake
    PostCmdEvent(wxEVT_EDITOR_SETTINGS_CHANGED);
}
