#include "clDropHint.hpp"

#include "Theme/clTheme.hpp"
#include "clTabRenderer.h"

#include <algorithm>
#include <wx/control.h>
#include <wx/dcbuffer.h>
#include <wx/popupwin.h>
#include <wx/region.h>

#ifdef __WXGTK__
// We need this ugly hack to workaround a gtk2-wxGTK name-clash
// See http://trac.wxwidgets.org/ticket/10883
#define GSocket GlibGSocket
#include <gtk/gtk.h>
#undef GSocket
#endif

#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

namespace
{
constexpr double kAreaOpacity = 0.35;
constexpr int kMaxLabelWidth = 300;

/// False when the desktop can not draw a window that you can see through
bool CanBeTransparent()
{
#ifdef __WXGTK__
    return gdk_screen_is_composited(gdk_screen_get_default());
#elif defined(__WXMSW__)
    return true;
#else
    return false;
#endif
}
} // namespace

class clDropHint::Popup : public wxPopupWindow
{
public:
    Popup(wxWindow* parent, Kind kind)
        : m_kind(kind)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        wxPopupWindow::Create(parent, wxBORDER_NONE);
        Bind(wxEVT_PAINT, &Popup::OnPaint, this);
    }

    void SetContent(const wxString& text, const wxBitmap& bitmap)
    {
        if (text != m_text) {
            m_text = text;
            m_bitmap = bitmap;
            Refresh();
        }
    }

    wxSize GetLabelSize()
    {
        const wxFont font = clTabRenderer::GetTabFont(false);
        const int padding = clTheme::Get(clThemeSize::kPadding);
        int width = 0;
        int height = 0;
        {
            // A long label would cover the place of the drop
            wxInfoDC dc(this);
            dc.SetFont(font);
            m_shownText = wxControl::Ellipsize(
                m_text, dc, wxELLIPSIZE_MIDDLE, clTheme::Scale(kMaxLabelWidth), wxELLIPSIZE_FLAGS_NONE);
        }
        GetTextExtent(m_shownText, &width, &height, nullptr, nullptr, &font);
        if (m_bitmap.IsOk()) {
            width += m_bitmap.GetLogicalWidth() + clTheme::Get(clThemeSize::kGap);
            height = std::max<int>(height, m_bitmap.GetLogicalHeight());
        }
        return wxSize(width + 2 * padding, height + padding);
    }

    /// Without transparency, an area is only a frame: you must still see what is under it
    void UpdateShape()
    {
        if (m_kind != Kind::kArea) {
            return;
        }
#ifdef __WXGTK__
        // The native window must exist, or the opacity and the shape are lost
        gtk_widget_realize(GetHandle());
        GdkWindow* window = gtk_widget_get_window(GetHandle());
        gdk_window_set_opacity(window, CanBeTransparent() ? kAreaOpacity : 1.0);

        const wxSize size = GetSize();
        const cairo_rectangle_int_t rect = {0, 0, size.x, size.y};
        cairo_region_t* region = cairo_region_create_rectangle(&rect);
        if (!CanBeTransparent()) {
            const int border = clTheme::Scale(3);
            const cairo_rectangle_int_t inner = {border, border, size.x - 2 * border, size.y - 2 * border};
            cairo_region_subtract_rectangle(region, &inner);
        }
        gdk_window_shape_combine_region(window, region, 0, 0);
        cairo_region_destroy(region);
#elif defined(__WXMSW__)
        // See-through, and the mouse goes through it
        HWND hwnd = static_cast<HWND>(GetHandle());
        ::SetWindowLongPtr(
            hwnd, GWL_EXSTYLE, ::GetWindowLongPtr(hwnd, GWL_EXSTYLE) | WS_EX_LAYERED | WS_EX_TRANSPARENT);
        ::SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(kAreaOpacity * 255), LWA_ALPHA);
#else
        wxRegion region(wxRect(GetClientSize()));
        region.Subtract(wxRect(GetClientSize()).Deflate(clTheme::Scale(3)));
        SetShape(region);
#endif
    }

private:
    void OnPaint(wxPaintEvent& event)
    {
        wxUnusedVar(event);
        wxAutoBufferedPaintDC dc(this);
        const wxRect rect(GetClientSize());
        if (m_kind != Kind::kLabel) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(clTheme::Get(clThemeColour::kAccent));
            dc.DrawRectangle(rect);
            return;
        }

        dc.SetPen(clTheme::Get(clThemeColour::kAccent));
        dc.SetBrush(clTheme::Get(clThemeColour::kPopupBg));
        dc.DrawRectangle(rect);
        int x = clTheme::Get(clThemeSize::kPadding);
        if (m_bitmap.IsOk()) {
            dc.DrawBitmap(m_bitmap, x, (rect.height - static_cast<int>(m_bitmap.GetLogicalHeight())) / 2, true);
            x += m_bitmap.GetLogicalWidth() + clTheme::Get(clThemeSize::kGap);
        }
        dc.SetFont(clTabRenderer::GetTabFont(false));
        dc.SetTextForeground(clTheme::Get(clThemeColour::kText));
        dc.DrawText(m_shownText, x, (rect.height - dc.GetTextExtent(m_shownText).y) / 2);
    }

    Kind m_kind;
    wxString m_text;
    wxString m_shownText;
    wxBitmap m_bitmap;
};

clDropHint::clDropHint(wxWindow* parent)
    : m_parent(parent)
{
}

clDropHint::~clDropHint()
{
    for (wxWindow* popup : {m_area.get(), m_line.get(), m_label.get()}) {
        if (popup) {
            popup->Destroy();
        }
    }
}

clDropHint::Popup* clDropHint::GetPopup(Kind kind)
{
    auto& popup = kind == Kind::kArea ? m_area : (kind == Kind::kLine ? m_line : m_label);
    if (!popup) {
        popup = new Popup(m_parent, kind);
    }
    return static_cast<Popup*>(popup.get());
}

void clDropHint::ShowPopup(Kind kind, const wxRect& rect)
{
    Popup* popup = GetPopup(kind);
    if (popup->IsShown() && popup->GetScreenRect() == rect) {
        return;
    }
    popup->SetSize(rect);
    popup->UpdateShape();
    popup->Show();
}

void clDropHint::ShowArea(const wxRect& rect)
{
    if (m_line) {
        m_line->Hide();
    }
    ShowPopup(Kind::kArea, rect);
    if (m_label && m_label->IsShown()) {
#ifdef __WXGTK__
        // Raise() moves only the content of a popup window
        gdk_window_raise(gtk_widget_get_window(m_label->GetHandle()));
#else
        m_label->Raise();
#endif
    }
}

void clDropHint::ShowLine(const wxRect& rect)
{
    if (m_area) {
        m_area->Hide();
    }
    ShowPopup(Kind::kLine, rect);
}

void clDropHint::HideTarget()
{
    for (wxWindow* popup : {m_area.get(), m_line.get()}) {
        if (popup) {
            popup->Hide();
        }
    }
}

void clDropHint::ShowLabel(const wxPoint& mouse, const wxString& text, const wxBitmap& bitmap)
{
    Popup* popup = GetPopup(Kind::kLabel);
    popup->SetContent(text, bitmap);
    // Below and to the right of the mouse, so it does not cover the target
    const int distance = clTheme::Scale(14);
    ShowPopup(Kind::kLabel, wxRect(mouse + wxPoint(distance, distance), popup->GetLabelSize()));
}

void clDropHint::Hide()
{
    HideTarget();
    if (m_label) {
        m_label->Hide();
    }
}
