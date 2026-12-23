#include "clPeekView.hpp"

#include "ColoursAndFontsManager.h"
#include "Keyboard/clKeyboardManager.h"
#include "LSP/LSPManager.hpp"
#include "clSTCHelper.hpp"
#include "clSystemSettings.h"
#include "clThemedTreeCtrl.h"
#include "codelite_events.h"
#include "drawingutils.h"
#include "event_notifier.h"
#include "fileutils.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "wxCodeCompletionBoxManager.h"

#include <algorithm>
#include <set>
#include <wx/app.h>
#include <wx/dcbuffer.h>
#include <wx/filename.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/tokenzr.h>
#include <wx/xrc/xmlres.h>

namespace
{
constexpr int kMinRows = 8;
constexpr int kMaxRows = 22;
// Rows above the definition, so the user sees what is around it
constexpr int kRowsAboveDefinition = 2;

/// The annotation that makes room for the view. Its text also tells it apart from the messages of the compiler
wxString GetRoomText(int rows)
{
    wxString text;
    for (int i = 1; i < rows; ++i) {
        text << " \n";
    }
    return text << " ";
}

bool IsRoomText(const wxString& text) { return !text.empty() && text.find_first_not_of(" \n") == wxString::npos; }

/// Does the command use the caret, or the text, of the active editor? It is the editor below the view, where the user
/// does not look, so these commands must not run while the view has the focus
bool IsActiveEditorCommand(const MenuItemData& command)
{
    static const std::set<wxString> menus = {_("Edit"),
                                             _("Code"),
                                             _("Code | Refactor and Generate"),
                                             _("Source Code Formatter"),
                                             _("Go | Bookmarks"),
                                             _("Go | C++")};
    static const std::set<wxString> commands = {"ID_QUICK_ADD_NEXT",
                                                "ID_QUICK_FIND_ALL",
                                                "call_hierarchy",
                                                "find_next_at_caret",
                                                "find_previous_at_caret",
                                                "git_revert_change",
                                                "goto_linenumber",
                                                "id_replace",
                                                "insert_breakpoint",
                                                "insert_logpoint",
                                                "local_history",
                                                "peek_definition",
                                                "peek_references"};
    return menus.count(command.parentMenu) || commands.count(command.resourceID);
}

bool HasFocusInside(const wxWindow* win)
{
    for (const wxWindow* focus = wxWindow::FindFocus(); focus != nullptr; focus = focus->GetParent()) {
        if (focus == win) {
            return true;
        }
        if (focus->IsTopLevel()) {
            break;
        }
    }
    return false;
}

IEditor* FindEditorForPath(const wxString& path)
{
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        if (editor->GetFileName().GetFullPath() == path ||
            (editor->IsRemoteFile() && editor->GetRemotePath() == path)) {
            return editor;
        }
    }
    // The path may be a symbolic link
    return clGetManager()->FindEditor(path);
}

std::string GetRawText(wxStyledTextCtrl* ctrl)
{
    const wxCharBuffer buffer = ctrl->GetTextRaw();
    return std::string(buffer.data(), buffer.length());
}

class LocationData : public wxTreeItemData
{
public:
    explicit LocationData(size_t index)
        : m_index(index)
    {
    }
    size_t GetIndex() const { return m_index; }

private:
    size_t m_index = 0;
};
} // namespace

wxDEFINE_EVENT(wxEVT_PEEK_HEADER_OPEN, wxCommandEvent);
wxDEFINE_EVENT(wxEVT_PEEK_HEADER_CLOSE, wxCommandEvent);

/// The title of the peek view: the file, its folder, and two buttons
class clPeekHeader : public wxWindow
{
public:
    explicit clPeekHeader(wxWindow* parent)
        : wxWindow(parent, wxID_ANY)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetFont(DrawingUtils::GetDefaultGuiFont());
        SetMinSize(wxSize(-1, GetTextExtent("Tp").y + FromDIP(8)));
        Bind(wxEVT_PAINT, &clPeekHeader::OnPaint, this);
        Bind(wxEVT_LEFT_UP, &clPeekHeader::OnLeftUp, this);
        Bind(wxEVT_MOTION, &clPeekHeader::OnMotion, this);
        Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent& event) {
            event.Skip();
            SetHover(Button::None);
        });
    }

    void SetTexts(const wxString& title, const wxString& details, const wxString& position)
    {
        if (title == m_title && details == m_details && position == m_position) {
            return;
        }
        m_title = title;
        m_details = details;
        m_position = position;
        Refresh();
    }

private:
    enum class Button { None, Open, Close };

    Button HitTest(const wxPoint& pt) const
    {
        if (m_closeRect.Contains(pt)) {
            return Button::Close;
        }
        return m_openRect.Contains(pt) ? Button::Open : Button::None;
    }

    void SetHover(Button button)
    {
        if (m_hover != button) {
            m_hover = button;
            SetCursor(button == Button::None ? wxNullCursor : wxCursor(wxCURSOR_HAND));
            Refresh();
        }
    }

    void OnMotion(wxMouseEvent& event)
    {
        event.Skip();
        SetHover(HitTest(event.GetPosition()));
    }

    void OnLeftUp(wxMouseEvent& event)
    {
        event.Skip();
        const Button button = HitTest(event.GetPosition());
        if (button != Button::None) {
            QueueEvent(new wxCommandEvent(button == Button::Open ? wxEVT_PEEK_HEADER_OPEN : wxEVT_PEEK_HEADER_CLOSE));
        }
    }

    void OnPaint(wxPaintEvent& event)
    {
        wxUnusedVar(event);
        wxAutoBufferedPaintDC dc(this);
        const wxRect rect = GetClientRect();
        const wxColour background = clSystemSettings::GetColour(wxSYS_COLOUR_3DFACE);
        const wxColour text = clSystemSettings::GetColour(wxSYS_COLOUR_BTNTEXT);
        const wxColour gray = clSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT);
        const wxColour hover = background.ChangeLightness(DrawingUtils::IsDark(background) ? 130 : 85);
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(background);
        dc.DrawRectangle(rect);

        const int margin = FromDIP(8);
        dc.SetFont(GetFont());

        // The buttons, from the right
        int right = rect.GetRight() + 1;
        auto draw_button = [&](const wxString& label, Button button) {
            const wxSize size = dc.GetTextExtent(label);
            const wxRect button_rect(right - size.x - 2 * margin, 0, size.x + 2 * margin, rect.height);
            if (m_hover == button) {
                dc.SetBrush(hover);
                dc.DrawRectangle(button_rect);
            }
            dc.SetTextForeground(text);
            dc.DrawText(label, button_rect.x + margin, (rect.height - size.y) / 2);
            right = button_rect.x;
            return button_rect;
        };
        m_closeRect = draw_button(wxString::FromUTF8("\xc3\x97"), Button::Close);
        m_openRect = draw_button(_("Open in Tab"), Button::Open);
        right -= margin;

        int x = margin;
        auto draw_text = [&](const wxString& value, const wxColour& colour, const wxFont& font) {
            if (value.empty() || x >= right) {
                return;
            }
            dc.SetFont(font);
            dc.SetTextForeground(colour);
            const wxString shown = wxControl::Ellipsize(value, dc, wxELLIPSIZE_MIDDLE, right - x);
            const wxSize size = dc.GetTextExtent(shown);
            dc.DrawText(shown, x, (rect.height - size.y) / 2);
            x += size.x + margin;
        };
        draw_text(m_title, text, GetFont().Bold());
        draw_text(m_position, text, GetFont());
        draw_text(m_details, gray, GetFont());
    }

    wxString m_title;
    wxString m_details;
    wxString m_position;
    wxRect m_openRect;
    wxRect m_closeRect;
    Button m_hover = Button::None;
};

clPeekView::clPeekView(IEditor* editor, int line, const std::vector<LSP::Location>& locations)
    : m_ctrl(editor->GetCtrl())
    , m_line(line)
    , m_locations(locations)
{
    // A notebook shows its children as pages, so the parent is the first window that is not the notebook
    wxWindow* parent = m_ctrl->GetParent();
    if (parent == clGetManager()->GetMainNotebook()) {
        parent = parent->GetParent();
    }

    // Create it hidden: its place is not known yet
    Hide();
    wxWindow::Create(parent, wxID_ANY, wxDefaultPosition, wxSize(1, 1), wxBORDER_NONE | wxCLIP_SIBLINGS);

    m_panel = new wxPanel(this);
    m_panel->SetSizer(new wxBoxSizer(wxVERTICAL));
    m_header = new clPeekHeader(m_panel);
    m_panel->GetSizer()->Add(m_header, 0, wxEXPAND | wxTOP, FromDIP(2));

    auto body = new wxBoxSizer(wxHORIZONTAL);
    m_panel->GetSizer()->Add(body, 1, wxEXPAND | wxBOTTOM, FromDIP(2));
    m_code = new wxStyledTextCtrl(m_panel, wxID_ANY, wxDefaultPosition, wxSize(1, 1), wxBORDER_NONE);
    body->Add(m_code, 3, wxEXPAND);

    const int rows = m_ctrl->GetClientSize().y / std::max(1, m_ctrl->TextHeight(0));
    m_rows = std::clamp(rows / 2, kMinRows, kMaxRows);

    if (m_locations.size() > 1) {
        m_tree = new clThemedTreeCtrl(
            m_panel, wxID_ANY, wxDefaultPosition, wxSize(1, 1), wxTR_HIDE_ROOT | wxTR_HAS_BUTTONS | wxTR_SINGLE);
        body->Add(m_tree, 1, wxEXPAND | wxLEFT, FromDIP(2));
        CreateTree();
        m_tree->Bind(wxEVT_TREE_SEL_CHANGED, &clPeekView::OnTreeSelection, this);
        m_tree->Bind(wxEVT_TREE_ITEM_ACTIVATED, &clPeekView::OnTreeActivated, this);
    }

    Bind(wxEVT_IDLE, &clPeekView::OnIdle, this);
    Bind(wxEVT_CHAR_HOOK, &clPeekView::OnCharHook, this);
    m_header->Bind(wxEVT_PEEK_HEADER_CLOSE, [this](wxCommandEvent&) { CloseView(); });
    m_header->Bind(wxEVT_PEEK_HEADER_OPEN, [this](wxCommandEvent&) { OpenLocation(); });
    m_code->Bind(wxEVT_STC_MODIFIED, &clPeekView::OnCodeModified, this);
    m_code->Bind(wxEVT_STC_CHARADDED, &clPeekView::OnCharAdded, this);
    m_ctrl->Bind(wxEVT_STC_UPDATEUI, &clPeekView::OnEditorUpdateUI, this);
    m_ctrl->Bind(wxEVT_STC_MODIFIED, &clPeekView::OnEditorModified, this);
    m_ctrl->Bind(wxEVT_CHAR_HOOK, &clPeekView::OnEditorCharHook, this);
    m_ctrl->Bind(wxEVT_DESTROY, &clPeekView::OnEditorDestroyed, this);
    EventNotifier::Get()->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &clPeekView::OnActiveEditorChanged, this);
    EventNotifier::Get()->Bind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clPeekView::OnThemeChanged, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &clPeekView::OnThemeChanged, this);

    wxEvtHandler::AddFilter(this);

    ShowLocation(m_current);
    MakeRoom();
    ScrollIntoView();
    DoUpdate();
    if (m_tree) {
        m_tree->SetFocus();
    } else {
        m_code->SetFocus();
    }
}

clPeekView::~clPeekView()
{
    wxEvtHandler::RemoveFilter(this);
    EventNotifier::Get()->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &clPeekView::OnActiveEditorChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clPeekView::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &clPeekView::OnThemeChanged, this);
    if (m_ctrl) {
        m_ctrl->Unbind(wxEVT_STC_UPDATEUI, &clPeekView::OnEditorUpdateUI, this);
        m_ctrl->Unbind(wxEVT_STC_MODIFIED, &clPeekView::OnEditorModified, this);
        m_ctrl->Unbind(wxEVT_CHAR_HOOK, &clPeekView::OnEditorCharHook, this);
        m_ctrl->Unbind(wxEVT_DESTROY, &clPeekView::OnEditorDestroyed, this);
    }
}

void clPeekView::CloseView()
{
    if (m_closing) {
        return;
    }

    if (m_openingTab) {
        // The first change: it is not in a tab yet
        OpenInTabForEditing();
    }

    m_closing = true;
    if (m_ctrl) {
        const bool has_focus = HasFocusInside(this);
        RemoveRoom();
        if (has_focus) {
            m_ctrl->SetFocus();
        }
    }
    Hide();
    // We may be inside an event of a child window
    CallAfter([this]() { Destroy(); });
}

//
// The place in the editor
//

void clPeekView::OnEditorUpdateUI(wxStyledTextEvent& event)
{
    event.Skip();
    // This event is sent while the editor is painted, so do the work later
    m_dirty = true;
}

void clPeekView::OnEditorModified(wxStyledTextEvent& event)
{
    event.Skip();
    m_dirty = true;

    // A formatter or a reload replaces the text: it removes everything, then adds the new text. Stay on the same line
    const int type = event.GetModificationType();
    if (m_ctrl && (type & wxSTC_MOD_DELETETEXT) && m_ctrl->GetLength() == 0) {
        m_allTextRemoved = true;
        return;
    }
    if (m_ctrl && (type & wxSTC_MOD_INSERTTEXT) && m_allTextRemoved) {
        m_allTextRemoved = false;
        m_line = std::min(m_line, m_ctrl->GetLineCount() - 1);
        return;
    }

    // Stay with the line when lines are added or removed above it
    if ((event.GetModificationType() & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT)) == 0 ||
        event.GetLinesAdded() == 0 || !m_ctrl) {
        return;
    }
    const int line = m_ctrl->LineFromPosition(event.GetPosition());
    const bool is_line_start = m_ctrl->PositionFromLine(line) == event.GetPosition();
    if (line < m_line || (line == m_line && is_line_start && event.GetLinesAdded() > 0)) {
        m_line = std::max(line, m_line + event.GetLinesAdded());
    }
}

void clPeekView::OnEditorDestroyed(wxWindowDestroyEvent& event)
{
    event.Skip();
    if (m_ctrl && event.GetEventObject() == m_ctrl.get()) {
        m_ctrl = nullptr;
        CloseView();
    }
}

void clPeekView::OnIdle(wxIdleEvent& event)
{
    event.Skip();
    if (!m_ctrl || m_closing) {
        return;
    }

    if (m_isShared && !m_shared) {
        // The tab of the file was closed: show the file from the disk
        LoadFile(m_path);
        GoToLocation();
    }

    // The editor was hidden (another tab was selected), or moved to another window
    if (!m_ctrl->IsShownOnScreen() || wxGetTopLevelParent(m_ctrl) != wxGetTopLevelParent(this)) {
        if (IsShown()) {
            Hide();
        }
        m_dirty = true;
        return;
    }

    const wxRect rect{GetParent()->ScreenToClient(m_ctrl->ClientToScreen(wxPoint(0, 0))), m_ctrl->GetClientSize()};
    if (m_dirty || rect.GetPosition() != GetPosition() || rect.width != GetSize().x) {
        m_dirty = false;
        DoUpdate();
    }

    UpdateHeader();
}

void clPeekView::MakeRoom()
{
    if (m_ctrl->AnnotationGetLines(m_line) > 0) {
        // It is there already, or the line has a message of the compiler. The view is then below the message, over the
        // code
        return;
    }
    // Something may have removed it, or moved it to another line
    RemoveRoom();
    m_ctrl->AnnotationSetText(m_line, GetRoomText(m_rows));
    m_ctrl->AnnotationSetStyle(m_line, wxSTC_STYLE_DEFAULT);
}

void clPeekView::RemoveRoom()
{
    const int count = m_ctrl->GetLineCount();
    for (int line = 0; line < count; ++line) {
        if (m_ctrl->AnnotationGetLines(line) > 0 && IsRoomText(m_ctrl->AnnotationGetText(line))) {
            m_ctrl->AnnotationClearLine(line);
        }
    }
}

void clPeekView::ScrollIntoView()
{
    m_ctrl->EnsureVisible(m_line);
    const int row = m_ctrl->VisibleFromDocLine(m_line);
    const int last_row = row + m_ctrl->WrapCount(m_line) + std::max(m_rows, m_ctrl->AnnotationGetLines(m_line));
    const int rows_on_screen = m_ctrl->LinesOnScreen();
    int first_row = std::max(m_ctrl->GetFirstVisibleLine(), last_row - rows_on_screen);
    first_row = std::min(first_row, row);
    if (first_row != m_ctrl->GetFirstVisibleLine()) {
        m_ctrl->SetFirstVisibleLine(first_row);
    }
}

void clPeekView::DoUpdate()
{
    if (m_line >= m_ctrl->GetLineCount()) {
        CloseView();
        return;
    }
    MakeRoom();

    const int row_height = m_ctrl->TextHeight(m_line);
    const int height = m_rows * row_height;
    int rows_before = m_ctrl->WrapCount(m_line);
    if (!IsRoomText(m_ctrl->AnnotationGetText(m_line))) {
        // A message of the compiler
        rows_before += m_ctrl->AnnotationGetLines(m_line);
    }
    // PointFromPosition() of the first position is the first row of the line, also when the line is wrapped
    const int y = m_ctrl->PointFromPosition(m_ctrl->PositionFromLine(m_line)).y + rows_before * row_height;

    const wxPoint origin = GetParent()->ScreenToClient(m_ctrl->ClientToScreen(wxPoint(0, 0)));
    const wxSize editor_size = m_ctrl->GetClientSize();
    const int top = std::clamp(y, 0, editor_size.y);
    const int bottom = std::clamp(y + height, 0, editor_size.y);
    if (!m_ctrl->GetLineVisible(m_line) || bottom - top < 2) {
        // Scrolled away, or inside a fold
        if (IsShown()) {
            if (HasFocusInside(this)) {
                m_ctrl->SetFocus();
            }
            Hide();
        }
        return;
    }

    SetSize(origin.x, origin.y + top, editor_size.x, bottom - top);
    m_panel->SetSize(0, y - top, editor_size.x, height);
    m_panel->Layout();
    if (!IsShown()) {
        Show();
        Raise();
    }
    if (m_goToLocation) {
        // The code has its real size now
        GoToLocation();
    }
}

//
// The code
//

void clPeekView::CreateTree()
{
    m_tree->SetBitmaps(clGetManager()->GetStdIcons()->GetStandardMimeBitmapListPtr());
    // Keep the order of the locations
    m_tree->SetSortFunction(nullptr);
    wxTreeItemId root = m_tree->AddRoot(wxEmptyString);

    wxTreeItemId file_item;
    wxTreeItemId first_item;
    wxString path;
    wxArrayString lines;
    for (size_t i = 0; i < m_locations.size(); ++i) {
        const auto& location = m_locations[i];
        if (!file_item.IsOk() || location.GetPath() != path) {
            path = location.GetPath();
            const auto count = std::ranges::count_if(
                m_locations, [&path](const LSP::Location& other) { return other.GetPath() == path; });
            const wxString name = path.AfterLast('/').AfterLast('\\');
            const int image = clGetManager()->GetStdIcons()->GetMimeImageId(name);
            file_item = m_tree->AppendItem(
                root, wxString::Format("%s (%d)", name, static_cast<int>(count)), image, image, new LocationData(i));

            wxString content;
            if (IEditor* editor = FindEditorForPath(path)) {
                content = editor->GetEditorText();
            } else if (wxFileName::FileExists(path)) {
                FileUtils::ReadFileContent(path, content);
            }
            lines = ::wxStringTokenize(content, "\n", wxTOKEN_RET_EMPTY_ALL);
        }

        const size_t line = location.GetRange().GetStart().GetLine();
        wxString text = line < lines.size() ? lines[line] : wxString();
        text.Trim().Trim(false);
        text.Replace("\t", " ");
        wxTreeItemId item = m_tree->AppendItem(
            file_item, wxString::Format("%d: %s", static_cast<int>(line) + 1, text), -1, -1, new LocationData(i));
        if (!first_item.IsOk()) {
            first_item = item;
        }
    }
    m_tree->ExpandAll();
    m_tree->SelectItem(first_item);
}

void clPeekView::OnTreeSelection(wxTreeEvent& event)
{
    event.Skip();
    auto data = event.GetItem().IsOk() ? dynamic_cast<LocationData*>(m_tree->GetItemData(event.GetItem())) : nullptr;
    if (data && data->GetIndex() != m_current && !m_closing) {
        ShowLocation(data->GetIndex());
    }
}

void clPeekView::OnTreeActivated(wxTreeEvent& event)
{
    wxUnusedVar(event);
    OpenLocation();
}

void clPeekView::ShowLocation(size_t index)
{
    if (m_openingTab) {
        OpenInTabForEditing();
    }
    m_current = index;
    if (m_locations[index].GetPath() != m_path) {
        LoadFile(m_locations[index].GetPath());
    }
    GoToLocation();
    UpdateHeader();
}

void clPeekView::LoadFile(const wxString& path)
{
    m_loading = true;
    m_path = path;
    m_shared = nullptr;
    m_isShared = false;
    m_originalText.clear();

    // Start with a new document. Apply() sets the lexer and its words: they belong to the document, and they must not
    // replace the ones of the tab
    m_code->SetDocPointer(nullptr);
    m_code->SetCodePage(wxSTC_CP_UTF8);
    ApplyStyles(path);

    if (IEditor* editor = FindEditorForPath(path)) {
        m_code->SetDocPointer(editor->GetCtrl()->GetDocPointer());
        m_shared = editor->GetCtrl();
        m_isShared = true;
    } else {
        wxString content;
        const bool ok = wxFileName::FileExists(path) && FileUtils::ReadFileContent(path, content);
        m_code->SetText(ok ? content : wxString::Format(_("Could not read the file %s"), path));
        m_code->EmptyUndoBuffer();
        m_code->SetSavePoint();
        m_code->SetReadOnly(!ok || !wxFileName::IsFileWritable(path));
        m_code->Colourise(0, wxSTC_INVALID_POSITION);
        m_originalText = GetRawText(m_code);
    }

    // The width of the line numbers
    m_code->SetMarginWidth(
        0, m_code->TextWidth(wxSTC_STYLE_LINENUMBER, wxString::Format("%d ", m_code->GetLineCount())));
    m_loading = false;
}

void clPeekView::ApplyStyles(const wxString& path)
{
    auto lexer = ColoursAndFontsManager::Get().GetLexerForFile(path);
    // Same theme as the editor: a language can have its own theme
    lexer = ColoursAndFontsManager::Get().GetLexer(lexer ? lexer->GetName() : wxString("text"));
    if (lexer) {
        lexer->Apply(m_code, true);
    }

    // A document has the markers, the indicators and the annotations of its tab. Without a margin a marker colours the
    // whole line, so hide them all
    for (int marker = 0; marker <= wxSTC_MARKER_MAX; ++marker) {
        m_code->MarkerDefine(marker, wxSTC_MARK_EMPTY);
    }
    for (int indicator = 0; indicator <= wxSTC_INDIC_MAX; ++indicator) {
        m_code->IndicatorSetStyle(indicator, wxSTC_INDIC_HIDDEN);
    }
    m_code->AnnotationSetVisible(wxSTC_ANNOTATION_HIDDEN);
    m_code->EOLAnnotationSetVisible(wxSTC_EOLANNOTATION_HIDDEN);
    for (int margin = 0; margin < m_code->GetMarginCount(); ++margin) {
        m_code->SetMarginWidth(margin, 0);
        m_code->SetMarginMask(margin, 0);
    }
    m_code->SetMarginType(0, wxSTC_MARGIN_NUMBER);
    m_code->SetMarginLeft(FromDIP(4));

    // The line of the definition stays visible, also when the list has the focus
    const wxColour background = m_code->StyleGetBackground(wxSTC_STYLE_DEFAULT);
    m_code->SetCaretLineVisible(true);
    m_code->SetCaretLineVisibleAlways(true);
    m_code->SetCaretLineBackground(background.ChangeLightness(DrawingUtils::IsDark(background) ? 115 : 93));

    if (m_ctrl) {
        m_code->SetZoom(m_ctrl->GetZoom());
    }
    m_code->SetScrollWidthTracking(true);
    m_code->SetScrollWidth(1);
    m_code->SetMultipleSelection(false);
    m_code->UsePopUp(wxSTC_POPUP_NEVER);

    // The border
    const wxColour border = clSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT);
    SetBackgroundColour(border);
    m_panel->SetBackgroundColour(border);
}

void clPeekView::GoToLocation()
{
    // The size is not known before the view is shown
    m_goToLocation = !IsShown();

    const auto& range = m_locations[m_current].GetRange();
    const int pos = clSTCHelper::PositionFromLSP(m_code, range.GetStart());
    const int line = m_code->LineFromPosition(pos);
    m_code->EnsureVisible(line);
    m_code->SetEmptySelection(pos);
    m_code->SetXOffset(0);
    const int rows_above = m_tree ? std::max(0, m_code->LinesOnScreen() / 2) : kRowsAboveDefinition;
    m_code->SetFirstVisibleLine(std::max(0, m_code->VisibleFromDocLine(line) - rows_above));
    m_code->EnsureCaretVisible();
}

void clPeekView::UpdateHeader()
{
    wxString title = m_path.AfterLast('/').AfterLast('\\');
    if (m_code->GetModify()) {
        title << " *";
    }
    wxString position;
    if (m_locations.size() > 1) {
        position =
            wxString::Format(_("%d of %d"), static_cast<int>(m_current) + 1, static_cast<int>(m_locations.size()));
    }
    wxString details = m_path.Left(m_path.length() - m_path.AfterLast('/').AfterLast('\\').length());
    if (m_code->GetReadOnly()) {
        details << " " << _("(read only)");
    }
    m_header->SetTexts(title, details, position);
}

IEditor* clPeekView::GetPeekedEditor() const { return m_isShared && m_shared ? FindEditorForPath(m_path) : nullptr; }

void clPeekView::OnCodeModified(wxStyledTextEvent& event)
{
    event.Skip();
    if (m_loading || m_isShared || m_openingTab ||
        (event.GetModificationType() & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT)) == 0) {
        return;
    }
    // Do not replace the document while it is changing
    m_openingTab = true;
    CallAfter([this]() {
        if (m_openingTab && !m_closing) {
            OpenInTabForEditing();
        }
    });
}

void clPeekView::OpenInTabForEditing()
{
    m_openingTab = false;
    const std::string text = GetRawText(m_code);
    const int pos = m_code->GetCurrentPos();
    const int first_row = m_code->GetFirstVisibleLine();
    const bool has_focus = HasFocusInside(m_code);

    IEditor* editor = clGetManager()->OpenFile(m_path, wxEmptyString, wxNOT_FOUND, OF_Background);
    if (editor == nullptr) {
        clGetManager()->SetStatusMessage(wxString::Format(_("Could not open the file %s"), m_path), 5);
        LoadFile(m_path);
        GoToLocation();
        return;
    }

    // Move the change to the tab. When the file was changed on the disk meanwhile, keep the file as it is
    wxStyledTextCtrl* ctrl = editor->GetCtrl();
    const std::string editor_text = GetRawText(ctrl);
    if (editor_text == m_originalText && !ctrl->GetReadOnly()) {
        const auto [text_iter, editor_iter] =
            std::mismatch(text.begin(), text.end(), editor_text.begin(), editor_text.end());
        const size_t prefix = text_iter - text.begin();
        size_t suffix = 0;
        const size_t max_suffix = std::min(text.size(), editor_text.size()) - prefix;
        while (suffix < max_suffix && text[text.size() - 1 - suffix] == editor_text[editor_text.size() - 1 - suffix]) {
            ++suffix;
        }
        ctrl->SetTargetStart(static_cast<int>(prefix));
        ctrl->SetTargetEnd(static_cast<int>(editor_text.size() - suffix));
        ctrl->ReplaceTargetRaw(text.data() + prefix, static_cast<int>(text.size() - suffix - prefix));
    } else {
        clGetManager()->SetStatusMessage(_("The file was changed on the disk. Your last change was not applied"), 5);
    }

    LoadFile(m_path);
    m_code->SetEmptySelection(std::min(pos, m_code->GetLength()));
    m_code->SetFirstVisibleLine(first_row);
    if (has_focus) {
        m_code->SetFocus();
    }
}

void clPeekView::OnCharAdded(wxStyledTextEvent& event)
{
    event.Skip();
    if (event.GetKey() != '\n') {
        return;
    }

    // Keep the indentation of the line above, and add one level after a "{"
    const int line = m_code->GetCurrentLine();
    if (line == 0) {
        return;
    }
    int indentation = m_code->GetLineIndentation(line - 1);
    if (m_code->GetLine(line - 1).Trim().EndsWith("{")) {
        indentation += m_code->GetIndent() > 0 ? m_code->GetIndent() : m_code->GetTabWidth();
    }
    m_code->SetLineIndentation(line, indentation);
    m_code->GotoPos(m_code->GetLineIndentPosition(line));
}

void clPeekView::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    if (m_closing || m_isShared || m_openingTab || FindEditorForPath(m_path) == nullptr) {
        return;
    }
    // The user opened the file in a tab: show the document of the tab
    LoadFile(m_path);
    GoToLocation();
}

void clPeekView::OnThemeChanged(wxEvent& event)
{
    event.Skip();
    if (m_closing) {
        return;
    }
    if (m_openingTab) {
        OpenInTabForEditing();
    }
    LoadFile(m_path);
    GoToLocation();
    m_header->Refresh();
    m_dirty = true;
}

//
// Commands
//

void clPeekView::OpenLocation()
{
    if (m_openingTab) {
        OpenInTabForEditing();
    }

    // The caret, because the user may have moved in the file
    const int pos = m_code->GetCurrentPos();
    const int line = m_code->LineFromPosition(pos);
    const LSP::Position position{line, m_code->CountCodeUnits(m_code->PositionFromLine(line), pos)};
    const LSP::Location location{m_path, LSP::Range{position, position}};
    CloseView();
    LSP::Manager::GetInstance().OpenLocation(location);
}

void clPeekView::Save()
{
    if (m_openingTab) {
        OpenInTabForEditing();
    }
    IEditor* editor = GetPeekedEditor();
    if (editor && editor->IsEditorModified()) {
        editor->Save();
    }
}

void clPeekView::UndoOrRedo(int command_id)
{
    if (m_openingTab) {
        OpenInTabForEditing();
    }
    IEditor* editor = GetPeekedEditor();
    if (editor == nullptr) {
        return;
    }

    // The tab has its own list of commands to undo, so it must do it. Undo moves the caret of the tab: put it back
    wxStyledTextCtrl* ctrl = editor->GetCtrl();
    const int first_row = ctrl->GetFirstVisibleLine();
    const int caret = ctrl->GetCurrentPos();
    wxCommandEvent event(wxEVT_MENU, command_id);
    editor->OnMenuCommand(event);
    ctrl->SetEmptySelection(std::min(caret, ctrl->GetLength()));
    ctrl->SetFirstVisibleLine(first_row);
    m_code->EnsureCaretVisible();
}

bool clPeekView::HandleCommand(int command_id)
{
    if (RunCommand(command_id)) {
        return true;
    }

    MenuItemDataMap_t commands;
    clKeyboardManager::Get()->GetAllAccelerators(commands);
    const bool is_blocked = std::ranges::any_of(commands, [command_id](const auto& entry) {
        return IsActiveEditorCommand(entry.second) && wxXmlResource::GetXRCID(entry.first) == command_id;
    });
    if (is_blocked) {
        clGetManager()->SetStatusMessage(_("Not available in the peek view"), 5);
    }
    return is_blocked;
}

int clPeekView::FilterEvent(wxEvent& event)
{
    // The commands of the menu, of the toolbar and of the two-step shortcuts
    if (event.GetEventType() == wxEVT_MENU && !m_closing && HasFocusInside(this) && HandleCommand(event.GetId())) {
        return Event_Processed;
    }
    return Event_Skip;
}

bool clPeekView::RunCommand(int command_id)
{
    if (command_id == wxID_UNDO || command_id == wxID_REDO) {
        UndoOrRedo(command_id);
    } else if (command_id == XRCID("save_file")) {
        Save();
    } else if (command_id == XRCID("goto_definition")) {
        OpenLocation();
    } else if (command_id == wxID_CUT) {
        m_code->Cut();
    } else if (command_id == wxID_COPY) {
        m_code->Copy();
    } else if (command_id == wxID_PASTE) {
        m_code->Paste();
    } else if (command_id == wxID_SELECTALL) {
        m_code->SelectAll();
    } else if (command_id == wxID_DUPLICATE) {
        m_code->SelectionDuplicate();
    } else if (command_id == XRCID("delete_line")) {
        m_code->LineDelete();
    } else if (command_id == XRCID("delete_line_end")) {
        m_code->DelLineRight();
    } else if (command_id == XRCID("delete_line_start")) {
        m_code->DelLineLeft();
    } else if (command_id == XRCID("copy_line")) {
        m_code->LineCopy();
    } else if (command_id == XRCID("cut_line")) {
        m_code->LineCut();
    } else if (command_id == XRCID("transpose_lines")) {
        m_code->LineTranspose();
    } else if (command_id == XRCID("move_line_up")) {
        m_code->MoveSelectedLinesUp();
    } else if (command_id == XRCID("move_line_down")) {
        m_code->MoveSelectedLinesDown();
    } else if (command_id == XRCID("to_upper")) {
        m_code->UpperCase();
    } else if (command_id == XRCID("to_lower")) {
        m_code->LowerCase();
    } else {
        return false;
    }
    return true;
}

void clPeekView::OnCharHook(wxKeyEvent& event)
{
    if (m_closing || clKeyboardManager::Get()->IsWaitingForSecondStep()) {
        event.Skip();
        return;
    }

    if (event.GetKeyCode() == WXK_ESCAPE && !event.HasAnyModifiers()) {
        CloseView();
        return;
    }

    // Find out what the key does before the menu gets it: the menu ignores a command that is disabled for the active
    // editor (for example "Save", when only the file in the view was changed)
    const bool is_function_key = event.GetKeyCode() >= WXK_F1 && event.GetKeyCode() <= WXK_F24;
    if (!event.HasModifiers() && !event.AltDown() && !is_function_key) {
        event.Skip();
        return;
    }

    MenuItemDataMap_t commands;
    clKeyboardManager::Get()->GetAllAccelerators(commands);
    for (const auto& [name, command] : commands) {
        const auto shortcuts = command.GetShortcuts();
        if (std::ranges::any_of(shortcuts, [&event](const auto& shortcut) { return shortcut.IsPressed(event); }) &&
            HandleCommand(wxXmlResource::GetXRCID(name))) {
            return;
        }
    }
    event.Skip();
}

void clPeekView::OnEditorCharHook(wxKeyEvent& event)
{
    if (event.GetKeyCode() == WXK_ESCAPE && !event.HasAnyModifiers() && IsShown() && m_ctrl &&
        !clKeyboardManager::Get()->IsWaitingForSecondStep() && m_ctrl->GetSelections() == 1 &&
        !m_ctrl->CallTipActive() && !m_ctrl->AutoCompActive() && !wxCodeCompletionBoxManager::Get().IsShown()) {
        CloseView();
        return;
    }
    event.Skip();
}
