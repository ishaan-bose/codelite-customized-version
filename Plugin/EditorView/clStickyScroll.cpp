#include "clStickyScroll.hpp"

#include "StickyScopes.hpp"
#include "clPeekView.hpp"
#include "clSystemSettings.h"
#include "drawingutils.h"

#include <algorithm>
#include <cstdlib>
#include <wx/dcbuffer.h>
#include <wx/settings.h>

namespace
{
constexpr int kMaxLines = 5;
// How far to look for the first line of a declaration that is written on more than one line
constexpr int kMaxDeclarationLines = 20;

wxString GetTrimmedLine(wxStyledTextCtrl* ctrl, int line)
{
    wxString text = ctrl->GetLine(line);
    text.Trim().Trim(false);
    return text;
}

/// Parentheses in strings do not count
int CountUnopenedParentheses(const wxString& text)
{
    int count = 0;
    wxUniChar quote = 0;
    bool escaped = false;
    for (const auto& ch : text) {
        if (escaped) {
            escaped = false;
        } else if (quote != 0) {
            escaped = (ch == '\\');
            if (ch == quote) {
                quote = 0;
            }
        } else if (ch == '"' || ch == '\'') {
            quote = ch;
        } else if (ch == ')') {
            ++count;
        } else if (ch == '(') {
            --count;
        }
    }
    return count;
}

/// Some folds are not blocks of code: comments and #if
bool IsCodeBlock(wxStyledTextCtrl* ctrl, const wxString& text)
{
    if (ctrl->GetLexer() != wxSTC_LEX_CPP) {
        return !text.empty();
    }
    return !text.empty() && !text.StartsWith("//") && !text.StartsWith("/*") && !text.StartsWith("#");
}

/// The fold starts at the line of the "{". Find the line where the declaration starts:
///     void foo(int a,
///              int b)
///     {
int FindDeclarationLine(wxStyledTextCtrl* ctrl, int fold_line)
{
    int line = fold_line;
    wxString text = GetTrimmedLine(ctrl, line);
    if (text.StartsWith("{")) {
        int previous = line - 1;
        while (previous >= 0 && GetTrimmedLine(ctrl, previous).empty()) {
            --previous;
        }
        if (previous < 0) {
            return fold_line;
        }
        const wxString previous_text = GetTrimmedLine(ctrl, previous);
        if (previous_text.EndsWith(";") || previous_text.EndsWith("}") || previous_text.EndsWith("{") ||
            !IsCodeBlock(ctrl, previous_text)) {
            // A block without a declaration
            return fold_line;
        }
        line = previous;
        text = previous_text;
    }

    int parentheses = CountUnopenedParentheses(text);
    for (int i = 0; i < kMaxDeclarationLines && line > 0; ++i) {
        // Constructor initialisers are part of the declaration
        const bool is_initialiser = text.StartsWith(",") || (text.StartsWith(":") && !text.StartsWith("::"));
        if (parentheses <= 0 && !is_initialiser) {
            return line;
        }
        --line;
        text = GetTrimmedLine(ctrl, line);
        parentheses += CountUnopenedParentheses(text);
    }
    return parentheses <= 0 ? line : fold_line;
}

struct EditorDocument {
    wxStyledTextCtrl* ctrl = nullptr;
    int first_row = 0;

    int LineAtRow(int row) const { return ctrl->DocLineFromVisible(first_row + row); }

    std::vector<int> GetScopes(int line) const
    {
        std::vector<int> lines;
        for (int parent = ctrl->GetFoldParent(line); parent != wxNOT_FOUND; parent = ctrl->GetFoldParent(parent)) {
            const wxString text = GetTrimmedLine(ctrl, parent);
            if (!IsCodeBlock(ctrl, text)) {
                continue;
            }
            const int declaration = FindDeclarationLine(ctrl, parent);
            if (lines.empty() || lines.back() != declaration) {
                lines.push_back(declaration);
            }
        }
        std::reverse(lines.begin(), lines.end());
        return lines;
    }
};
} // namespace

clStickyScroll::clStickyScroll(wxWindow* parent, wxStyledTextCtrl* ctrl)
    : m_ctrl(ctrl)
{
    // Create it hidden: there is nothing to show yet
    Hide();
    wxWindow::Create(parent, wxID_ANY, wxDefaultPosition, wxSize(1, 1), wxBORDER_NONE | wxCLIP_SIBLINGS);
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetCursor(wxCURSOR_HAND);

    Bind(wxEVT_PAINT, &clStickyScroll::OnPaint, this);
    Bind(wxEVT_IDLE, &clStickyScroll::OnIdle, this);
    Bind(wxEVT_LEFT_UP, &clStickyScroll::OnLeftUp, this);
    Bind(wxEVT_MOUSEWHEEL, &clStickyScroll::OnMouseWheel, this);
    ctrl->Bind(wxEVT_STC_UPDATEUI, &clStickyScroll::OnEditorUpdateUI, this);
    ctrl->Bind(wxEVT_STC_MODIFIED, &clStickyScroll::OnEditorModified, this);
    ctrl->Bind(wxEVT_STC_ZOOM, &clStickyScroll::OnEditorZoom, this);
    ctrl->Bind(wxEVT_DESTROY, &clStickyScroll::OnEditorDestroyed, this);
}

clStickyScroll::~clStickyScroll()
{
    if (m_ctrl) {
        m_ctrl->Unbind(wxEVT_STC_UPDATEUI, &clStickyScroll::OnEditorUpdateUI, this);
        m_ctrl->Unbind(wxEVT_STC_MODIFIED, &clStickyScroll::OnEditorModified, this);
        m_ctrl->Unbind(wxEVT_STC_ZOOM, &clStickyScroll::OnEditorZoom, this);
        m_ctrl->Unbind(wxEVT_DESTROY, &clStickyScroll::OnEditorDestroyed, this);
    }
}

void clStickyScroll::SetEnabled(bool enabled)
{
    m_enabled = enabled;
    m_dirty = true;
    if (!m_enabled) {
        Hide();
    }
}

void clStickyScroll::UpdateStyles()
{
    m_dirty = true;
    Refresh();
}

void clStickyScroll::OnEditorUpdateUI(wxStyledTextEvent& event)
{
    event.Skip();
    // This event is sent while the editor is painted, so do the work later
    m_dirty = true;
}

void clStickyScroll::OnEditorModified(wxStyledTextEvent& event)
{
    event.Skip();
    m_dirty = true;
}

void clStickyScroll::OnEditorZoom(wxStyledTextEvent& event)
{
    event.Skip();
    // The lines have another height now
    m_dirty = true;
}

int clStickyScroll::GetPeekViewTop() const
{
    for (const wxWindow* sibling : GetParent()->GetChildren()) {
        if (sibling->IsShown() && dynamic_cast<const clPeekView*>(sibling) &&
            sibling->GetRect().Intersects(m_editorRect)) {
            return sibling->GetRect().y - m_editorRect.y;
        }
    }
    return wxNOT_FOUND;
}

void clStickyScroll::OnEditorDestroyed(wxWindowDestroyEvent& event)
{
    event.Skip();
    if (m_ctrl && event.GetEventObject() == m_ctrl.get()) {
        m_ctrl = nullptr;
        Hide();
        CallAfter([this]() { Destroy(); });
    }
}

void clStickyScroll::OnIdle(wxIdleEvent& event)
{
    event.Skip();
    if (!m_ctrl || !m_enabled) {
        return;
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
    if (rect != m_editorRect) {
        m_editorRect = rect;
        m_dirty = true;
    }

    const int peek_top = GetPeekViewTop();
    if (peek_top != m_peekTop) {
        m_peekTop = peek_top;
        m_dirty = true;
    }

    if (m_dirty) {
        m_dirty = false;
        DoUpdate();
    }
}

std::vector<int> clStickyScroll::FindLines() const
{
    const int first_row = m_ctrl->GetFirstVisibleLine();
    if (first_row == 0) {
        return {};
    }

    int max_rows = std::min(kMaxLines, m_ctrl->LinesOnScreen() / 3);
    // Never hide the caret
    const int caret_row = m_ctrl->VisibleFromDocLine(m_ctrl->GetCurrentLine());
    if (caret_row >= first_row) {
        max_rows = std::min(max_rows, caret_row - first_row);
    }
    if (m_peekTop != wxNOT_FOUND) {
        // Do not cover the peek view
        max_rows = std::min(max_rows, (m_peekTop - 1) / std::max(1, m_ctrl->TextHeight(0)));
    }
    if (max_rows <= 0) {
        return {};
    }
    return StickyScopes::Find(EditorDocument{m_ctrl, first_row}, max_rows);
}

void clStickyScroll::DoUpdate()
{
    m_lines = FindLines();
    if (m_lines.empty()) {
        Hide();
        return;
    }

    // One more pixel for the line at the bottom
    const int height = static_cast<int>(m_lines.size()) * m_ctrl->TextHeight(0) + 1;
    SetSize(m_editorRect.x, m_editorRect.y, m_editorRect.width, height);
    if (!IsShown()) {
        DrawingUtils::DrawOver(GetParent(), m_ctrl);
        Show();
        Raise();
    }
    Refresh();
}

int clStickyScroll::GetMarginsWidth() const
{
    int width = m_ctrl->GetMarginLeft();
    for (int i = 0; i < m_ctrl->GetMarginCount(); ++i) {
        width += m_ctrl->GetMarginWidth(i);
    }
    return width;
}

void clStickyScroll::DrawLine(wxDC& dc, int line, int y, int height)
{
    const int start = m_ctrl->PositionFromLine(line);
    const int end = m_ctrl->GetLineEndPosition(line);
    const int margins = GetMarginsWidth();
    const int row_y = m_ctrl->PointFromPosition(start).y;

    auto select_style = [this, &dc](int style) {
        wxFont font = m_ctrl->StyleGetFont(style);
        font.SetFractionalPointSize(std::max(2.0, m_ctrl->StyleGetSizeFractional(style) / 100.0 + m_ctrl->GetZoom()));
        dc.SetFont(font);
        // The editor can draw this font narrower (on Windows with a scaled screen): the words would be drawn over each
        // other. Make the font as wide as the one of the editor
        const wxString sample('0', 40);
        const int wanted = m_ctrl->TextWidth(style, sample);
        const int width = dc.GetTextExtent(sample).x;
        if (wanted > 0 && width > 0 && wanted != width) {
            font.SetFractionalPointSize(font.GetFractionalPointSize() * wanted / width);
            dc.SetFont(font);
        }
        dc.SetTextForeground(m_ctrl->StyleGetForeground(style));
    };

    {
        wxDCClipper clip(dc, margins, y, std::max(1, m_editorRect.width - margins), height);
        int run_start = start;
        while (run_start < end) {
            const int style = m_ctrl->GetStyleAt(run_start);
            int run_end = run_start;
            while (run_end < end && m_ctrl->GetStyleAt(run_end) == style) {
                run_end = m_ctrl->PositionAfter(run_end);
            }

            wxString text = m_ctrl->GetTextRange(run_start, run_end);
            const size_t blanks = text.length() - wxString(text).Trim(false).length();
            // Ask the editor for the position: it knows the width of the tabs and the horizontal scroll
            const wxPoint pt = m_ctrl->PointFromPosition(run_start + static_cast<int>(blanks));
            if (pt.y != row_y) {
                // The line is wrapped, show only its first part
                break;
            }
            text.Trim(false);
            text.Replace("\t", " ");
            if (!text.empty()) {
                select_style(style);
                const int text_y = y + (height - dc.GetCharHeight()) / 2;
                const wxPoint after = m_ctrl->PointFromPosition(run_end);
                if (after.y == row_y && std::abs(dc.GetTextExtent(text).x - (after.x - pt.x)) > 1) {
                    // The editor draws this text with another width than we would (Windows): the words would be drawn
                    // over each other, or with holes between them. Put each letter where the editor has it
                    for (int pos = run_start + static_cast<int>(blanks); pos < run_end;
                         pos = m_ctrl->PositionAfter(pos)) {
                        const wxString letter = m_ctrl->GetTextRange(pos, m_ctrl->PositionAfter(pos));
                        if (letter != " " && letter != "\t") {
                            dc.DrawText(letter, m_ctrl->PointFromPosition(pos).x, text_y);
                        }
                    }
                } else {
                    dc.DrawText(text, pt.x, text_y);
                }
            }
            run_start = run_end;
        }
    }

    // The line number
    if (m_ctrl->GetMarginWidth(1) > 0) {
        select_style(wxSTC_STYLE_LINENUMBER);
        const wxString number = wxString::Format("%d", line + 1);
        const int right = m_ctrl->GetMarginWidth(0) + m_ctrl->GetMarginWidth(1) - dc.GetTextExtent("0").x / 2;
        dc.DrawText(number, right - dc.GetTextExtent(number).x, y + (height - dc.GetCharHeight()) / 2);
    }
}

void clStickyScroll::OnPaint(wxPaintEvent& event)
{
    wxUnusedVar(event);
    wxAutoBufferedPaintDC dc(this);
    const wxRect rect = GetClientRect();
    const wxColour background =
        m_ctrl ? m_ctrl->StyleGetBackground(wxSTC_STYLE_DEFAULT) : clSystemSettings::GetColour(wxSYS_COLOUR_WINDOW);
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(background);
    dc.DrawRectangle(rect);
    if (!m_ctrl) {
        return;
    }

    dc.SetBackgroundMode(wxBRUSHSTYLE_TRANSPARENT);
    const int height = m_ctrl->TextHeight(0);
    int y = 0;
    for (int line : m_lines) {
        if (line < m_ctrl->GetLineCount()) {
            DrawLine(dc, line, y, height);
        }
        y += height;
    }

    dc.SetPen(background.ChangeLightness(DrawingUtils::IsDark(background) ? 150 : 75));
    dc.DrawLine(0, rect.GetBottom(), rect.GetRight() + 1, rect.GetBottom());
}

void clStickyScroll::OnLeftUp(wxMouseEvent& event)
{
    if (!m_ctrl) {
        return;
    }
    const size_t row = std::max(0, event.GetY() / std::max(1, m_ctrl->TextHeight(0)));
    if (row >= m_lines.size()) {
        return;
    }

    const int line = m_lines[row];
    m_ctrl->EnsureVisible(line);
    m_ctrl->GotoPos(m_ctrl->GetLineIndentPosition(line));
    // Leave room for the blocks that contain this one
    m_ctrl->SetFirstVisibleLine(std::max(0, m_ctrl->VisibleFromDocLine(line) - static_cast<int>(row)));
    m_ctrl->SetFocus();
}

void clStickyScroll::OnMouseWheel(wxMouseEvent& event)
{
    if (m_ctrl) {
        wxMouseEvent wheel(event);
        wheel.SetEventObject(m_ctrl);
        m_ctrl->GetEventHandler()->ProcessEvent(wheel);
    }
}
