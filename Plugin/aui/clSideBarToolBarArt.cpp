#include "clSideBarToolBarArt.hpp"

#include "Theme/clTheme.hpp"

#include <algorithm>
#include <wx/aui/framemanager.h>
#include <wx/settings.h>

#if wxCHECK_VERSION(3, 3, 0)

namespace
{
// In DIPs, without the zoom
constexpr int kMargin = 6;        // Between the icon and the edge of the tool
constexpr int kSeparatorSize = 8; // The gap between two groups of tools

/// The size of `bmp` as the DC draws it. wxMSW draws a bitmap with its size in pixels, whatever its scale factor, the
/// other ports draw it with its logical size
wxSize DrawnSize(const wxBitmap& bmp)
{
#ifdef __WXMSW__
    return bmp.GetSize();
#else
    return bmp.GetLogicalSize();
#endif
}

/// The side of the (square) tool of an icon of `iconSize`, with `margin` around it
int ToolSide(const wxSize& iconSize, int margin) { return std::max(iconSize.x, iconSize.y) + 2 * margin; }

} // namespace

clSideBarToolBarArt::clSideBarToolBarArt() { m_separatorSize = clTheme::Scale(kSeparatorSize); }

void clSideBarToolBarArt::DrawBackground(wxDC& dc, wxWindow* wnd, const wxRect& rect)
{
    wxUnusedVar(wnd);
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(clTheme::Get(clThemeColour::kBarBg));
    dc.DrawRectangle(rect);
}

void clSideBarToolBarArt::DrawPlainBackground(wxDC& dc, wxWindow* wnd, const wxRect& rect)
{
    DrawBackground(dc, wnd, rect);
}

void clSideBarToolBarArt::DrawHighlight(
    wxDC& dc, wxWindow* wnd, const wxRect& box, bool hover, bool pressed, bool checked) const
{
    dc.SetPen(*wxTRANSPARENT_PEN);
    if (hover || pressed) {
        wxRect fill = box;
        fill.Deflate(clTheme::Scale(wnd->FromDIP(2)));
        dc.SetBrush(clTheme::Get(pressed ? clThemeColour::kPressedBg : clThemeColour::kHoverBg));
        dc.DrawRoundedRectangle(fill, clTheme::Get(clThemeSize::kRadius));
    }

    if (checked) {
        // The accent line on the outer edge: the left of a vertical bar, the top of a horizontal one
        const int thickness = clTheme::Get(clThemeSize::kAccentLine);
        dc.SetBrush(clTheme::Get(clThemeColour::kAccent));
        if (m_flags & wxAUI_TB_VERTICAL) {
            dc.DrawRectangle(box.x, box.y, thickness, box.height);
        } else {
            dc.DrawRectangle(box.x, box.y, box.width, thickness);
        }
    }
}

void clSideBarToolBarArt::DrawToolHighlight(wxDC& dc, wxWindow* wnd, const wxAuiToolBarItem& item, const wxRect& rect)
{
    const int state = item.GetState();
    if (state & wxAUI_BUTTON_STATE_DISABLED) {
        return;
    }
    const bool pressed = (state & wxAUI_BUTTON_STATE_PRESSED) != 0;
    const bool hover = (state & wxAUI_BUTTON_STATE_HOVER) != 0;
    const bool checked = (state & wxAUI_BUTTON_STATE_CHECKED) != 0 || item.IsSticky();
    if (!pressed && !hover && !checked) {
        return;
    }
    DrawHighlight(dc, wnd, rect, hover, pressed, checked);
}

void clSideBarToolBarArt::DrawButton(wxDC& dc, wxWindow* wnd, const wxAuiToolBarItem& item, const wxRect& rect)
{
    // A tool with a label is rare here: the generic art does the layout of the text
    if (m_flags & wxAUI_TB_TEXT) {
        wxAuiGenericToolBarArt::DrawButton(dc, wnd, item, rect);
        return;
    }

    DrawToolHighlight(dc, wnd, item, rect);

    const wxBitmap bmp = item.GetCurrentBitmapFor(wnd);
    if (bmp.IsOk()) {
        const wxSize size = DrawnSize(bmp);
        dc.DrawBitmap(bmp, rect.x + (rect.width - size.x) / 2, rect.y + (rect.height - size.y) / 2, true);
    }
    DrawBadge(dc, wnd, item, rect);
}

void clSideBarToolBarArt::DrawBadge(wxDC& dc, wxWindow* wnd, const wxAuiToolBarItem& item, const wxRect& rect) const
{
    const long count = item.GetUserData();
    if (count == 0) {
        return;
    }
    wxDCFontChanger font(dc, wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT).Scaled(0.75f));
    const wxString text = count < 0 ? wxString() : count > 99 ? wxString("99+") : wxString::Format("%ld", count);
    const int height = count < 0 ? clTheme::Scale(9) : dc.GetCharHeight() + clTheme::Scale(1);
    const int width = std::max(height, dc.GetTextExtent(text).GetWidth() + clTheme::Scale(6));
    const int margin = clTheme::Scale(3);
    const wxRect badge(rect.GetRight() - width - margin + 1, rect.GetBottom() - height - margin + 1, width, height);
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(clTheme::Get(clThemeColour::kAccent));
    dc.DrawRoundedRectangle(badge, height / 2.0);
    if (!text.empty()) {
        wxDCTextColourChanger colour(dc, clTheme::Get(clThemeColour::kAccentText));
        dc.DrawLabel(text, badge, wxALIGN_CENTER);
    }
    wxUnusedVar(wnd);
}

void clSideBarToolBarArt::DrawDropDownButton(wxDC& dc, wxWindow* wnd, const wxAuiToolBarItem& item, const wxRect& rect)
{
    if (m_flags & wxAUI_TB_TEXT) {
        wxAuiGenericToolBarArt::DrawDropDownButton(dc, wnd, item, rect);
        return;
    }

    // The room of the arrow: at the end of a horizontal bar, under the icon in a vertical one. The rest is the
    // button, with the highlight and the icon
    const wxBitmap& arrow = (item.GetState() & wxAUI_BUTTON_STATE_DISABLED)
                                ? m_disabledButtonDropDownBmp.GetBitmapFor(wnd)
                                : m_buttonDropDownBmp.GetBitmapFor(wnd);
    const wxSize arrowSize = arrow.IsOk() ? DrawnSize(arrow) : wxSize();
    const bool vertical = (m_flags & wxAUI_TB_VERTICAL) != 0;
    const int room = (vertical ? arrowSize.y : arrowSize.x) + wnd->FromDIP(4);
    wxRect button = rect;
    wxRect arrowRect = rect;
    if (vertical) {
        button.height -= room;
        arrowRect.y = button.GetBottom() + 1;
        arrowRect.height = room;
    } else {
        button.width -= room;
        arrowRect.x = button.GetRight() + 1;
        arrowRect.width = room;
    }

    DrawToolHighlight(dc, wnd, item, button);

    const wxBitmap bmp = item.GetCurrentBitmapFor(wnd);
    if (bmp.IsOk()) {
        const wxSize size = DrawnSize(bmp);
        dc.DrawBitmap(bmp, button.x + (button.width - size.x) / 2, button.y + (button.height - size.y) / 2, true);
    }
    if (arrow.IsOk()) {
        dc.DrawBitmap(arrow,
                      arrowRect.x + (arrowRect.width - arrowSize.x) / 2,
                      arrowRect.y + (arrowRect.height - arrowSize.y) / 2,
                      true);
    }
}

void clSideBarToolBarArt::DrawSeparator(wxDC& WXUNUSED(dc), wxWindow* WXUNUSED(wnd), const wxRect& WXUNUSED(rect))
{
    // The separator is only a gap
}

void clSideBarToolBarArt::DrawGripper(wxDC& WXUNUSED(dc), wxWindow* WXUNUSED(wnd), const wxRect& WXUNUSED(rect))
{
    // The bar is fixed: no gripper
}

wxSize clSideBarToolBarArt::GetToolSize(wxReadOnlyDC& dc, wxWindow* wnd, const wxAuiToolBarItem& item)
{
    // A tool with a label is laid out by the generic art
    if (m_flags & wxAUI_TB_TEXT) {
        return wxAuiGenericToolBarArt::GetToolSize(dc, wnd, item);
    }

    // The tool is a square with room around the icon
    const wxBitmap bmp = item.GetCurrentBitmapFor(wnd);
    if (!bmp.IsOk()) {
        return wxAuiGenericToolBarArt::GetToolSize(dc, wnd, item);
    }
    const int side = ToolSide(DrawnSize(bmp), clTheme::Scale(wnd->FromDIP(kMargin)));
    wxSize size(side, side);

    if (item.HasDropDown()) {
        // The room of the arrow (see DrawDropDownButton()): at the end of a horizontal bar, under the icon in a
        // vertical one
        const wxBitmap& arrow = m_buttonDropDownBmp.GetBitmapFor(wnd);
        const wxSize arrowSize = arrow.IsOk() ? DrawnSize(arrow) : wxSize();
        if (m_flags & wxAUI_TB_VERTICAL) {
            size.y += arrowSize.y + wnd->FromDIP(4);
        } else {
            size.x += arrowSize.x + wnd->FromDIP(4);
        }
    }
    return size;
}

#endif // wxCHECK_VERSION(3, 3, 0)
