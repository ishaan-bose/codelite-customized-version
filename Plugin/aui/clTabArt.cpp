#include "clTabArt.hpp"

#if wxCHECK_VERSION(3, 3, 0)

#include "Theme/clTheme.hpp"
#include "aui/clAuiBook.hpp"
#include "clTabRenderer.h"
#include "editor_config.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/dcclient.h>
#include <wx/menu.h>
#include <wx/stc/stc.h>

namespace
{
constexpr int kPaddingX = 10;
constexpr int kCloseSize = 20; // the square around the X: all of it can be clicked
constexpr int kDotRadius = 4;
constexpr int kMaxLabelWidth = 240; // about 30 letters
constexpr int kMaxDescriptionWidth = 120;
constexpr int kMinTabWidth = 80;

int GetGap() { return clTheme::Get(clThemeSize::kGap); }

/// "a very long name" => "a ver…name": the end of a name is often the part that is different
wxString Shorten(wxReadOnlyDC& dc, const wxString& text, int width)
{
    if (dc.GetTextExtent(text).x <= width) {
        return text;
    }
    return wxControl::Ellipsize(text, dc, wxELLIPSIZE_MIDDLE, std::max(1, width), wxELLIPSIZE_FLAGS_NONE);
}
} // namespace

clTabArt::clTabArt(wxAuiNotebook* book, Kind kind, const wxColour& accent)
    : m_book(book)
    , m_kind(kind)
    , m_accent(accent)
{
    const wxFont font = clTabRenderer::GetTabFont(false);
    SetNormalFont(font);
    SetSelectedFont(font);
    SetMeasuringFont(font);
    InitBitmaps();
}

// The colours always come from clTheme
void clTabArt::SetColour(const wxColour& colour) { wxUnusedVar(colour); }
void clTabArt::SetActiveColour(const wxColour& colour) { wxUnusedVar(colour); }

wxColour clTabArt::GetButtonColour(wxAuiButtonId button, wxAuiPaneButtonState state) const
{
    wxUnusedVar(button);
    return clTheme::Get(state == wxAUI_BUTTON_STATE_DISABLED ? clThemeColour::kDisabledText : clThemeColour::kIcon);
}

clTabState clTabArt::GetState(const wxAuiNotebookPage& page) const
{
    auto* book = dynamic_cast<clAuiBook*>(m_book);
    return book ? book->GetTabState(page.window) : clTabState{};
}

bool clTabArt::HasButton(const wxAuiNotebookPage& page)
{
    return std::any_of(page.buttons.begin(), page.buttons.end(), [](const wxAuiTabContainerButton& button) {
        return button.id == wxAUI_BUTTON_CLOSE && !(button.curState & wxAUI_BUTTON_STATE_HIDDEN);
    });
}

int clTabArt::GetMaxTabWidth(const wxWindow* wnd) const
{
    // Keep space for the buttons at the right of the tabs
    const int buttons = 3 * (clTheme::Get(clThemeSize::kButton) + clTheme::Scale(2));
    return std::max(clTheme::Scale(kMinTabWidth), wnd->GetClientSize().x - buttons);
}

clTabArt::Layout
clTabArt::GetLayout(wxReadOnlyDC& dc, const wxAuiNotebookPage& page, const clTabState& state, int max_width) const
{
    Layout layout;
    const wxFont text_font = state.preview ? m_normalFont.Italic() : m_normalFont;
    dc.SetFont(text_font);
    layout.text_label = Shorten(dc, page.caption, clTheme::Scale(kMaxLabelWidth));
    if (!state.description.empty()) {
        dc.SetFont(m_normalFont.Smaller());
        layout.description_label = Shorten(dc, state.description, clTheme::Scale(kMaxDescriptionWidth));
    }
    PlaceParts(dc, page, state, layout);
    if (layout.width > max_width && !layout.description_label.empty()) {
        // The label is more important than the grey text
        layout.description_label.clear();
        PlaceParts(dc, page, state, layout);
    }
    if (layout.width > max_width) {
        dc.SetFont(text_font);
        const int text_width = dc.GetTextExtent(layout.text_label).x;
        layout.text_label = Shorten(dc, page.caption, text_width - (layout.width - max_width));
        PlaceParts(dc, page, state, layout);
    }

    dc.SetFont(m_normalFont);
    const int padding = clTheme::Scale(EditorConfigST::Get()->GetOptions()->GetNotebookTabHeight() + 3);
    layout.height = std::max(dc.GetTextExtent("Tp").y, clTheme::Scale(kCloseSize)) + 2 * padding;
    return layout;
}

void clTabArt::PlaceParts(wxReadOnlyDC& dc,
                          const wxAuiNotebookPage& page,
                          const clTabState& state,
                          Layout& layout) const
{
    dc.SetFont(state.preview ? m_normalFont.Italic() : m_normalFont);
    int x = clTheme::Scale(kPaddingX);
    layout.icon = x;
    if (page.bitmap.IsOk()) {
        x += clTheme::Get(clThemeSize::kIcon) + GetGap() + clTheme::Scale(2);
    }
    layout.text = x;
    x += dc.GetTextExtent(layout.text_label).x;
    if (state.preview) {
        x += clTheme::Scale(1); // the last letter leans over
    }
    if (!layout.description_label.empty()) {
        x += clTheme::Get(clThemeSize::kPadding) - clTheme::Scale(2);
        layout.description = x;
        dc.SetFont(m_normalFont.Smaller());
        x += dc.GetTextExtent(layout.description_label).x;
    }
    if (state.count > 0) {
        x += GetGap() + clTheme::Scale(2);
        layout.count = x;
        layout.count_text = state.count > 999 ? wxString("999+") : wxString::Format("%d", state.count);
        dc.SetFont(m_normalFont.Smaller());
        const wxSize size = dc.GetTextExtent(layout.count_text);
        x += std::max(size.x + clTheme::Get(clThemeSize::kPadding), size.y);
    }
    // A pinned file keeps the place of the pin when the tabs have no X
    if (HasButton(page) || page.kind == wxAuiTabKind::Pinned) {
        x += GetGap();
        layout.button = x;
        x += clTheme::Scale(kCloseSize) + GetGap() + clTheme::Scale(1);
    } else {
        x += clTheme::Scale(kPaddingX);
    }
    layout.width = x;
}

wxSize clTabArt::GetPageTabSize(wxReadOnlyDC& dc, wxWindow* wnd, const wxAuiNotebookPage& page, int* extent)
{
    const clTabState state = GetState(page);
    // wxAUI_NB_TAB_FIXED_WIDTH is ignored on purpose: it makes the tabs too narrow for the X, and never scrolls them
    const Layout layout = GetLayout(dc, page, state, GetMaxTabWidth(wnd));
    wxSize size(layout.width, layout.height);
    if (state.hidden && !page.active) {
        size.x = 0;
    }
    if (extent) {
        *extent = size.x;
    }
    return size;
}

int clTabArt::GetBestTabCtrlSize(wxWindow* wnd, const wxAuiNotebookPageArray& pages, const wxSize& bitmap_size)
{
    wxUnusedVar(pages);
    wxUnusedVar(bitmap_size);
    wxInfoDC dc(wnd);
    return GetLayout(dc, wxAuiNotebookPage{}, clTabState{}, GetMaxTabWidth(wnd)).height;
}

void clTabArt::DrawBackground(wxDC& dc, wxWindow* wnd, const wxRect& rect)
{
    wxUnusedVar(wnd);
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(clTheme::Get(m_kind == Kind::kEditors ? clThemeColour::kBarBg : clThemeColour::kPanelBg));
    dc.DrawRectangle(rect);
    dc.SetBrush(clTheme::Get(clThemeColour::kBorder));
    dc.DrawRectangle(rect.x, (m_flags & wxAUI_NB_BOTTOM) ? rect.y : rect.GetBottom(), rect.width, 1);
}

void clTabArt::DrawBorder(wxDC& dc, wxWindow* wnd, const wxRect& rect)
{
    wxUnusedVar(dc);
    wxUnusedVar(wnd);
    wxUnusedVar(rect);
}

void clTabArt::DrawIcon(wxDC& dc, const wxString& name, const wxRect& rect) const
{
    const wxBitmap& bitmap = clGetManager()->GetStdIcons()->LoadBitmap(name);
    if (bitmap.IsOk()) {
        const wxSize size = bitmap.GetLogicalSize();
        dc.DrawBitmap(bitmap, rect.x + (rect.width - size.x) / 2, rect.y + (rect.height - size.y) / 2, true);
    }
}

int clTabArt::DrawPageTab(wxDC& dc, wxWindow* wnd, wxAuiNotebookPage& page, const wxRect& rect)
{
    const clTabState state = GetState(page);
    int extent = 0;
    const wxSize size = GetPageTabSize(dc, wnd, page, &extent);
    page.rect = wxRect(rect.x, rect.y, size.x, rect.height);
    if (size.x == 0) {
        for (auto& button : page.buttons) {
            button.rect = wxRect();
        }
        return 0;
    }

    wxDCClipper clip(dc, rect);
    const Layout layout = GetLayout(dc, page, state, GetMaxTabWidth(wnd));
    const wxRect& tab = page.rect;
    const bool bottom = (m_flags & wxAUI_NB_BOTTOM) != 0;
    const bool hover =
        page.hover || std::any_of(page.buttons.begin(), page.buttons.end(), [](const wxAuiTabContainerButton& button) {
            return button.curState & (wxAUI_BUTTON_STATE_HOVER | wxAUI_BUTTON_STATE_PRESSED);
        });
    const wxColour bar = clTheme::Get(m_kind == Kind::kEditors ? clThemeColour::kBarBg : clThemeColour::kPanelBg);

    // The background
    wxColour bg = bar;
    dc.SetPen(*wxTRANSPARENT_PEN);
    if (m_kind == Kind::kEditors) {
        if (page.active) {
            auto* editor = dynamic_cast<wxStyledTextCtrl*>(page.window);
            bg = editor ? editor->StyleGetBackground(wxSTC_STYLE_DEFAULT) : clTheme::Get(clThemeColour::kEditorBg);
        } else if (hover) {
            bg = clTheme::Blend(bar, clTheme::Get(clThemeColour::kHoverBg), 60);
        }
        wxRect fill = tab;
        if (!page.active) {
            // Keep the line between the tabs and the editor
            fill.height -= 1;
            fill.y += bottom ? 1 : 0;
        }
        dc.SetBrush(bg);
        dc.DrawRectangle(fill);
        dc.SetBrush(clTheme::Get(clThemeColour::kBorder));
        dc.DrawRectangle(tab.GetRight(), tab.y, 1, tab.height);
    }
    if (page.active) {
        // The line of the current tab: at the outer side for the files, next to the content for a panel
        const int thickness = clTheme::Get(clThemeSize::kAccentLine);
        const bool at_top = (m_kind == Kind::kEditors) != bottom;
        const int margin = m_kind == Kind::kPanel ? clTheme::Scale(kPaddingX) / 2 : 0;
        dc.SetBrush(m_accent.IsOk() ? m_accent : clTheme::Get(clThemeColour::kAccent));
        dc.DrawRectangle(
            tab.x + margin, at_top ? tab.y : tab.GetBottom() + 1 - thickness, tab.width - 2 * margin, thickness);
    }

    if (page.bitmap.IsOk()) {
        const wxBitmap bitmap = page.bitmap.GetBitmapFor(wnd);
        const wxSize bitmap_size = bitmap.GetLogicalSize();
        const int side = clTheme::Get(clThemeSize::kIcon);
        dc.DrawBitmap(
            bitmap, tab.x + layout.icon + (side - bitmap_size.x) / 2, tab.y + (tab.height - bitmap_size.y) / 2, true);
    }

    // The texts
    const wxColour text = clTheme::Readable(
        clTheme::Get(page.active || (hover && m_kind == Kind::kPanel) ? clThemeColour::kText : clThemeColour::kDimText),
        bg);
    dc.SetFont(state.preview ? m_normalFont.Italic() : m_normalFont);
    dc.SetTextForeground(text);
    const int text_height = dc.GetTextExtent("Tp").y;
    const int text_y = tab.y + (tab.height - text_height) / 2;
    dc.DrawText(layout.text_label, tab.x + layout.text, text_y);

    dc.SetFont(m_normalFont.Smaller());
    if (!layout.description_label.empty()) {
        dc.SetTextForeground(clTheme::Blend(bg, text, 65));
        dc.DrawText(layout.description_label,
                    tab.x + layout.description,
                    text_y + text_height - dc.GetTextExtent("Tp").y - clTheme::Scale(1));
    }
    if (state.count > 0) {
        const wxSize count_size = dc.GetTextExtent(layout.count_text);
        const int width = std::max(count_size.x + clTheme::Get(clThemeSize::kPadding), count_size.y);
        const wxRect badge(tab.x + layout.count, tab.y + (tab.height - count_size.y) / 2, width, count_size.y);
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(clTheme::Get(clThemeColour::kAccent));
        dc.DrawRoundedRectangle(badge, badge.height / 2.0);
        dc.SetTextForeground(clTheme::Get(clThemeColour::kAccentText));
        dc.DrawText(layout.count_text, badge.x + (width - count_size.x) / 2, badge.y);
    }

    if (page.kind == wxAuiTabKind::Pinned && !HasButton(page)) {
        const int side = clTheme::Scale(kCloseSize);
        DrawIcon(dc, "pin", wxRect(tab.x + layout.button, tab.y + (tab.height - side) / 2, side, side));
    }

    // The X. For a file with changes it is a dot, and for a pinned file a pin, until the mouse is over it
    for (auto& button : page.buttons) {
        if (button.id != wxAUI_BUTTON_CLOSE || (button.curState & wxAUI_BUTTON_STATE_HIDDEN)) {
            continue;
        }
        const int side = clTheme::Scale(kCloseSize);
        button.rect = wxRect(tab.x + layout.button, tab.y + (tab.height - side) / 2, side, side);
        const bool button_hover = (button.curState & wxAUI_BUTTON_STATE_HOVER) != 0;
        const bool pinned = page.kind == wxAuiTabKind::Pinned;
        if (button_hover) {
            const bool pressed = (button.curState & wxAUI_BUTTON_STATE_PRESSED) != 0;
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(clTheme::Get(pressed ? clThemeColour::kPressedBg : clThemeColour::kHoverBg));
            dc.DrawRoundedRectangle(button.rect, clTheme::Get(clThemeSize::kRadius));
        }
        if (pinned) {
            DrawIcon(dc, "pin", button.rect);
            if (state.modified) {
                // A pinned file with changes has both: the pin, and a small dot at its corner
                const int radius = clTheme::Scale(kDotRadius) * 3 / 4;
                dc.SetPen(wxPen(clTheme::Get(page.active ? clThemeColour::kEditorBg : clThemeColour::kPanelBg)));
                dc.SetBrush(text);
                dc.DrawCircle(button.rect.GetRight() - radius, button.rect.GetY() + radius, radius + 1);
            }
        } else if (state.modified && !button_hover) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(text);
            dc.DrawCircle(button.rect.GetPosition() + button.rect.GetSize() / 2, clTheme::Scale(kDotRadius));
        } else if (page.active || hover) {
            DrawIcon(dc, "x-close", button.rect);
        }
    }
    return extent;
}

int clTabArt::GetButtonRect(
    wxReadOnlyDC& dc, wxWindow* wnd, const wxRect& in_rect, int button, int state, int orientation, wxRect* out_rect)
{
    wxUnusedVar(dc);
    wxUnusedVar(wnd);
    wxUnusedVar(button);
    if (state & wxAUI_BUTTON_STATE_HIDDEN) {
        return 0;
    }
    const int width = clTheme::Get(clThemeSize::kButton) + clTheme::Scale(2);
    // wxWidgets 3.3.4 asks for the width only, without a rectangle
    if (out_rect) {
        *out_rect = wxRect(
            orientation == wxLEFT ? in_rect.x : in_rect.GetRight() + 1 - width, in_rect.y, width, in_rect.height);
    }
    return width;
}

void clTabArt::DrawButton(
    wxDC& dc, wxWindow* wnd, const wxRect& in_rect, int button, int state, int orientation, wxRect* out_rect)
{
    if (GetButtonRect(dc, wnd, in_rect, button, state, orientation, out_rect) == 0) {
        return;
    }
    const int side = clTheme::Get(clThemeSize::kButton);
    const wxRect box = wxRect(0, 0, side, side).CentreIn(*out_rect);
    const bool disabled = (state & wxAUI_BUTTON_STATE_DISABLED) != 0;
    if (!disabled && (state & (wxAUI_BUTTON_STATE_HOVER | wxAUI_BUTTON_STATE_PRESSED))) {
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(
            clTheme::Get((state & wxAUI_BUTTON_STATE_PRESSED) ? clThemeColour::kPressedBg : clThemeColour::kHoverBg));
        dc.DrawRoundedRectangle(box, clTheme::Get(clThemeSize::kRadius));
    }
    if (disabled) {
        return;
    }

    auto* book = dynamic_cast<clAuiBook*>(m_book);
    wxString icon;
    switch (button) {
    case wxAUI_BUTTON_LEFT:
        icon = "chevron-left";
        break;
    case wxAUI_BUTTON_RIGHT:
        icon = "chevron-right";
        break;
    case wxAUI_BUTTON_WINDOWLIST:
        icon = "chevron-down";
        break;
    case BUTTON_MORE:
        icon = "more";
        break;
    case BUTTON_MAXIMISE:
        icon = book && book->IsMaximised() ? "minimize" : "maximize";
        break;
    default:
        icon = "x-close";
        break;
    }
    DrawIcon(dc, icon, box);
}

int clTabArt::ShowDropDown(wxWindow* wnd, const wxAuiNotebookPageArray& pages, int active)
{
    constexpr int FIRST_ID = 1000;
    wxMenu menu;
    int id = FIRST_ID;
    for (const auto& page : pages) {
        const clTabState state = GetState(page);
        wxString label = page.caption;
        if (!state.description.empty()) {
            label << " (" << state.description << ")";
        }
        if (state.modified) {
            label << L" \u25CF";
        }
        if (label.empty()) {
            label = " ";
        }
        wxMenuItem* item = menu.AppendCheckItem(id, wxControl::EscapeMnemonics(label));
        item->Check(id - FIRST_ID == active);
        ++id;
    }
    // At the right end, under the button
    const int command = wnd->GetPopupMenuSelectionFromUser(
        menu, wxPoint(wnd->ScreenToClient(::wxGetMousePosition()).x, wnd->GetClientSize().y));
    return command >= FIRST_ID ? command - FIRST_ID : wxNOT_FOUND;
}

#endif // wxCHECK_VERSION(3, 3, 0)
