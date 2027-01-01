#include "SearchView.hpp"

#include "Keyboard/clKeyboardManager.h"
#include "SearchDataBuilder.hpp"
#include "Theme/clTheme.hpp"
#include "aui/clAuiToolBarArt.h"
#include "bitmap_loader.h"
#include "clStrings.h"
#include "clThemedTreeCtrl.h"
#include "clWorkspaceManager.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "findresultstab.h"
#include "frame.h"
#include "globals.h"
#include "imanager.h"
#include "replaceinfilespanel.h"

#include <memory>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/combobox.h>
#include <wx/dirdlg.h>
#include <wx/filename.h>
#include <wx/fontmap.h>
#include <wx/menu.h>
#include <wx/regex.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>
#include <wx/tokenzr.h>
#include <wx/wupdlock.h>
#include <wx/xrc/xmlres.h>

namespace
{
/// Wait until the user stops typing
constexpr int kSearchDelay = 350;
/// One letter is in every file. Enter searches for it anyway
constexpr size_t kMinLength = 2;
/// More results make the list slow, and nobody reads them. "Show in the Search Tab" has all of them
constexpr size_t kMaxResults = 2000;
/// The length of the text of a result
constexpr size_t kTextBeforeMatch = 30;
constexpr size_t kMaxTextLength = 250;

/// The comments that the presets find
const std::vector<std::pair<wxString, wxString>> PRESETS = {
    {"TODO", "(/[/\\*]+ *TODO)"},
    {"FIXME", "(/[/\\*]+ *FIXME)"},
    {"BUG", "(/[/\\*]+ *BUG)"},
    {"ATTN", "(/[/\\*]+ *ATTN)"},
};

class ResultData : public wxTreeItemData
{
public:
    explicit ResultData(const SearchResult& result)
        : m_result(result)
    {
    }
    const SearchResult& GetResult() const { return m_result; }

private:
    SearchResult m_result;
};

void FillComboBox(wxComboBox* control, const wxArrayString& items, const wxString& value)
{
    // This is not a change by the user. Clear() sends an event on GTK
    wxEventBlocker blocker{control, wxEVT_TEXT};
    const bool is_same = control->GetValue() == value;
    const long caret = control->GetInsertionPoint();
    long from = 0;
    long to = 0;
    control->GetSelection(&from, &to);
    control->Clear();
    control->Append(items);
    control->ChangeValue(value);
    if (!is_same) {
        control->SetInsertionPointEnd();
    } else if (from < to) {
        control->SetSelection(from, to);
    } else {
        // The user goes on typing here
        control->SetInsertionPoint(caret);
    }
}

/// Select the match in the editor. The file can be changed since the search: then look for the same text near the line
void SelectResult(wxStyledTextCtrl* ctrl, const SearchResult& result, const wxString& text)
{
    const int line = std::min(result.GetLineNumber() - 1, ctrl->GetLineCount() - 1);
    int start = std::min(ctrl->PositionFromLine(line) + result.GetColumn(), ctrl->GetLength());
    int end = std::min(start + result.GetLen(), ctrl->GetLength());
    if (ctrl->GetTextRange(start, end) != text) {
        constexpr int kNearLines = 50;
        const int from = ctrl->PositionFromLine(std::max(0, line - kNearLines));
        const int to = ctrl->GetLineEndPosition(std::min(ctrl->GetLineCount() - 1, line + kNearLines));
        int best = wxNOT_FOUND;
        int pos = ctrl->FindText(from, to, text, wxSTC_FIND_MATCHCASE);
        while (pos != wxNOT_FOUND) {
            if (best == wxNOT_FOUND || std::abs(pos - start) < std::abs(best - start)) {
                best = pos;
            }
            pos = ctrl->FindText(ctrl->PositionAfter(pos), to, text, wxSTC_FIND_MATCHCASE);
        }
        if (best == wxNOT_FOUND) {
            start = end = ctrl->PositionFromLine(line);
        } else {
            start = best;
            end = best + result.GetLen();
        }
    }
    ctrl->ClearSelections();
    ctrl->SetSelection(start, end);
    clEditor::CenterLinePreserveSelection(ctrl, ctrl->LineFromPosition(start));
}
} // namespace

void SearchView::FocusFindBox()
{
    // The side bar gives the focus back to the editor when it changes its page: take it after that
    m_findWhat->CallAfter([this]() {
        m_findWhat->SetFocus();
        m_findWhat->SelectAll();
    });
}

wxString SearchView::GetViewName() { return _("Search"); }

SearchView::SearchView(wxWindow* parent)
    : wxPanel(parent)
{
    CreateControls();
    LoadChoices();

    Bind(wxEVT_CHAR_HOOK, &SearchView::OnCharHook, this);
    Bind(wxEVT_SEARCH_THREAD_SEARCHSTARTED, &SearchView::OnSearchStart, this);
    Bind(wxEVT_SEARCH_THREAD_MATCHFOUND, &SearchView::OnSearchMatch, this);
    Bind(wxEVT_SEARCH_THREAD_SEARCHEND, &SearchView::OnSearchEnded, this);
    m_timer.Bind(wxEVT_TIMER, &SearchView::OnTimer, this);
    // The saved choices are loaded after this view is created
    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &SearchView::OnInitDone, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_LOADED, &SearchView::OnWorkspaceChanged, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_CLOSED, &SearchView::OnWorkspaceChanged, this);
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &SearchView::OnThemeChanged, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &SearchView::OnThemeChanged, this);
}

SearchView::~SearchView()
{
    EventNotifier::Get()->Unbind(wxEVT_INIT_DONE, &SearchView::OnInitDone, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_LOADED, &SearchView::OnWorkspaceChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_CLOSED, &SearchView::OnWorkspaceChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &SearchView::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &SearchView::OnThemeChanged, this);
}

//--------------------------------------------------------------------------------------------------------------------
// The user interface
//--------------------------------------------------------------------------------------------------------------------

void SearchView::CreateControls()
{
    SetBackgroundColour(clTheme::Get(clThemeColour::kPanelBg));
    const int gap = clTheme::Get(clThemeSize::kGap);

    const auto create_toolbar = [](wxWindow* parent) {
        auto toolbar = new wxAuiToolBar(
            parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxAUI_TB_PLAIN_BACKGROUND | wxAUI_TB_NO_AUTORESIZE);
        toolbar->SetArtProvider(new clAuiToolBarArt());
        return toolbar;
    };
    const auto create_field = [](wxWindow* parent, const wxString& hint) {
        auto field = new wxComboBox(parent, wxID_ANY);
        field->SetHint(hint);
        // The side bar can be narrow: the field gets smaller, and the buttons stay visible
        field->SetMinSize(wxSize(clTheme::Scale(60), -1));
        return field;
    };

    m_expander = create_toolbar(this);
    m_findWhat = create_field(this, _("Search"));
    m_replaceWith = create_field(this, _("Replace"));
    m_replaceButton = new wxButton(this, wxID_ANY, _("Replace..."), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_replaceButton->SetToolTip(_("Shows the changes first. You choose which ones to make"));
    m_toolbar = create_toolbar(this);
    // The tools that do not fit are in a menu at the end
    m_toolbar->SetWindowStyle(m_toolbar->GetWindowStyle() | wxAUI_TB_OVERFLOW);
    m_message = new wxStaticText(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END);

    // The less used options
    m_optionsPanel = new wxPanel(this);
    m_optionsPanel->SetBackgroundColour(GetBackgroundColour());
    auto options = new wxBoxSizer(wxVERTICAL);
    m_optionsPanel->SetSizer(options);
    const auto add_label = [&](const wxString& label) {
        options->Add(new wxStaticText(m_optionsPanel, wxID_ANY, label), 0, wxTOP, gap);
    };

    add_label(_("Files to search"));
    m_files = create_field(m_optionsPanel, "*.cpp;*.h");
    options->Add(m_files, 0, wxEXPAND);

    add_label(_("Search in"));
    m_where = create_field(m_optionsPanel, wxEmptyString);
    m_where->SetToolTip(_("Folders and places, with a semicolon between them. A minus at the start excludes, for "
                          "example -*/build/*"));
    auto add_place = new wxButton(m_optionsPanel, wxID_ANY, "+", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    add_place->SetToolTip(_("Add a folder or a place"));
    auto where_row = new wxBoxSizer(wxHORIZONTAL);
    where_row->Add(m_where, 1, wxALIGN_CENTER_VERTICAL);
    where_row->Add(add_place, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
    options->Add(where_row, 0, wxEXPAND);

    add_label(_("Encoding"));
    wxArrayString encodings;
    for (size_t i = 0; i < wxFontMapper::GetSupportedEncodingsCount(); ++i) {
        const wxFontEncoding encoding = wxFontMapper::GetEncoding(i);
        if (encoding != wxFONTENCODING_SYSTEM) {
            encodings.Add(wxFontMapper::GetEncodingName(encoding));
        }
    }
    m_encoding = new wxChoice(m_optionsPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize, encodings);
    m_encoding->SetMinSize(wxSize(clTheme::Scale(60), -1));
    options->Add(m_encoding, 0, wxEXPAND);

    const auto add_checkbox = [&](const wxString& label, const wxString& tip) {
        auto checkbox = new wxCheckBox(m_optionsPanel, wxID_ANY, label);
        checkbox->SetToolTip(tip);
        checkbox->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { ScheduleSearch(); });
        options->Add(checkbox, 0, wxTOP, gap);
        return checkbox;
    };
    m_hiddenFolders = add_checkbox(_("Hidden folders"), _("Search in hidden folders too, for example .config"));
    m_followLinks = add_checkbox(_("Follow links"), _("Search in folders that are symbolic links"));
    m_pipeFilter = add_checkbox(
        _("Use | as a filter"), _("Example: open|file finds the lines that have \"open\" and also \"file\""));
    m_saveFirst =
        add_checkbox(_("Save files on Enter"), _("Save the changed files before a search that you start with Enter"));

    add_label(_("Find comments with"));
    auto presets = new wxGridSizer(2, 0, gap);
    for (const auto& [name, pattern] : PRESETS) {
        auto preset = new wxCheckBox(m_optionsPanel, wxID_ANY, name);
        preset->Bind(wxEVT_CHECKBOX, &SearchView::OnPreset, this);
        presets->Add(preset);
        m_presets.push_back(preset);
    }
    options->Add(presets, 0, wxEXPAND);

    // The results
    m_results =
        new clThemedTreeCtrl(this,
                             wxID_ANY,
                             wxDefaultPosition,
                             wxDefaultSize,
                             wxTR_HIDE_ROOT | wxTR_HAS_BUTTONS | wxTR_SINGLE | wxTR_FULL_ROW_HIGHLIGHT | wxBORDER_NONE);

    // Keep the order of the files and of the lines
    m_results->SetSortFunction(nullptr);

    auto find_row = new wxBoxSizer(wxHORIZONTAL);
    find_row->Add(m_expander, 0, wxALIGN_CENTER_VERTICAL);
    find_row->Add(m_findWhat, 1, wxALIGN_CENTER_VERTICAL);
    m_replaceRow = new wxBoxSizer(wxHORIZONTAL);
    m_replaceRow->Add(m_replaceWith, 1, wxALIGN_CENTER_VERTICAL);
    m_replaceRow->Add(m_replaceButton, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);

    auto sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(find_row, 0, wxEXPAND | wxALL, gap);
    sizer->Add(m_replaceRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, gap);
    sizer->Add(m_toolbar, 0, wxEXPAND | wxLEFT | wxRIGHT, gap);
    sizer->Add(m_optionsPanel, 0, wxEXPAND | wxLEFT | wxRIGHT, 2 * gap);
    sizer->Add(m_message, 0, wxEXPAND | wxALL, 2 * gap);
    sizer->Add(m_results, 1, wxEXPAND);
    SetSizer(sizer);

    m_expander->Bind(wxEVT_TOOL, &SearchView::OnTool, this);
    m_toolbar->Bind(wxEVT_TOOL, &SearchView::OnTool, this);
    m_replaceButton->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ReplaceInFiles(); });
    add_place->Bind(wxEVT_BUTTON, &SearchView::OnAddPlace, this);
    m_encoding->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { ScheduleSearch(); });
    for (wxComboBox* field : {m_findWhat, m_files, m_where}) {
        field->Bind(wxEVT_TEXT, [this, field](wxCommandEvent& event) {
            event.Skip();
            if (field == m_where) {
                m_onlyIn.clear();
            }
            ScheduleSearch();
        });
    }
    m_results->Bind(wxEVT_LEFT_UP, &SearchView::OnResultClicked, this);
    m_results->Bind(wxEVT_TREE_ITEM_ACTIVATED, [this](wxTreeEvent& event) { OpenResult(event.GetItem()); });

    m_replaceRow->ShowItems(false);
    m_optionsPanel->Hide();
    AddTools();
}

void SearchView::AddTools()
{
    auto images = clGetManager()->GetStdIcons();
    const bool is_replace = m_replaceWith->IsShown();

    m_expander->Clear();
    clAuiToolBarArt::AddTool(m_expander,
                             XRCID("search_view_expand"),
                             _("Replace"),
                             images->LoadBitmap(is_replace ? "chevron-down" : "chevron-right"),
                             is_replace ? _("Hide Replace") : _("Show Replace"));
    m_expander->Realize();

    m_toolbar->Clear();
    const auto add = [&](const wxString& id, const wxString& label, const wxString& image, wxItemKind kind) {
        clAuiToolBarArt::AddTool(m_toolbar, wxXmlResource::GetXRCID(id), label, images->LoadBitmap(image), label, kind);
    };
    add("search_view_case", _("Case Sensitive (Alt+C)"), "case-sensitive", wxITEM_CHECK);
    add("search_view_word", _("Whole Word (Alt+W)"), "whole-word", wxITEM_CHECK);
    add("search_view_regex", _("Regular Expression (Alt+R)"), "regular-expression", wxITEM_CHECK);
    // Before the others, so that it is visible when the side bar is narrow
    add("search_view_options", _("More Options"), "more", wxITEM_CHECK);
    m_toolbar->AddSeparator();
    add("search_view_refresh", _("Search Again"), "file_reload", wxITEM_NORMAL);
    add("search_view_collapse", _("Collapse All"), "collapse-all", wxITEM_NORMAL);
    add("search_view_clear", _("Clear the Results"), "clear", wxITEM_NORMAL);
    add("search_view_tab", _("Show in the Search Tab"), "output", wxITEM_NORMAL);
    m_toolbar->Realize();
    UpdateTools();
}

void SearchView::UpdateTools()
{
    m_toolbar->ToggleTool(XRCID("search_view_case"), m_choices.flags & wxFRD_MATCHCASE);
    m_toolbar->ToggleTool(XRCID("search_view_word"), m_choices.flags & wxFRD_MATCHWHOLEWORD);
    m_toolbar->ToggleTool(XRCID("search_view_regex"), m_choices.flags & wxFRD_REGULAREXPRESSION);
    m_toolbar->ToggleTool(XRCID("search_view_options"), m_optionsPanel->IsShown());
    m_toolbar->Refresh();
}

void SearchView::ShowReplaceRow(bool show)
{
    if (m_replaceWith->IsShown() != show) {
        m_replaceRow->ShowItems(show);
        AddTools();
        Layout();
    }
}

void SearchView::ShowOptions(bool show)
{
    m_optionsPanel->Show(show);
    UpdateTools();
    Layout();
}

void SearchView::SetMessage(const wxString& message, bool is_error)
{
    m_message->SetForegroundColour(clTheme::Get(is_error ? clThemeColour::kError : clThemeColour::kDimText));
    m_message->SetLabel(message);
    m_message->SetToolTip(message);
}

//--------------------------------------------------------------------------------------------------------------------
// The choices of the user
//--------------------------------------------------------------------------------------------------------------------

void SearchView::LoadChoices()
{
    m_choices = {};
    SessionManager::Get().LoadFindInFilesSession(&m_choices);

    const wxString find_what = m_findWhat->GetValue();
    FillComboBox(m_findWhat, m_choices.find_what_array, find_what);
    FillComboBox(m_replaceWith, m_choices.replace_with_array, m_replaceWith->GetValue());
    FillComboBox(m_files, m_choices.files_array, m_choices.files);
    FillComboBox(m_where, m_choices.where_array, m_onlyIn.empty() ? m_choices.where : m_onlyIn);
    if (!m_encoding->SetStringSelection(m_choices.encoding)) {
        m_encoding->SetStringSelection(wxFontMapper::GetEncodingName(wxFONTENCODING_UTF8));
    }
    m_followLinks->SetValue(!(m_choices.files_scanner_flags & clFilesScanner::SF_DONT_FOLLOW_SYMLINKS));
    m_hiddenFolders->SetValue(!(m_choices.files_scanner_flags & clFilesScanner::SF_EXCLUDE_HIDDEN_DIRS));
    m_pipeFilter->SetValue(m_choices.flags & wxFRD_ENABLE_PIPE_SUPPORT);
    m_saveFirst->SetValue(m_choices.flags & wxFRD_SAVE_BEFORE_SEARCH);
    UpdateTools();
}

void SearchView::SaveChoices()
{
    const auto set_flag = [](size_t& flags, size_t flag, bool is_on) { flags = is_on ? flags | flag : flags & ~flag; };
    set_flag(m_choices.flags, wxFRD_ENABLE_PIPE_SUPPORT, m_pipeFilter->IsChecked());
    set_flag(m_choices.flags, wxFRD_SAVE_BEFORE_SEARCH, m_saveFirst->IsChecked());
    set_flag(m_choices.files_scanner_flags, clFilesScanner::SF_DONT_FOLLOW_SYMLINKS, !m_followLinks->IsChecked());
    set_flag(m_choices.files_scanner_flags, clFilesScanner::SF_EXCLUDE_HIDDEN_DIRS, !m_hiddenFolders->IsChecked());
    m_choices.encoding = m_encoding->GetStringSelection();
    m_choices.find_what = m_findWhat->GetValue();
    m_choices.replace_with = m_replaceWith->GetValue();
    m_choices.files = m_files->GetValue();
    if (m_onlyIn.empty()) {
        m_choices.where = m_where->GetValue();
    }
    SessionManager::Get().SaveFindInFilesSession(m_choices);
}

void SearchView::Start(const wxString& find_what,
                       const wxString& replace_with,
                       const wxArrayString& paths,
                       bool show_replace)
{
    m_onlyIn = wxJoin(paths, ';', 0);
    LoadChoices();

    wxString text = find_what;
    if (text.empty()) {
        if (IEditor* editor = clGetManager()->GetActiveEditor()) {
            text = editor->GetCtrl()->GetSelectedText();
            if (m_choices.flags & wxFRD_REGULAREXPRESSION) {
                // Find exactly the selected code: "foo(" is not a complete regular expression
                text = wxRegEx::QuoteMeta(text);
            }
        }
    }
    if (!text.empty() && !text.Contains("\n")) {
        m_findWhat->ChangeValue(text);
    }
    if (!replace_with.empty()) {
        m_replaceWith->ChangeValue(replace_with);
    }
    ShowReplaceRow(show_replace || m_replaceWith->IsShown());
    if (!m_onlyIn.empty()) {
        // Let the user see that this search is only for some folders
        ShowOptions(true);
    }
    // The side bar gives the focus back to the editor when it changes its page: take it after that
    m_findWhat->CallAfter([this]() {
        m_findWhat->SetFocus();
        m_findWhat->SelectAll();
    });
    ScheduleSearch();
}

//--------------------------------------------------------------------------------------------------------------------
// Searching
//--------------------------------------------------------------------------------------------------------------------

void SearchView::ScheduleSearch() { m_timer.StartOnce(kSearchDelay); }

bool SearchView::MakeRequest(SearchData& data)
{
    SaveChoices();
    if (m_choices.find_what.empty()) {
        SetMessage(wxEmptyString);
        return false;
    }
    if (m_choices.flags & wxFRD_REGULAREXPRESSION) {
        // While the user types, the pattern is often not complete
        wxLogNull no_log;
        wxRegEx regex(m_choices.find_what, wxRE_ADVANCED);
        if (!regex.IsValid()) {
            SetMessage(_("This regular expression is not complete"), true);
            return false;
        }
    }

    const wxArrayString missing = SearchDataBuilder::GetMissingFolders(m_where->GetValue());
    if (!missing.empty()) {
        // Do not search in another place than the user asked for
        SetMessage(wxString::Format(_("This folder does not exist: %s"), missing[0]), true);
        return false;
    }

    data = SearchDataBuilder::Build(m_choices, m_where->GetValue());
    if (data.GetFiles().empty() && data.GetRootDirs().empty()) {
        // The usual place is the workspace, but there is none: use the folder of the current file
        IEditor* editor = clGetManager()->GetActiveEditor();
        if (clWorkspaceManager::Get().IsWorkspaceOpened() || !editor || !editor->GetFileName().FileExists()) {
            SetMessage(
                _("There is nothing to search. Open a folder or a workspace, or choose a folder with the \"...\" "
                  "button"),
                true);
            return false;
        }
        wxArrayString folders;
        folders.Add(editor->GetFileName().GetPath());
        data.SetRootDirs(folders);
    }
    return true;
}

void SearchView::Search()
{
    m_timer.Stop();
    if (m_isRunning) {
        // Only one at a time. The new one starts when this one ends
        m_isOutdated = true;
        m_searchAgain = true;
        RequestStop();
        return;
    }

    ClearResults();
    SearchData data;
    if (!MakeRequest(data)) {
        return;
    }
    data.SetOwner(this);
    m_stopRequest = std::make_shared<std::atomic_bool>(false);
    data.SetStopRequest(m_stopRequest);
    m_isRunning = true;
    m_isOutdated = false;
    m_isTooMany = false;
    SetMessage(_("Searching..."));
    SearchThreadST::Get()->PerformSearch(data);
}

void SearchView::StopSearch()
{
    m_timer.Stop();
    m_searchAgain = false;
    if (m_isRunning) {
        m_isOutdated = true;
        RequestStop();
    }
}

void SearchView::RequestStop()
{
    if (m_stopRequest) {
        *m_stopRequest = true;
    }
}

void SearchView::ClearResults()
{
    m_results->DeleteAllItems();
    m_results->AddRoot(GetViewName());
    m_matchCount = 0;
    m_fileCount = 0;
    m_lastFile.clear();
    m_lastFileItem = {};
}

void SearchView::OnSearchStart(wxCommandEvent& event)
{
    std::unique_ptr<SearchData> data{static_cast<SearchData*>(event.GetClientData())};
}

void SearchView::OnSearchMatch(wxCommandEvent& event)
{
    std::unique_ptr<SearchResultList> results{static_cast<SearchResultList*>(event.GetClientData())};
    if (!results || m_isOutdated || m_isTooMany) {
        return;
    }

    wxWindowUpdateLocker locker{m_results};
    for (const SearchResult& result : *results) {
        if (m_matchCount >= kMaxResults) {
            m_isTooMany = true;
            RequestStop();
            break;
        }
        if (m_lastFile != result.GetFileName()) {
            m_lastFile = result.GetFileName();
            wxFileName file{m_lastFile};
            wxString label = file.GetFullName();
            if (clWorkspaceManager::Get().IsWorkspaceOpened()) {
                file.MakeRelativeTo(clWorkspaceManager::Get().GetWorkspace()->GetDir());
            }
            if (!file.GetPath().empty()) {
                label << "   " << file.GetPath();
            }
            const int image = clGetManager()->GetStdIcons()->GetMimeImageId(FileExtManager::GetType(m_lastFile), false);
            m_lastFileItem = m_results->AppendItem(m_results->GetRootItem(), label, image, image, nullptr);
            m_results->SetItemBold(m_lastFileItem, true);
            ++m_fileCount;
        }

        // Show the part of the line around the match, without the spaces at the start
        const wxString& line = result.GetPattern();
        const size_t column = result.GetColumnInChars();
        size_t start = line.find_first_not_of(" \t");
        start = start == wxString::npos ? 0 : std::min(start, column);
        wxString text;
        if (column - start > kTextBeforeMatch) {
            start = column - kTextBeforeMatch;
            text = "...";
        }
        const size_t match_start = text.length() + column - start;
        text << line.Mid(start, kMaxTextLength);
        text.Replace("\t", " ");
        text.Trim() << " ";
        const wxTreeItemId item =
            m_results->AppendItem(m_lastFileItem, text, wxNOT_FOUND, wxNOT_FOUND, new ResultData(result));
        if (match_start + result.GetLenInChars() < text.length()) {
            m_results->SetItemHighlightInfo(item, match_start, result.GetLenInChars());
            m_results->HighlightText(item, true);
        }
        ++m_matchCount;
    }
    m_results->Expand(m_lastFileItem);
    SetMessage(
        wxString::Format(_("%lu results in %lu files"), (unsigned long)m_matchCount, (unsigned long)m_fileCount));
}

void SearchView::OnSearchEnded(wxCommandEvent& event)
{
    std::unique_ptr<SearchSummary> summary{static_cast<SearchSummary*>(event.GetClientData())};
    m_isRunning = false;
    if (m_searchAgain) {
        m_searchAgain = false;
        Search();
        return;
    }
    if (m_isOutdated) {
        SetMessage(wxEmptyString);
        return;
    }
    if (m_isTooMany) {
        SetMessage(
            wxString::Format(_("The first %lu results. The Search tab can show all"), (unsigned long)kMaxResults));
    } else if (m_matchCount == 0) {
        SetMessage(_("No results"));
    }
}

void SearchView::SearchInTab()
{
    SearchData data;
    StopSearch();
    if (!MakeRequest(data)) {
        return;
    }
    clGetManager()->ShowOutputPane(FIND_IN_FILES_WIN);
    data.SetOwner(clMainFrame::Get()->GetOutputPane()->GetFindResultsTab());
    SearchThreadST::Get()->PerformSearch(data);
}

void SearchView::ReplaceInFiles()
{
    SearchData data;
    StopSearch();
    if (!MakeRequest(data)) {
        return;
    }
    // The search reads the files from the disk
    if (!clMainFrame::Get()->GetMainBook()->SaveAll(true, false)) {
        // The user pressed Cancel
        SetMessage(_("Replace was cancelled"));
        return;
    }
    FindInFilesSession::AddToHistory(m_choices.replace_with_array, m_choices.replace_with);
    SaveChoices();

    // The user chooses the changes to make in this tab
    clGetManager()->ShowOutputPane(REPLACE_IN_FILES);
    data.SetOwner(clMainFrame::Get()->GetOutputPane()->GetReplaceResultsTab());
    SearchThreadST::Get()->PerformSearch(data);
}

void SearchView::OpenResult(const wxTreeItemId& item)
{
    if (!item.IsOk()) {
        return;
    }
    auto data = dynamic_cast<ResultData*>(m_results->GetItemData(item));
    if (!data) {
        return;
    }
    const SearchResult result = data->GetResult();

    // The plugins can open it, for example when the file is on another computer
    clFindInFilesEvent open_event(wxEVT_FINDINFILES_OPEN_MATCH);
    clFindInFilesEvent::Match match;
    clFindInFilesEvent::Location location;
    match.file = result.GetFileName();
    location.column_start = result.GetColumn();
    location.column_end = result.GetColumn() + result.GetLen();
    location.line = result.GetLineNumber();
    match.locations.push_back(location);
    open_event.GetMatches().push_back(match);
    if (EventNotifier::Get()->ProcessEvent(open_event)) {
        return;
    }

    const wxString text = result.GetPattern().Mid(result.GetColumnInChars(), result.GetLenInChars());
    clGetManager()->OpenFileAndAsyncExecute(
        result.GetFileName(), [result, text](IEditor* editor) { SelectResult(editor->GetCtrl(), result, text); });
}

//--------------------------------------------------------------------------------------------------------------------
// Events
//--------------------------------------------------------------------------------------------------------------------

void SearchView::OnTool(wxCommandEvent& event)
{
    const auto toggle = [this](size_t flag) {
        m_choices.flags ^= flag;
        UpdateTools();
        ScheduleSearch();
    };
    const int id = event.GetId();
    if (id == XRCID("search_view_case")) {
        toggle(wxFRD_MATCHCASE);
    } else if (id == XRCID("search_view_word")) {
        toggle(wxFRD_MATCHWHOLEWORD);
    } else if (id == XRCID("search_view_regex")) {
        toggle(wxFRD_REGULAREXPRESSION);
    } else if (id == XRCID("search_view_refresh")) {
        Search();
    } else if (id == XRCID("search_view_collapse")) {
        wxTreeItemIdValue cookie;
        for (wxTreeItemId item = m_results->GetFirstChild(m_results->GetRootItem(), cookie); item.IsOk();
             item = m_results->GetNextChild(m_results->GetRootItem(), cookie)) {
            m_results->Collapse(item);
        }
    } else if (id == XRCID("search_view_clear")) {
        StopSearch();
        ClearResults();
        m_findWhat->ChangeValue(wxEmptyString);
        SetMessage(wxEmptyString);
        m_findWhat->SetFocus();
    } else if (id == XRCID("search_view_tab")) {
        SearchInTab();
    } else if (id == XRCID("search_view_options")) {
        ShowOptions(!m_optionsPanel->IsShown());
    } else if (id == XRCID("search_view_expand")) {
        // The toolbar can not be filled again inside its own event
        CallAfter([this]() { ShowReplaceRow(!m_replaceWith->IsShown()); });
    }
}

void SearchView::OnCharHook(wxKeyEvent& event)
{
    if (clKeyboardManager::Get()->IsWaitingForSecondStep()) {
        event.Skip();
        return;
    }

    const int key = event.GetKeyCode();
    const bool is_in_results = wxWindow::FindFocus() == m_results || m_results->IsDescendant(wxWindow::FindFocus());
    const auto run = [this](const wxString& command) {
        wxCommandEvent tool_event{wxEVT_TOOL, wxXmlResource::GetXRCID(command)};
        OnTool(tool_event);
    };

    if (!is_in_results && (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) &&
        !dynamic_cast<wxButton*>(wxWindow::FindFocus())) {
        if (m_saveFirst->IsChecked()) {
            clMainFrame::Get()->GetMainBook()->SaveAll(false, false);
        }
        FindInFilesSession::AddToHistory(m_choices.find_what_array, m_findWhat->GetValue());
        FindInFilesSession::AddToHistory(m_choices.files_array, m_files->GetValue());
        if (m_onlyIn.empty()) {
            FindInFilesSession::AddToHistory(m_choices.where_array, m_where->GetValue());
        }
        SaveChoices();
        LoadChoices();
        Search();
    } else if (key == WXK_ESCAPE) {
        // Back to the code
        StopSearch();
        if (IEditor* editor = clGetManager()->GetActiveEditor()) {
            editor->SetActive();
        }
    } else if (key == WXK_TAB && event.GetModifiers() == wxMOD_NONE && m_findWhat->HasFocus() &&
               m_replaceWith->IsShown()) {
        // Skip the buttons between the two fields
        m_replaceWith->SetFocus();
    } else if (event.GetModifiers() == wxMOD_ALT && key == 'C') {
        run("search_view_case");
    } else if (event.GetModifiers() == wxMOD_ALT && key == 'W') {
        run("search_view_word");
    } else if (event.GetModifiers() == wxMOD_ALT && key == 'R') {
        run("search_view_regex");
    } else {
        event.Skip();
    }
}

void SearchView::OnTimer(wxTimerEvent& WXUNUSED(event))
{
    if (m_findWhat->GetValue().length() < kMinLength) {
        StopSearch();
        ClearResults();
        SetMessage(m_findWhat->GetValue().empty() ? wxString() : _("Press Enter to search for one letter"));
        return;
    }
    Search();
}

void SearchView::OnAddPlace(wxCommandEvent& event)
{
    auto button = static_cast<wxWindow*>(event.GetEventObject());
    const wxArrayString places = SearchDataBuilder::GetNamedPlaces();

    wxMenu menu;
    enum { ID_FOLDER = 1, ID_EXCLUDE, ID_PLACES };
    menu.Append(ID_FOLDER, _("Add Folder..."));
    menu.AppendSeparator();
    for (size_t i = 0; i < places.size(); ++i) {
        menu.Append(ID_PLACES + i, places[i]);
    }
    menu.AppendSeparator();
    menu.Append(ID_EXCLUDE, _("Add Exclude Pattern"));

    const int id = button->GetPopupMenuSelectionFromUser(menu, wxPoint(0, button->GetSize().y));
    wxString place;
    if (id == ID_FOLDER) {
        place = ::wxDirSelector(_("Select a folder"));
    } else if (id == ID_EXCLUDE) {
        place = "-*PATTERN*";
    } else if (id >= ID_PLACES) {
        place = places[id - ID_PLACES];
    }
    if (place.empty()) {
        return;
    }

    wxArrayString all = ::wxStringTokenize(m_where->GetValue(), ";", wxTOKEN_STRTOK);
    if (all.Index(place) == wxNOT_FOUND) {
        all.Add(place);
        m_where->SetValue(wxJoin(all, ';', 0));
    }
    m_where->SetFocus();
}

void SearchView::OnPreset(wxCommandEvent& WXUNUSED(event))
{
    wxString pattern;
    for (size_t i = 0; i < m_presets.size(); ++i) {
        if (m_presets[i]->IsChecked()) {
            pattern << (pattern.empty() ? "" : "|") << PRESETS[i].second;
        }
    }
    if (!pattern.empty()) {
        m_choices.flags |= wxFRD_REGULAREXPRESSION;
    } else {
        m_choices.flags &= ~wxFRD_REGULAREXPRESSION;
    }
    m_findWhat->ChangeValue(pattern);
    UpdateTools();
    ScheduleSearch();
}

void SearchView::OnResultClicked(wxMouseEvent& event)
{
    event.Skip();
    int flags = 0;
    int column = 0;
    const wxTreeItemId item = m_results->HitTest(event.GetPosition(), flags, column);
    if (!item.IsOk() || (flags & wxTREE_HITTEST_ONITEMBUTTON)) {
        return;
    }
    // One click opens a result, or opens and closes a file
    CallAfter([this, item]() {
        if (m_results->GetSelection() != item) {
            return;
        }
        if (m_results->ItemHasChildren(item)) {
            m_results->IsExpanded(item) ? m_results->Collapse(item) : m_results->Expand(item);
        } else {
            OpenResult(item);
        }
    });
}

void SearchView::OnInitDone(wxCommandEvent& event)
{
    event.Skip();
    LoadChoices();
}

void SearchView::OnWorkspaceChanged(clWorkspaceEvent& event)
{
    event.Skip();
    // The choices are saved for each workspace
    StopSearch();
    ClearResults();
    SetMessage(wxEmptyString);
    m_onlyIn.clear();
    LoadChoices();
}

void SearchView::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    AddTools();
    Layout();
}
