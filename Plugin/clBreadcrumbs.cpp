#include "clBreadcrumbs.hpp"

#include "Theme/clTheme.hpp"
#include "drawingutils.h"

#include <algorithm>
#include <wx/dcbuffer.h>

wxDEFINE_EVENT(wxEVT_BREADCRUMB_CLICKED, wxCommandEvent);

namespace
{
const wxString kSeparator = L"\u203A";
} // namespace

clBreadcrumbs::clBreadcrumbs(wxWindow* parent)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
    Bind(wxEVT_PAINT, &clBreadcrumbs::OnPaint, this);
    Bind(wxEVT_MOTION, &clBreadcrumbs::OnMotion, this);
    Bind(wxEVT_LEAVE_WINDOW, &clBreadcrumbs::OnLeave, this);
    Bind(wxEVT_LEFT_UP, &clBreadcrumbs::OnLeftUp, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        Refresh();
    });
}

wxSize clBreadcrumbs::DoGetBestClientSize() const
{
    return {clTheme::Scale(100), std::max(GetCharHeight(), clTheme::Get(clThemeSize::kIcon)) + clTheme::Scale(6)};
}

void clBreadcrumbs::SetParts(const std::vector<Part>& parts)
{
    m_parts = parts;
    m_rects.clear();
    Refresh();
}

void clBreadcrumbs::SetMessage(const wxString& message)
{
    if (m_message != message) {
        m_message = message;
        Refresh();
    }
}

void clBreadcrumbs::OnPaint(wxPaintEvent& event)
{
    wxUnusedVar(event);
    wxAutoBufferedPaintDC dc(this);
    const wxRect rect = GetClientRect();
    const int padding = clTheme::Get(clThemeSize::kGap);
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(clTheme::Get(clThemeColour::kEditorBg));
    dc.DrawRectangle(rect);
    dc.SetFont(GetFont());

    const int text_y = (rect.GetHeight() - dc.GetCharHeight()) / 2;
    const int separator_width = dc.GetTextExtent(kSeparator).GetWidth();

    // The width of each part. The last parts are the important ones: remove the first ones when there is no space
    std::vector<int> widths;
    int total = 2 * padding;
    for (const Part& part : m_parts) {
        int width = dc.GetTextExtent(part.text).GetWidth() + 2 * padding;
        if (part.bitmap.IsOk()) {
            width += part.bitmap.GetLogicalWidth() + padding;
        }
        widths.push_back(width);
        total += width + separator_width;
    }
    size_t first = 0;
    while (first + 1 < m_parts.size() && total > rect.GetWidth()) {
        total -= widths[first] + separator_width;
        ++first;
    }

    if (!m_parts.empty() && total > rect.GetWidth()) {
        // Even the last part alone does not fit: its text is made shorter
        const int smallest = widths.back() - dc.GetTextExtent(m_parts.back().text).GetWidth();
        widths.back() = std::max(smallest, widths.back() - (total - rect.GetWidth()));
    }

    m_rects.assign(m_parts.size(), wxRect());
    int x = padding;
    for (size_t i = first; i < m_parts.size(); ++i) {
        const Part& part = m_parts[i];
        if (i > first) {
            dc.SetTextForeground(clTheme::Get(clThemeColour::kDimText));
            dc.DrawText(kSeparator, x, text_y);
            x += separator_width;
        }
        const wxRect part_rect(x, 0, widths[i], rect.GetHeight());
        m_rects[i] = part_rect;
        const bool hovered = static_cast<int>(i) == m_hovered;
        if (hovered) {
            dc.SetBrush(clTheme::Get(clThemeColour::kHoverBg));
            dc.DrawRoundedRectangle(part_rect.Deflate(0, 1), clTheme::Get(clThemeSize::kRadius));
        }
        x += padding;
        if (part.bitmap.IsOk()) {
            const wxSize size = part.bitmap.GetLogicalSize();
            dc.DrawBitmap(part.bitmap, x, (rect.GetHeight() - size.GetHeight()) / 2, true);
            x += size.GetWidth() + padding;
        }
        dc.SetTextForeground(clTheme::Get(hovered ? clThemeColour::kText : clThemeColour::kDimText));
        wxString text;
        DrawingUtils::TruncateText(part.text, part_rect.GetRight() + 1 - padding - x, dc, text);
        dc.DrawText(text, x, text_y);
        x = part_rect.GetRight() + 1;
    }

    const int message_space = rect.GetWidth() - x - 4 * padding;
    if (!m_message.empty() && message_space > clTheme::Scale(40)) {
        const wxString text = wxControl::Ellipsize(m_message, dc, wxELLIPSIZE_END, message_space);
        dc.SetTextForeground(clTheme::Get(clThemeColour::kDimText));
        dc.DrawText(text, rect.GetWidth() - dc.GetTextExtent(text).GetWidth() - 2 * padding, text_y);
    }
}

int clBreadcrumbs::HitTest(const wxPoint& point) const
{
    for (size_t i = 0; i < m_rects.size(); ++i) {
        if (m_rects[i].Contains(point)) {
            return static_cast<int>(i);
        }
    }
    return wxNOT_FOUND;
}

void clBreadcrumbs::SetHovered(int index)
{
    if (m_hovered != index) {
        m_hovered = index;
        SetCursor(index == wxNOT_FOUND ? wxNullCursor : wxCursor(wxCURSOR_HAND));
        const wxString tip = index == wxNOT_FOUND ? m_message : m_parts[index].tooltip;
        if (tip.empty()) {
            UnsetToolTip();
        } else {
            SetToolTip(tip);
        }
        Refresh();
    }
}

void clBreadcrumbs::OnMotion(wxMouseEvent& event)
{
    event.Skip();
    SetHovered(HitTest(event.GetPosition()));
}

void clBreadcrumbs::OnLeave(wxMouseEvent& event)
{
    event.Skip();
    SetHovered(wxNOT_FOUND);
}

void clBreadcrumbs::OnLeftUp(wxMouseEvent& event)
{
    event.Skip();
    const int index = HitTest(event.GetPosition());
    if (index != wxNOT_FOUND) {
        wxCommandEvent click_event(wxEVT_BREADCRUMB_CLICKED, GetId());
        click_event.SetEventObject(this);
        click_event.SetInt(index);
        GetEventHandler()->AddPendingEvent(click_event);
    }
}

void clBreadcrumbs::ShowMenu(wxMenu& menu, size_t index)
{
    const wxRect rect = index < m_rects.size() ? m_rects[index] : wxRect();
    PopupMenu(&menu, wxPoint(rect.GetLeft(), GetClientSize().GetHeight()));
}
