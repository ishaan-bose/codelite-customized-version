#include "FindBar.h"

#include "Keyboard/clKeyboardManager.h"
#include "Theme/clTheme.hpp"
#include "aui/clAuiToolBarArt.h"
#include "bitmap_loader.h"
#include "bookmark_manager.h"
#include "cl_config.h"
#include "cl_editor.h"
#include "codelite_events.h"
#include "editor_config.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/aui/auibook.h>
#include <wx/bookctrl.h>
#include <wx/button.h>
#include <wx/dcbuffer.h>
#include <wx/menu.h>
#include <wx/regex.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>
#include <wx/stopwatch.h>
#include <wx/textctrl.h>
#include <wx/xrc/xmlres.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

namespace
{
constexpr int kDefaultWidth = 480;
constexpr int kMinWidth = 360;
// Counting and marking the matches must not block the typing in a large file
constexpr size_t kMaxMatches = 10000;
constexpr long kMaxCountTime = 200;
constexpr int kRefreshDelay = 150;
// The menu does not grow without end
constexpr size_t kMaxHistoryItems = 20;

const wxString kConfigSearchFlags = "FindBar/SearchFlags";
const wxString kConfigHighlight = "FindBar/HighlightOccurences";
const wxString kConfigMarkLines = "FindBar/MarkLines";
const wxString kConfigWidth = "FindBar/BarWidth";

/// Make the match visible, and select it. The view stays where it is when the match is already visible
void SelectMatch(wxStyledTextCtrl* ctrl, const TargetRange& match)
{
    const int line = ctrl->LineFromPosition(match.start_pos);
    const int first_line = ctrl->GetFirstVisibleLine();
    const int doc_line = ctrl->VisibleFromDocLine(line);
    const bool is_visible =
        ctrl->GetLineVisible(line) && doc_line >= first_line && doc_line < first_line + ctrl->LinesOnScreen() - 1;

    ctrl->ClearSelections();
    ctrl->SetSelection(match.start_pos, match.end_pos);
    if (!is_visible) {
        clEditor::CenterLinePreserveSelection(ctrl, line);
    }
}
} // namespace

FindBar::FindBar(wxWindow* parent)
    : m_home(parent)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    // Create it hidden: its place is not known yet
    Hide();
    wxPanel::Create(
        parent, wxID_ANY, wxDefaultPosition, wxSize(1, 1), wxTAB_TRAVERSAL | wxBORDER_NONE | wxCLIP_SIBLINGS);

    m_searchFlags = clConfig::Get().Read(kConfigSearchFlags, 0);
    m_highlightMatches = clConfig::Get().Read(kConfigHighlight, true);
    m_markLines = clConfig::Get().Read(kConfigMarkLines, false);
    m_width = clConfig::Get().Read(kConfigWidth, kDefaultWidth);
    m_findHistory.Set(clConfig::Get().GetQuickFindSearchItems());
    m_replaceHistory.Set(clConfig::Get().GetQuickFindReplaceItems());

    CreateControls();

    Bind(wxEVT_CHAR_HOOK, &FindBar::OnCharHook, this);
    clSashGrabber::Get().Add(this);
    Bind(wxEVT_PAINT, &FindBar::OnPaint, this);
    Bind(wxEVT_IDLE, &FindBar::OnIdle, this);
    Bind(wxEVT_LEFT_DOWN, &FindBar::OnMouse, this);
    Bind(wxEVT_LEFT_UP, &FindBar::OnMouse, this);
    Bind(wxEVT_MOTION, &FindBar::OnMouse, this);
    Bind(wxEVT_LEAVE_WINDOW, &FindBar::OnMouse, this);
    Bind(wxEVT_MOUSE_CAPTURE_LOST, &FindBar::OnCaptureLost, this);
    m_timer.Bind(wxEVT_TIMER, &FindBar::OnTimer, this);

    wxTheApp->Bind(wxEVT_MENU, &FindBar::OnFindNextCaret, this, XRCID("find_next_at_caret"));
    wxTheApp->Bind(wxEVT_MENU, &FindBar::OnFindPreviousCaret, this, XRCID("find_previous_at_caret"));
    EventNotifier::Get()->Bind(wxEVT_FINDBAR_RELEASE_EDITOR, &FindBar::OnReleaseEditor, this);
    EventNotifier::Get()->Bind(wxEVT_STC_GOT_FOCUS, &FindBar::OnEditorFocus, this);
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &FindBar::OnThemeChanged, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &FindBar::OnThemeChanged, this);
}

FindBar::~FindBar()
{
    clSashGrabber::Get().Remove(this);
    clConfig::Get().SetQuickFindSearchItems(m_findHistory.m_commands);
    clConfig::Get().SetQuickFindReplaceItems(m_replaceHistory.m_commands);

    wxTheApp->Unbind(wxEVT_MENU, &FindBar::OnFindNextCaret, this, XRCID("find_next_at_caret"));
    wxTheApp->Unbind(wxEVT_MENU, &FindBar::OnFindPreviousCaret, this, XRCID("find_previous_at_caret"));
    EventNotifier::Get()->Unbind(wxEVT_FINDBAR_RELEASE_EDITOR, &FindBar::OnReleaseEditor, this);
    EventNotifier::Get()->Unbind(wxEVT_STC_GOT_FOCUS, &FindBar::OnEditorFocus, this);
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &FindBar::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &FindBar::OnThemeChanged, this);
    if (m_sci) {
        m_sci->Unbind(wxEVT_STC_MODIFIED, &FindBar::OnEditorModified, this);
        m_sci->Unbind(wxEVT_DESTROY, &FindBar::OnEditorDestroyed, this);
    }
}

//--------------------------------------------------------------------------------------------------------------------
// The user interface
//--------------------------------------------------------------------------------------------------------------------

void FindBar::CreateControls()
{
    const auto create_toolbar = [this]() {
        auto toolbar = new wxAuiToolBar(
            this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxAUI_TB_PLAIN_BACKGROUND | wxAUI_TB_NO_AUTORESIZE);
        toolbar->SetArtProvider(new clAuiToolBarArt());
        toolbar->Bind(wxEVT_TOOL, &FindBar::OnTool, this);
        return toolbar;
    };
    const auto create_field = [this](const wxString& hint) {
        auto field = new wxTextCtrl(
            this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER | wxTE_RICH2);
        field->SetHint(hint);
#ifdef __WXMSW__
        // A rich text field does not take the colours of the dark mode by itself
        field->SetBackgroundColour(clTheme::Get(clThemeColour::kInputBg));
        field->SetForegroundColour(clTheme::Get(clThemeColour::kText));
#endif
        field->SetMinSize(wxSize(clTheme::Scale(80), -1));
        field->Bind(wxEVT_KEY_DOWN, &FindBar::OnKeyDown, this);
        return field;
    };

    m_expander = create_toolbar();
    m_textCtrlFind = create_field(_("Find"));
    m_options = create_toolbar();
    m_message = new wxStaticText(
        this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END);
    m_actions = create_toolbar();
    m_textCtrlReplace = create_field(_("Replace"));
    m_buttonReplace = new wxButton(this, wxID_ANY, _("Replace"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_buttonReplaceAll =
        new wxButton(this, wxID_ANY, _("Replace All"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);

    const int gap = clTheme::Get(clThemeSize::kGap);
    auto find_row = new wxBoxSizer(wxHORIZONTAL);
    find_row->Add(m_textCtrlFind, 1, wxALIGN_CENTER_VERTICAL);
    find_row->Add(m_options, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
    find_row->Add(m_message, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
    find_row->Add(m_actions, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);

    m_replaceRow = new wxBoxSizer(wxHORIZONTAL);
    m_replaceRow->Add(m_textCtrlReplace, 1, wxALIGN_CENTER_VERTICAL);
    m_replaceRow->Add(m_buttonReplace, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
    m_replaceRow->Add(m_buttonReplaceAll, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);

    auto rows = new wxBoxSizer(wxVERTICAL);
    rows->Add(find_row, 0, wxEXPAND);
    rows->Add(m_replaceRow, 0, wxEXPAND | wxTOP, gap);

    auto sizer = new wxBoxSizer(wxHORIZONTAL);
    // The room at the left is also the place to drag, to change the width
    sizer->Add(m_expander, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 2 * gap);
    sizer->Add(rows, 1, wxEXPAND | wxALL, gap);
    SetSizer(sizer);

    m_textCtrlFind->Bind(wxEVT_TEXT, &FindBar::OnText, this);
    m_buttonReplace->Bind(wxEVT_BUTTON, &FindBar::OnReplace, this);
    m_buttonReplaceAll->Bind(wxEVT_BUTTON, &FindBar::OnReplaceAll, this);

    AddTools();
    ShowReplaceRow(false);
}

void FindBar::AddTools()
{
    // Also called when the icons change: start again
    auto images = clGetManager()->GetStdIcons();
    const bool is_replace = m_textCtrlReplace->IsShown();

    m_expander->Clear();
    clAuiToolBarArt::AddTool(m_expander,
                             XRCID("find_bar_expand"),
                             _("Replace"),
                             images->LoadBitmap(is_replace ? "chevron-down" : "chevron-right"),
                             is_replace ? _("Hide Replace") : _("Show Replace"));
    m_expander->Realize();

    m_options->Clear();
    clAuiToolBarArt::AddTool(m_options,
                             XRCID("case-sensitive"),
                             _("Case Sensitive"),
                             images->LoadBitmap("case-sensitive"),
                             _("Case Sensitive (Alt+C)"),
                             wxITEM_CHECK);
    clAuiToolBarArt::AddTool(m_options,
                             XRCID("whole-word"),
                             _("Whole Word"),
                             images->LoadBitmap("whole-word"),
                             _("Whole Word (Alt+W)"),
                             wxITEM_CHECK);
    clAuiToolBarArt::AddTool(m_options,
                             XRCID("use-regex"),
                             _("Regular Expression"),
                             images->LoadBitmap("regular-expression"),
                             _("Regular Expression (Alt+R)"),
                             wxITEM_CHECK);
    m_options->Realize();

    m_actions->Clear();
    clAuiToolBarArt::AddTool(m_actions,
                             XRCID("find_bar_previous"),
                             _("Find Previous"),
                             images->LoadBitmap("up"),
                             _("Previous Match (Shift+Enter)"));
    clAuiToolBarArt::AddTool(
        m_actions, XRCID("find_bar_next"), _("Find Next"), images->LoadBitmap("down"), _("Next Match (Enter)"));
    clAuiToolBarArt::AddTool(m_actions,
                             XRCID("replace-in-selection"),
                             _("In Selection"),
                             images->LoadBitmap("text_selection"),
                             _("Find in Selection (Alt+L)"),
                             wxITEM_CHECK);
    clAuiToolBarArt::AddTool(
        m_actions, XRCID("find_bar_more"), _("More"), images->LoadBitmap("more"), _("More Options"));
    clAuiToolBarArt::AddTool(
        m_actions, XRCID("find_bar_close"), _("Close"), images->LoadBitmap("x-close"), _("Close (Esc)"));
    m_actions->Realize();

    UpdateTools();
}

void FindBar::UpdateTools()
{
    m_options->ToggleTool(XRCID("case-sensitive"), m_searchFlags & wxSTC_FIND_MATCHCASE);
    m_options->ToggleTool(XRCID("whole-word"), m_searchFlags & wxSTC_FIND_WHOLEWORD);
    m_options->ToggleTool(XRCID("use-regex"), m_searchFlags & wxSTC_FIND_REGEXP);
    m_actions->ToggleTool(XRCID("replace-in-selection"), m_inSelection);

    const bool has_text = !m_textCtrlFind->GetValue().empty();
    m_actions->EnableTool(XRCID("find_bar_previous"), has_text);
    m_actions->EnableTool(XRCID("find_bar_next"), has_text);
    m_options->Refresh();
    m_actions->Refresh();

    const bool can_replace = has_text && m_sci && m_sci->IsEditable();
    m_buttonReplace->Enable(can_replace);
    m_buttonReplaceAll->Enable(can_replace);
}

void FindBar::UpdateSizes()
{
    // The bar is made when CodeLite starts, and is hidden most of the time: measure the texts again, because the zoom
    // or the font of the desktop can be different now
    for (wxButton* button : {m_buttonReplace, m_buttonReplaceAll}) {
        button->InvalidateBestSize();
    }
    for (wxTextCtrl* field : {m_textCtrlFind, m_textCtrlReplace}) {
        field->InvalidateBestSize();
        field->SetMinSize(wxSize(clTheme::Scale(80), -1));
    }
    // Room for the longest normal text, so that the other controls do not move while the user types
    m_message->SetMinSize(wxSize(m_message->GetTextExtent("999 of 9999").x, -1));
    m_buttonWidth = MeasureButtons();
}

int FindBar::MeasureButtons() const
{
    int width = 0;
    for (wxButton* button : {m_buttonReplace, m_buttonReplaceAll}) {
        button->InvalidateBestSize();
        width += button->GetBestSize().x;
    }
    return width;
}

void FindBar::ShowReplaceRow(bool show)
{
    UpdateSizes();
    if (m_textCtrlReplace->IsShown() != show) {
        m_replaceRow->ShowItems(show);
        AddTools();
    }
    Place();
    Layout();
}

wxWindow* FindBar::GetParentFor(wxStyledTextCtrl* sci) const
{
    // The highest window below the frame: every other window around the editor either shows its children as pages, or
    // places them with a sizer
    const wxWindow* top_level = wxGetTopLevelParent(sci);
    wxWindow* parent = sci;
    while (parent->GetParent() && parent->GetParent() != top_level) {
        parent = parent->GetParent();
    }
    return parent == sci || dynamic_cast<wxBookCtrlBase*>(parent) || dynamic_cast<wxAuiNotebook*>(parent)
               ? parent->GetParent()
               : parent;
}

void FindBar::Place()
{
    if (!m_isActive || !m_sci || !m_sci->IsShownOnScreen()) {
        if (IsShown()) {
            wxPanel::Show(false);
        }
        return;
    }

    wxWindow* parent = GetParentFor(m_sci);
    if (parent != GetParent()) {
        wxPanel::Show(false);
        Reparent(parent);
    }

    wxRect area = m_sci->GetClientRect();
    area.SetPosition(parent->ScreenToClient(m_sci->ClientToScreen(area.GetPosition())));

    const int gap = clTheme::Get(clThemeSize::kGap);
    const int room = std::max(1, area.width - 2 * gap);
    const int width = std::min(std::max(clTheme::Scale(m_width), clTheme::Scale(kMinWidth)), room);
    const int height = GetSizer()->CalcMin().y;
    const wxRect rect{
        area.GetRight() - gap - width + 1, m_atBottom ? area.GetBottom() - gap - height + 1 : area.y, width, height};

#ifdef __WXMSW__
    // Windows lets a window that is below paint over one that is above, unless the one below has this style. Without it
    // the editor painted over the bar, and the text fields could not be seen. wxCLIP_SIBLINGS does nothing here
    for (wxWindow* sibling : parent->GetChildren()) {
        if (sibling != this && !sibling->IsTopLevel()) {
            const HWND handle = static_cast<HWND>(sibling->GetHandle());
            ::SetWindowLongPtr(handle, GWL_STYLE, ::GetWindowLongPtr(handle, GWL_STYLE) | WS_CLIPSIBLINGS);
        }
    }
#endif

    const bool is_new = !IsShown();
    if (rect != GetRect()) {
        SetSize(rect);
        Layout();
        Refresh();
    }
    if (is_new) {
        wxPanel::Show(true);
        Raise();
    }
}

void FindBar::SetMessage(const wxString& message, bool is_error)
{
    m_message->SetForegroundColour(clTheme::Get(is_error ? clThemeColour::kError : clThemeColour::kDimText));
    if (m_message->GetLabel() != message) {
        m_message->SetLabel(message);
    }
    m_message->Refresh();
}

bool FindBar::Show(bool show)
{
    if (show && !m_sci) {
        return false;
    }
    return DoShow(show, wxEmptyString, false);
}

bool FindBar::Show(const wxString& find_what, bool show_replace)
{
    return m_sci && DoShow(true, find_what, show_replace);
}

bool FindBar::ShowForPlugins()
{
    // Let the plugins a chance to provide their own window
    clFindEvent event(wxEVT_FINDBAR_ABOUT_TO_SHOW);
    EventNotifier::Get()->ProcessEvent(event);
    SetEditor(event.GetCtrl());
    return Show(m_sci != nullptr);
}

bool FindBar::DoShow(bool show, const wxString& find_what, bool show_replace)
{
    const bool was_active = m_isActive;
    m_isActive = show && m_sci;
    if (!m_isActive) {
        if (was_active) {
            ClearMarks();
            m_inSelection = false;
            m_matches.clear();
            m_timer.Stop();
        }
        const bool had_focus = wxWindow::FindFocus() && IsDescendant(wxWindow::FindFocus());
        if (HasCapture()) {
            EndResize(true);
        }
        Place();
        if (m_sci && (had_focus || was_active)) {
            m_sci->SetFocus();
        }
        return was_active;
    }

    if (EditorConfigST::Get()->GetOptions()->GetClearHighlightedWordsOnFind()) {
        // The words that were marked with a double-click
        m_sci->SetIndicatorCurrent(1);
        m_sci->IndicatorClearRange(0, m_sci->GetLength());
    }

    wxString text = find_what.empty() ? GetEditorSelection() : find_what;
    if (text.Contains("\n")) {
        // Several lines are selected: the user wants to search in them, not for them
        SetInSelection(true);
    } else {
        SetInSelection(false);
        // Ctrl+F on a match of the regular expression keeps the expression
        if (!text.empty() && !((m_searchFlags & wxSTC_FIND_REGEXP) && IsMatchSelected())) {
            SetFindText(text);
        }
    }

    m_atBottom = false;
    // Replace stays open when the user opened it with the arrow
    ShowReplaceRow(show_replace || (was_active && m_textCtrlReplace->IsShown()));
    RefreshMatches();
    FocusFindField();
    return !was_active;
}

void FindBar::FocusFindField()
{
    m_textCtrlFind->SetFocus();
    m_textCtrlFind->SelectAll();
    // The menu that was used gives the focus back to the editor after this event
    CallAfter([this]() {
        if (m_isActive && wxWindow::FindFocus() == m_sci) {
            m_textCtrlFind->SetFocus();
            m_textCtrlFind->SelectAll();
        }
    });
}

void FindBar::SetEditor(wxStyledTextCtrl* sci)
{
    if (sci == m_sci) {
        return;
    }
    if (m_sci) {
        ClearMarks();
        m_sci->Unbind(wxEVT_STC_MODIFIED, &FindBar::OnEditorModified, this);
        m_sci->Unbind(wxEVT_DESTROY, &FindBar::OnEditorDestroyed, this);
    }
    m_sci = sci;
    m_matches.clear();
    m_inSelection = false;
    m_atBottom = false;
    if (!m_sci) {
        DoShow(false, wxEmptyString, false);
        return;
    }
    m_sci->Bind(wxEVT_STC_MODIFIED, &FindBar::OnEditorModified, this);
    m_sci->Bind(wxEVT_DESTROY, &FindBar::OnEditorDestroyed, this);
    if (m_isActive) {
        RefreshMatches();
        Place();
    }
}

wxString FindBar::GetFindWhat() const { return m_textCtrlFind->GetValue(); }

void FindBar::SetFindText(const wxString& text)
{
    // This is a text from an editor. In a regular expression, for example "(" has another meaning
    m_textCtrlFind->ChangeValue(m_searchFlags & wxSTC_FIND_REGEXP ? wxRegEx::QuoteMeta(text) : text);
}

bool FindBar::IsMatchSelected()
{
    const TargetRange selection{m_sci->GetSelectionStart(), m_sci->GetSelectionEnd()};
    return selection.end_pos > selection.start_pos && DoFind(FIND_DEFAULT, selection).Equals(selection);
}

//--------------------------------------------------------------------------------------------------------------------
// Searching
//--------------------------------------------------------------------------------------------------------------------

TargetRange FindBar::GetSearchRange() const
{
    return m_inSelection ? m_selectionRange : TargetRange{0, static_cast<int>(m_sci->GetLastPosition())};
}

TargetRange FindBar::DoFind(size_t find_flags, const TargetRange& target)
{
    if (!m_sci || m_textCtrlFind->GetValue().empty()) {
        return {};
    }

    int target_start = target.start_pos;
    int target_end = target.end_pos;
    if (target.IsOk()) {
        if (find_flags & FIND_PREV) {
            // searching backward, switch the range positions
            std::swap(target_start, target_end);
        }
    } else {
        // Start from the selection. A search while the user types can find the selected text again
        const TargetRange range = GetSearchRange();
        const bool from_start = find_flags & (FIND_PREV | FIND_INCREMENT);
        target_start = from_start ? m_sci->GetSelectionStart() : m_sci->GetSelectionEnd();
        target_start = std::clamp(target_start, range.start_pos, range.end_pos);
        target_end = find_flags & FIND_PREV ? range.start_pos : range.end_pos;
    }

    TargetRange result;
    if (target_end == target_start) {
        result.why = TargetRange::EMPTY_RANGE;
        return result;
    }

    int options = m_searchFlags & (wxSTC_FIND_MATCHCASE | wxSTC_FIND_WHOLEWORD);
    if (m_searchFlags & wxSTC_FIND_REGEXP) {
        options |= wxSTC_FIND_REGEXP | wxSTC_FIND_POSIX;
    }
    m_sci->SetSearchFlags(options);
    m_sci->SetTargetStart(target_start);
    m_sci->SetTargetEnd(target_end);
    const int where = m_sci->SearchInTarget(m_textCtrlFind->GetValue());
    if (where < 0) {
        if (m_sci->GetStatus() == wxSTC_STATUS_WARN_REGEX || where < wxNOT_FOUND) {
            result.why = TargetRange::BAD_PATTERN;
            m_sci->SetStatus(wxSTC_STATUS_OK);
        } else {
            result.why = find_flags & FIND_PREV ? TargetRange::REACHED_SOF : TargetRange::REACHED_EOF;
        }
        return result;
    }

    result = {m_sci->GetTargetStart(), m_sci->GetTargetEnd()};
    if (find_flags & FIND_GOTOLINE) {
        SelectMatch(m_sci, result);

        // Is the match behind the bar? Then place the bar at the bottom
        const int line_height = m_sci->TextHeight(m_sci->LineFromPosition(result.start_pos));
        const wxPoint from = m_sci->PointFromPosition(result.start_pos);
        const wxPoint to = m_sci->PointFromPosition(result.end_pos);
        const int right = to.y == from.y ? to.x : m_sci->GetClientSize().x;
        const wxRect match_rect{from.x, from.y, std::max(1, right - from.x), line_height};
        const wxSize bar = GetSize();
        const wxRect bar_rect{m_sci->GetClientSize().x - bar.x, 0, bar.x, bar.y};
        m_atBottom = m_isActive && bar_rect.Intersects(match_rect);
        Place();
    }
    return result;
}

TargetRange FindBar::DoFindWithWrap(size_t find_flags)
{
    if (!m_sci) {
        return {};
    }
    if (!(find_flags & FIND_INCREMENT)) {
        // A search that the user asked for (Enter, the buttons, Find Next / Previous). Not a search while typing: this
        // would add each partial word to the history
        UpdateFindHistory();
    }

    const TargetRange selection{m_sci->GetSelectionStart(), m_sci->GetSelectionEnd()};
    TargetRange result = DoFind(find_flags);
    if (result.IsOk() && result.start_pos == result.end_pos && result.Equals(selection) &&
        !(find_flags & FIND_INCREMENT)) {
        // An empty match (for example "^") at the caret: go on to the next one
        const TargetRange range = GetSearchRange();
        if (find_flags & FIND_PREV) {
            result = DoFind(find_flags, {range.start_pos, m_sci->PositionBefore(result.start_pos)});
        } else {
            result = DoFind(find_flags, {m_sci->PositionAfter(result.start_pos), range.end_pos});
        }
    }
    if (!result.IsOk() && result.why != TargetRange::BAD_PATTERN) {
        // reached end or start of the document: continue from the other end
        result = DoFind(find_flags, GetSearchRange());
        if (result.IsOk() && !(find_flags & FIND_INCREMENT) && !result.Equals(selection)) {
            clGetManager()->SetStatusMessage(
                find_flags & FIND_PREV ? _("Search continued from the end") : _("Search continued from the start"), 3);
        }
    }
    if (result.why == TargetRange::BAD_PATTERN) {
        SetMessage(_("Bad pattern"), true);
    } else {
        UpdateCount();
    }
    return result;
}

void FindBar::FindFromEditor(wxStyledTextCtrl* sci, bool use_selection, bool is_next)
{
    SetEditor(sci);
    const wxString text = use_selection ? GetEditorSelection() : wxString();
    // The selection is often the last match. Do not replace the text of the user with it: "a.*b" would become the
    // text that it found
    if (!text.empty() && !text.Contains("\n") && !IsMatchSelected()) {
        SetFindText(text);
        RefreshMatches();
        UpdateTools();
    }
    is_next ? FindNext() : FindPrevious();
}

void FindBar::FindPrevious() { DoFindWithWrap(FIND_PREV | FIND_GOTOLINE); }
void FindBar::FindNext() { DoFindWithWrap(FIND_DEFAULT | FIND_GOTOLINE); }

TargetRange::Vec_t FindBar::DoFindAll(const TargetRange& target, size_t max_matches, long max_time_ms)
{
    TargetRange::Vec_t matches;
    if (!m_sci || !target.IsOk()) {
        return matches;
    }

    wxStopWatch sw;
    TargetRange range = target;
    while (range.start_pos < range.end_pos) {
        const TargetRange match = DoFind(FIND_DEFAULT, range);
        if (!match.IsOk()) {
            break;
        }
        matches.push_back(match);
        // Go on after an empty match, or the same one is found again
        range.start_pos = match.end_pos > match.start_pos ? match.end_pos : m_sci->PositionAfter(match.end_pos);
        if ((max_matches > 0 && matches.size() >= max_matches) || (max_time_ms > 0 && sw.Time() > max_time_ms)) {
            break;
        }
    }
    return matches;
}

void FindBar::RefreshMatches()
{
    m_timer.Stop();
    if (!m_sci || !m_isActive) {
        return;
    }

    ClearMarks();
    m_matches = DoFindAll(GetSearchRange(), kMaxMatches, kMaxCountTime);
    m_tooManyMatches = false;
    if (!m_matches.empty()) {
        const int next = std::max(m_matches.back().end_pos, m_sci->PositionAfter(m_matches.back().start_pos));
        const TargetRange rest{next, GetSearchRange().end_pos};
        m_tooManyMatches = rest.start_pos < rest.end_pos && DoFind(FIND_DEFAULT, rest).IsOk();
    }

    if (m_highlightMatches) {
        m_sci->SetIndicatorCurrent(INDICATOR_FIND_BAR_WORD_HIGHLIGHT);
        for (const TargetRange& match : m_matches) {
            m_sci->IndicatorFillRange(match.start_pos, match.end_pos - match.start_pos);
        }
    }
    if (auto editor = dynamic_cast<clEditor*>(m_sci); editor && m_markLines && !m_matches.empty()) {
        editor->SetFindBookmarksActive(true);
        int last_line = wxNOT_FOUND;
        for (const TargetRange& match : m_matches) {
            const int line = m_sci->LineFromPosition(match.start_pos);
            if (line != last_line) {
                m_sci->MarkerAdd(line, smt_find_bookmark);
                last_line = line;
            }
        }
    }
    UpdateTools();
    UpdateCount();
}

void FindBar::ClearMarks()
{
    if (!m_sci) {
        return;
    }
    m_sci->SetIndicatorCurrent(INDICATOR_FIND_BAR_WORD_HIGHLIGHT);
    m_sci->IndicatorClearRange(0, m_sci->GetLength());
    if (auto editor = dynamic_cast<clEditor*>(m_sci)) {
        editor->SetFindBookmarksActive(false);
        editor->DelAllMarkers(smt_find_bookmark);
    }
}

void FindBar::UpdateCount()
{
    if (!m_sci || !m_isActive) {
        return;
    }
    m_countedSelection = {m_sci->GetSelectionStart(), m_sci->GetSelectionEnd()};
    if (m_textCtrlFind->GetValue().empty()) {
        SetMessage(wxEmptyString);
        return;
    }
    if (m_matches.empty()) {
        const TargetRange range = GetSearchRange();
        const bool is_bad =
            range.start_pos < range.end_pos && DoFind(FIND_DEFAULT, range).why == TargetRange::BAD_PATTERN;
        SetMessage(is_bad ? _("Bad pattern") : _("No results"), true);
        return;
    }

    wxString total;
    total << m_matches.size();
    if (m_tooManyMatches) {
        total << "+";
    }
    const auto iter = std::lower_bound(
        m_matches.begin(), m_matches.end(), m_countedSelection.start_pos, [](const TargetRange& match, int pos) {
            return match.start_pos < pos;
        });
    if (iter != m_matches.end() && iter->Equals(m_countedSelection)) {
        SetMessage(wxString::Format(_("%s of %s"), wxString() << (iter - m_matches.begin() + 1), total));
    } else {
        SetMessage(wxString::Format(_("%s found"), total));
    }
}

void FindBar::DoSelectAll()
{
    if (!m_sci) {
        return;
    }
    wxBusyCursor bc;
    UpdateFindHistory();
    const auto matches = DoFindAll(GetSearchRange(), kMaxMatches);
    if (matches.empty()) {
        UpdateCount();
        return;
    }

    DoShow(false, wxEmptyString, false);
    SelectMatch(m_sci, matches[0]);
    for (size_t i = 1; i < matches.size(); ++i) {
        m_sci->AddSelection(matches[i].start_pos, matches[i].end_pos);
    }
    m_sci->SetMainSelection(0);
    // More selections make the editor very slow
    const wxString message = matches.size() >= kMaxMatches
                                 ? _("There are many matches. Only the first %lu are selected")
                                 : _("Selected %lu matches");
    clGetManager()->SetStatusMessage(wxString::Format(message, (unsigned long)matches.size()), 5);
}

int FindBar::DoReplace(const TargetRange& range)
{
    m_sci->SetTargetStart(range.start_pos);
    m_sci->SetTargetEnd(range.end_pos);
    return m_searchFlags & wxSTC_FIND_REGEXP ? m_sci->ReplaceTargetRE(m_textCtrlReplace->GetValue())
                                             : m_sci->ReplaceTarget(m_textCtrlReplace->GetValue());
}

wxString FindBar::GetReplacement(const TargetRange& match) const
{
    const wxString text = m_textCtrlReplace->GetValue();
    if (!(m_searchFlags & wxSTC_FIND_REGEXP)) {
        return text;
    }

    // The same rules as wxStyledTextCtrl::ReplaceTargetRE()
    static const wxString kEscapes = "abfnrtv\\";
    static const wxString kValues = "\a\b\f\n\r\t\v\\";
    wxString result;
    for (size_t i = 0; i < text.length(); ++i) {
        if (text[i] != '\\' || i + 1 == text.length()) {
            result << text[i];
            continue;
        }
        const wxUniChar next = text[++i];
        const size_t escape = kEscapes.find(next);
        if (next == '0') {
            result << m_sci->GetTextRange(match.start_pos, match.end_pos);
        } else if (next >= '1' && next <= '9') {
            result << m_sci->GetTag(static_cast<int>(next.GetValue() - '0'));
        } else if (escape != wxString::npos) {
            result << kValues[escape];
        } else {
            result << '\\' << next;
        }
    }
    return result;
}

void FindBar::OnReplace(wxCommandEvent& WXUNUSED(event))
{
    if (!m_sci || !m_sci->IsEditable()) {
        return;
    }

    // Replace the selected text when it is a match. If not, only go to the next match, so that the user sees it first
    const TargetRange selection{m_sci->GetSelectionStart(), m_sci->GetSelectionEnd()};
    const TargetRange match = DoFind(FIND_DEFAULT, selection);
    if (match.IsOk() && match.Equals(selection)) {
        const int length = DoReplace(match);
        m_sci->SetSelection(match.start_pos + length, match.start_pos + length);
        UpdateReplaceHistory();
    }
    DoFindWithWrap(FIND_DEFAULT | FIND_GOTOLINE);
    RefreshMatches();
}

void FindBar::OnReplaceAll(wxCommandEvent& WXUNUSED(event)) { DoReplaceAll(); }

void FindBar::DoReplaceAll()
{
    if (!m_sci || !m_sci->IsEditable()) {
        return;
    }

    wxBusyCursor bc;
    const int first_line = m_sci->GetFirstVisibleLine();
    const int caret_line = m_sci->GetCurrentLine();

    // Find all the matches before the first change: after a change the text can match again at the same place, for
    // example "^ " when a line starts with more than one space
    struct Replacement {
        TargetRange match;
        wxString text;
    };
    std::vector<Replacement> replacements;
    TargetRange range = GetSearchRange();
    while (range.start_pos < range.end_pos) {
        const TargetRange match = DoFind(FIND_DEFAULT, range);
        if (!match.IsOk()) {
            break;
        }
        replacements.push_back({match, GetReplacement(match)});
        // Go on after an empty match, or the same one is found again
        range.start_pos = match.end_pos > match.start_pos ? match.end_pos : m_sci->PositionAfter(match.end_pos);
    }

    // From the last one to the first one, so that the positions stay correct
    const int count = static_cast<int>(replacements.size());
    const int old_length = m_sci->GetLength();
    m_isReplacing = true;
    m_sci->BeginUndoAction();
    for (auto iter = replacements.rbegin(); iter != replacements.rend(); ++iter) {
        m_sci->SetTargetStart(iter->match.start_pos);
        m_sci->SetTargetEnd(iter->match.end_pos);
        m_sci->ReplaceTarget(iter->text);
    }
    m_sci->EndUndoAction();
    m_isReplacing = false;
    if (m_inSelection) {
        // The replaced text can be longer or shorter
        m_selectionRange.end_pos += m_sci->GetLength() - old_length;
    }

    UpdateFindHistory();
    UpdateReplaceHistory();
    if (count > 0) {
        const int pos = m_sci->PositionFromLine(caret_line);
        m_sci->SetSelection(pos, pos);
        m_sci->SetFirstVisibleLine(first_line);
    }
    RefreshMatches();
    clGetManager()->SetStatusMessage(wxString::Format(_("Made %d replacements"), count), 5);
}

void FindBar::ToggleFlag(int flag)
{
    m_searchFlags ^= flag;
    clConfig::Get().Write(kConfigSearchFlags, static_cast<int>(m_searchFlags));
    RefreshMatches();
}

wxString FindBar::GetEditorSelection() const
{
    for (int i = 0; m_sci && i < m_sci->GetSelections(); ++i) {
        const int start = m_sci->GetSelectionNStart(i);
        const int end = m_sci->GetSelectionNEnd(i);
        if (end > start) {
            return m_sci->GetTextRange(start, end);
        }
    }
    return wxEmptyString;
}

void FindBar::SetInSelection(bool in_selection)
{
    // Keep the range: the selection changes with every match
    m_inSelection = in_selection && m_sci && m_sci->GetSelectionEnd() > m_sci->GetSelectionStart();
    if (m_inSelection) {
        m_selectionRange = {m_sci->GetSelectionStart(), m_sci->GetSelectionEnd()};
    } else if (in_selection) {
        clGetManager()->SetStatusMessage(_("Select some lines first"), 3);
    }
    UpdateTools();
}

//--------------------------------------------------------------------------------------------------------------------
// Events
//--------------------------------------------------------------------------------------------------------------------

void FindBar::OnTool(wxCommandEvent& event)
{
    const int id = event.GetId();
    if (id == XRCID("case-sensitive")) {
        ToggleFlag(wxSTC_FIND_MATCHCASE);
    } else if (id == XRCID("whole-word")) {
        ToggleFlag(wxSTC_FIND_WHOLEWORD);
    } else if (id == XRCID("use-regex")) {
        ToggleFlag(wxSTC_FIND_REGEXP);
    } else if (id == XRCID("replace-in-selection")) {
        SetInSelection(!m_inSelection);
        RefreshMatches();
    } else if (id == XRCID("find_bar_previous")) {
        FindPrevious();
    } else if (id == XRCID("find_bar_next")) {
        FindNext();
    } else if (id == XRCID("find_bar_expand")) {
        // The toolbar can not be filled again inside its own event
        CallAfter([this]() {
            ShowReplaceRow(!m_textCtrlReplace->IsShown());
            (m_textCtrlReplace->IsShown() ? m_textCtrlReplace : m_textCtrlFind)->SetFocus();
        });
    } else if (id == XRCID("find_bar_more")) {
        CallAfter(&FindBar::ShowMoreMenu);
    } else if (id == XRCID("find_bar_close")) {
        CallAfter([this]() { Show(false); });
    }
}

void FindBar::OnText(wxCommandEvent& event)
{
    event.Skip();
    if (!m_isActive) {
        return;
    }
    DoFindWithWrap(FIND_INCREMENT | FIND_GOTOLINE);
    // Count when the user stops typing
    m_timer.StartOnce(kRefreshDelay);
    UpdateTools();
}

void FindBar::OnKeyDown(wxKeyEvent& event)
{
    if (event.GetKeyCode() == WXK_UP || event.GetKeyCode() == WXK_DOWN) {
        ShowHistoryMenu(dynamic_cast<wxTextCtrl*>(event.GetEventObject()));
        return;
    }
    event.Skip();
}

void FindBar::OnCharHook(wxKeyEvent& event)
{
    if (clKeyboardManager::Get()->IsWaitingForSecondStep()) {
        event.Skip();
        return;
    }

    const auto is_command_key = [&event](const wxString& command) {
        const auto shortcuts = clKeyboardManager::Get()->GetShortcutsForCommand(wxXmlResource::GetXRCID(command));
        return std::any_of(
            shortcuts.begin(), shortcuts.end(), [&event](const auto& shortcut) { return shortcut.IsPressed(event); });
    };
    const int key = event.GetKeyCode();
    const int modifiers = event.GetModifiers();

    if (key == WXK_ESCAPE) {
        Show(false);
    } else if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
        if (wxWindow::FindFocus() == m_textCtrlReplace && modifiers == wxMOD_NONE) {
            wxCommandEvent dummy;
            OnReplace(dummy);
        } else if (wxWindow::FindFocus() == m_textCtrlReplace && modifiers == wxMOD_CONTROL) {
            DoReplaceAll();
        } else if (modifiers == wxMOD_ALT) {
            DoSelectAll();
        } else if (wxWindow::FindFocus() == m_textCtrlFind) {
            modifiers == wxMOD_SHIFT ? FindPrevious() : FindNext();
        } else {
            event.Skip(); // a button
        }
    } else if (key == WXK_TAB && modifiers == wxMOD_NONE && wxWindow::FindFocus() == m_textCtrlFind &&
               m_textCtrlReplace->IsShown()) {
        // Skip the buttons between the two fields
        m_textCtrlReplace->SetFocus();
        m_textCtrlReplace->SelectAll();
    } else if (key == WXK_TAB && modifiers == wxMOD_SHIFT && wxWindow::FindFocus() == m_textCtrlReplace) {
        FocusFindField();
    } else if (modifiers == wxMOD_ALT && key == 'C') {
        ToggleFlag(wxSTC_FIND_MATCHCASE);
    } else if (modifiers == wxMOD_ALT && key == 'W') {
        ToggleFlag(wxSTC_FIND_WHOLEWORD);
    } else if (modifiers == wxMOD_ALT && key == 'R') {
        ToggleFlag(wxSTC_FIND_REGEXP);
    } else if (modifiers == wxMOD_ALT && key == 'L') {
        SetInSelection(!m_inSelection);
        RefreshMatches();
    } else if (is_command_key("find_next")) {
        FindNext();
    } else if (is_command_key("find_previous")) {
        FindPrevious();
    } else if (is_command_key("id_find")) {
        FocusFindField();
    } else if (is_command_key("id_replace")) {
        ShowReplaceRow(true);
        m_textCtrlReplace->SetFocus();
    } else {
        event.Skip();
    }
}

void FindBar::FindWordAtCaret(wxCommandEvent& event, size_t find_flags)
{
    wxWindow* focus = wxWindow::FindFocus();
    if (!m_sci || (focus != m_sci && focus != m_textCtrlFind) || m_sci->GetLength() == 0) {
        event.Skip();
        return;
    }

    wxString text = GetEditorSelection();
    if (text.empty()) {
        const int pos = m_sci->GetCurrentPos();
        const int start = m_sci->WordStartPosition(pos, true);
        const int end = m_sci->WordEndPosition(pos, true);
        text = m_sci->GetTextRange(start, end);
        if (text.empty()) {
            return;
        }
        m_sci->SetSelection(start, end);
    }
    SetFindText(text);
    DoFindWithWrap(find_flags | FIND_GOTOLINE);
    RefreshMatches();
}

void FindBar::OnFindNextCaret(wxCommandEvent& event) { FindWordAtCaret(event, FIND_DEFAULT); }
void FindBar::OnFindPreviousCaret(wxCommandEvent& event) { FindWordAtCaret(event, FIND_PREV); }

void FindBar::OnReleaseEditor(clFindEvent& event)
{
    if (event.GetCtrl() && event.GetCtrl() == m_sci) {
        SetEditor(nullptr);
    }
}

void FindBar::OnEditorFocus(clCommandEvent& event)
{
    event.Skip();
    auto sci = dynamic_cast<wxStyledTextCtrl*>(wxWindow::FindFocus());
    // While the bar is open it follows the user to another code editor, but not to the output panes
    if (sci && (!m_isActive || dynamic_cast<clEditor*>(sci))) {
        SetEditor(sci);
    }
}

void FindBar::OnEditorModified(wxStyledTextEvent& event)
{
    event.Skip();
    const int type = event.GetModificationType();
    if (!m_isActive || m_isReplacing || !(type & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT))) {
        return;
    }
    if (m_inSelection) {
        const int length = type & wxSTC_MOD_INSERTTEXT ? event.GetLength() : -event.GetLength();
        const int pos = event.GetPosition();
        if (pos < m_selectionRange.start_pos) {
            m_selectionRange.start_pos = std::max(pos, m_selectionRange.start_pos + length);
        }
        if (pos <= m_selectionRange.end_pos) {
            m_selectionRange.end_pos =
                std::max(std::max(pos, m_selectionRange.start_pos), m_selectionRange.end_pos + length);
        }
    }
    m_timer.StartOnce(kRefreshDelay);
}

void FindBar::OnEditorDestroyed(wxWindowDestroyEvent& event)
{
    event.Skip();
    if (event.GetEventObject() != m_sci) {
        return;
    }
    // Do not use the editor any more, and leave its window before that is deleted too
    m_sci = nullptr;
    m_matches.clear();
    m_isActive = false;
    wxPanel::Show(false);
    if (GetParent() != m_home) {
        Reparent(m_home);
    }
}

void FindBar::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    AddTools();
    UpdateSizes();
    Place();
    Layout();
    Refresh();
}

void FindBar::OnIdle(wxIdleEvent& event)
{
    event.Skip();
    if (!m_isActive) {
        return;
    }
    if (m_textCtrlReplace->IsShown() && MeasureButtons() != m_buttonWidth) {
        // After a change of the zoom, GTK gives a control its new font only when it is shown
        UpdateSizes();
        Layout();
    }
    Place();
    if (m_sci && !m_timer.IsRunning() &&
        !m_countedSelection.Equals({m_sci->GetSelectionStart(), m_sci->GetSelectionEnd()})) {
        UpdateCount();
    }
}

void FindBar::OnTimer(wxTimerEvent& WXUNUSED(event)) { RefreshMatches(); }

void FindBar::OnPaint(wxPaintEvent& WXUNUSED(event))
{
    wxAutoBufferedPaintDC dc(this);
    dc.SetPen(clTheme::Get(clThemeColour::kInputBorder));
    dc.SetBrush(clTheme::Get(clThemeColour::kPopupBg));
    dc.DrawRectangle(GetClientRect());
}

bool FindBar::CancelSashDrag()
{
    if (!HasCapture()) {
        return false;
    }
    EndResize(false);
    return true;
}

void FindBar::EndResize(bool keep)
{
    if (HasCapture()) {
        ReleaseMouse();
    }
    SetCursor(wxNullCursor);
    if (keep) {
        clConfig::Get().Write(kConfigWidth, m_width);
    } else {
        m_width = m_dragOldWidth;
        Place();
    }
}

void FindBar::OnMouse(wxMouseEvent& event)
{
    if (HasCapture() && event.Moving()) {
        // The release of the button was lost
        EndResize(true);
        return;
    }
    // Drag the left side to change the width. When the mouse leaves, for example to a button of this bar, the cursor
    // must go back: the buttons show the cursor of the bar
    const bool is_on_edge = !event.Leaving() && event.GetX() < clTheme::Scale(8);
    SetCursor(is_on_edge || HasCapture() ? wxCursor(wxCURSOR_SIZEWE) : wxNullCursor);

    const int mouse_x = wxGetMousePosition().x;
    if (event.LeftDown() && is_on_edge) {
        m_dragStart = mouse_x;
        m_dragWidth = GetSize().x;
        m_dragOldWidth = m_width;
        CaptureMouse();
    } else if (event.Dragging() && HasCapture()) {
        const int zoomed_width = m_dragWidth + m_dragStart - mouse_x;
        m_width = std::max(kMinWidth, zoomed_width * 100 / std::max(1, clTheme::Scale(100)));
        Place();
    } else if (event.LeftUp() && HasCapture()) {
        EndResize(true);
    } else {
        event.Skip();
    }
}

void FindBar::OnCaptureLost(wxMouseCaptureLostEvent& WXUNUSED(event))
{
    SetCursor(wxNullCursor);
    clConfig::Get().Write(kConfigWidth, m_width);
}

void FindBar::ShowMoreMenu()
{
    wxMenu menu;
    menu.AppendCheckItem(XRCID("highlight-matches"), _("Highlight All Matches"))->Check(m_highlightMatches);
    menu.AppendCheckItem(XRCID("find_bar_mark_lines"), _("Mark the Lines with a Bookmark"))->Check(m_markLines);
    menu.AppendSeparator();
    menu.Append(XRCID("find_bar_select_all"), _("Select All Matches (Alt+Enter)"));
    menu.Append(XRCID("find_bar_recent"), _("Recent Searches... (Down)"));

    menu.Bind(wxEVT_MENU, [this](wxCommandEvent& event) {
        if (event.GetId() == XRCID("highlight-matches")) {
            m_highlightMatches = event.IsChecked();
            clConfig::Get().Write(kConfigHighlight, m_highlightMatches);
            RefreshMatches();
        } else if (event.GetId() == XRCID("find_bar_mark_lines")) {
            m_markLines = event.IsChecked();
            clConfig::Get().Write(kConfigMarkLines, m_markLines);
            RefreshMatches();
        } else if (event.GetId() == XRCID("find_bar_select_all")) {
            CallAfter(&FindBar::DoSelectAll);
        } else if (event.GetId() == XRCID("find_bar_recent")) {
            CallAfter(&FindBar::ShowHistoryMenu, m_textCtrlFind);
        }
    });
    const wxRect tool = m_actions->GetToolRect(XRCID("find_bar_more"));
    m_actions->PopupMenu(&menu, tool.GetBottomLeft());
}

void FindBar::ShowHistoryMenu(wxTextCtrl* ctrl)
{
    if (!ctrl) {
        return;
    }
    const wxArrayString& items = ctrl == m_textCtrlFind ? m_findHistory.m_commands : m_replaceHistory.m_commands;
    if (items.empty()) {
        return;
    }

    wxMenu menu;
    const int first_id = wxWindow::NewControlId(kMaxHistoryItems);
    for (size_t i = 0; i < std::min(items.size(), kMaxHistoryItems); ++i) {
        menu.Append(first_id + i, wxControl::EscapeMnemonics(items[i]));
    }
    const int id = ctrl->GetPopupMenuSelectionFromUser(menu, ctrl->GetClientRect().GetBottomLeft());
    wxString text;
    if (id != wxID_NONE) {
        text = items[id - first_id];
    }
    wxWindow::UnreserveControlId(first_id, kMaxHistoryItems);
    if (id == wxID_NONE) {
        return;
    }

    ctrl->SetValue(text);
    ctrl->SetInsertionPointEnd();
    // The last used item goes to the top of the list
    ctrl == m_textCtrlFind ? UpdateFindHistory() : UpdateReplaceHistory();
}

void FindBar::UpdateFindHistory()
{
    const wxString find_what = m_textCtrlFind->GetValue();
    if (find_what.Strip(wxString::both).IsEmpty() ||
        (!m_findHistory.m_commands.empty() && m_findHistory.m_commands[0] == find_what)) {
        // Nothing to add, or already the first item: do not save the configuration again
        return;
    }
    m_findHistory.Add(find_what);
    clConfig::Get().SetQuickFindSearchItems(m_findHistory.m_commands);
}

void FindBar::UpdateReplaceHistory()
{
    // An empty "Replace with" is a valid replacement, but there is nothing to remember
    const wxString replace_with = m_textCtrlReplace->GetValue();
    if (replace_with.Strip(wxString::both).IsEmpty() ||
        (!m_replaceHistory.m_commands.empty() && m_replaceHistory.m_commands[0] == replace_with)) {
        return;
    }
    m_replaceHistory.Add(replace_with);
    clConfig::Get().SetQuickFindReplaceItems(m_replaceHistory.m_commands);
}
