#include "clInfoBar.h"

#include "Theme/clTheme.hpp"
#include "bitmap_loader.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/button.h>
#include <wx/dcbuffer.h>
#include <wx/sizer.h>
#include <wx/statbmp.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>

namespace
{
constexpr int kTextWidth = 380;
constexpr int kFollowCaretInterval = 200;
} // namespace

clInfoBar::clInfoBar(wxWindow* parent, wxWindowID winid)
{
    Hide(); // before Create(): do not show an empty box
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Create(parent, winid, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTAB_TRAVERSAL);

    const int padding = clTheme::Get(clThemeSize::kPadding);
    m_icon = new wxStaticBitmap(this, wxID_ANY, wxNullBitmap);
    m_text = new wxStaticText(this, wxID_ANY, wxEmptyString);
    m_buttons = new wxBoxSizer(wxHORIZONTAL);

    auto message = new wxBoxSizer(wxHORIZONTAL);
    message->Add(m_icon, 0, wxALIGN_TOP | wxRIGHT, padding);
    message->Add(m_text, 1, wxALIGN_CENTER_VERTICAL);
    auto sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(message, 0, wxEXPAND | wxALL, padding + clTheme::Get(clThemeSize::kGap));
    sizer->Add(m_buttons, 0, wxALIGN_RIGHT | wxLEFT | wxRIGHT | wxBOTTOM, padding);
    SetSizer(sizer);
    UpdateColours();

    Bind(wxEVT_PAINT, &clInfoBar::OnPaint, this);
    m_timer.Bind(wxEVT_TIMER, &clInfoBar::OnTimer, this);
    parent->Bind(wxEVT_SIZE, &clInfoBar::OnParentSize, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &clInfoBar::OnThemeChanged, this);
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &clInfoBar::OnThemeChanged, this);
}

clInfoBar::~clInfoBar()
{
    GetParent()->Unbind(wxEVT_SIZE, &clInfoBar::OnParentSize, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &clInfoBar::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &clInfoBar::OnThemeChanged, this);
}

void clInfoBar::DisplayMessage(const wxString& message,
                               int flags,
                               const std::vector<std::pair<wxWindowID, wxString>>& buttons)
{
    m_flags = flags;
    UpdateIcon();
    m_message = message;
    m_wrapWidth = 0; // Place() wraps the text

    // This can be called from the event of one of the old buttons: destroy them later
    for (wxSizerItem* item : m_buttons->GetChildren()) {
        wxWindow* button = item->GetWindow();
        button->Hide();
        button->CallAfter([button]() { button->Destroy(); });
    }
    m_buttons->Clear();

    auto all_buttons = buttons;
    if (all_buttons.empty()) {
        all_buttons.push_back({wxID_OK, _("Close")});
    }
    for (const auto& [id, label] : all_buttons) {
        auto button = new wxButton(this, id, label);
        button->Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) {
            wxCommandEvent button_event{wxEVT_BUTTON, event.GetId()};
            button_event.SetEventObject(this);
            if (!GetEventHandler()->ProcessEvent(button_event)) {
                Dismiss();
            }
        });
        m_buttons->Add(button, 0, wxLEFT, clTheme::Get(clThemeSize::kGap));
    }

    RememberFocus();
    Place();
    Show();
    Raise();
    m_timer.Start(kFollowCaretInterval);
}

void clInfoBar::Dismiss()
{
    const wxWindow* focus = wxWindow::FindFocus();
    const bool had_focus = focus && IsDescendant(const_cast<wxWindow*>(focus));
    m_timer.Stop();
    Hide();
    if (!had_focus) {
        return;
    }
    // The button had the focus: without this, the next keys go nowhere
    if (m_oldFocus && m_oldFocus->IsShownOnScreen()) {
        m_oldFocus->SetFocus();
    } else if (IEditor* editor = clGetManager()->GetActiveEditor()) {
        editor->SetActive();
    }
}

void clInfoBar::RememberFocus()
{
    wxWindow* focus = wxWindow::FindFocus();
    if (focus && !IsDescendant(focus)) {
        m_oldFocus = focus;
    }
}

void clInfoBar::Place()
{
    const int margin = 2 * clTheme::Get(clThemeSize::kPadding);
    const wxSize area = GetParent()->GetClientSize();
    FitToWidth(area.x - 2 * margin);
    wxSize size = GetSizer()->ComputeFittingWindowSize(this);
    size.x = std::min(size.x, std::max(1, area.x - 2 * margin));

    wxRect rect{wxPoint{area.x - size.x - margin, area.y - size.y - margin}, size};
    if (IEditor* editor = clGetManager()->GetActiveEditor()) {
        // Not over the line of the text cursor
        wxStyledTextCtrl* ctrl = editor->GetCtrl();
        const int line_height = ctrl->TextHeight(ctrl->GetCurrentLine());
        const wxPoint caret =
            GetParent()->ScreenToClient(ctrl->ClientToScreen(ctrl->PointFromPosition(ctrl->GetCurrentPos())));
        const wxRect line{caret.x - margin, caret.y, 2 * margin, line_height};
        if (ctrl->IsShownOnScreen() && rect.Intersects(line)) {
            const int above = caret.y - size.y - line_height;
            rect.y = above > 0 ? above : caret.y + 2 * line_height;
        }
    }
    if (rect != GetRect()) {
        SetSize(rect);
        Layout();
        Refresh();
    }
}

/// At a large zoom the editor can be narrower than the message: wrap the text more, and put the buttons in a column
void clInfoBar::FitToWidth(int width)
{
    const int padding = clTheme::Get(clThemeSize::kPadding);
    const int border = 2 * (padding + clTheme::Get(clThemeSize::kGap));
    const int room = width - border - padding - m_icon->GetSize().x;
    const int text_width = std::max(clTheme::Scale(80), std::min(room, clTheme::Scale(kTextWidth)));

    int buttons_width = 0;
    for (wxSizerItem* item : m_buttons->GetChildren()) {
        buttons_width += item->GetWindow()->GetBestSize().x + clTheme::Get(clThemeSize::kGap);
    }
    const int orientation = buttons_width > width - 2 * padding ? wxVERTICAL : wxHORIZONTAL;

    if (text_width == m_wrapWidth && orientation == m_buttons->GetOrientation()) {
        return;
    }
    m_wrapWidth = text_width;
    m_buttons->SetOrientation(orientation);
    // It is not a menu label: "&" is only a letter
    m_text->SetLabelText(m_message);
    // wxWidgets 3.3.2 does nothing for a width that it had before, also when the text is new
    m_text->Wrap(-1);
    m_text->Wrap(text_width);
    m_text->InvalidateBestSize();
    InvalidateBestSize();
    Layout();
}

void clInfoBar::UpdateColours()
{
    const wxColour background = clTheme::Get(clThemeColour::kPopupBg);
    SetBackgroundColour(background);
    m_icon->SetBackgroundColour(background);
    m_text->SetBackgroundColour(background);
    m_text->SetForegroundColour(clTheme::Get(clThemeColour::kText));
    Refresh();
}

void clInfoBar::UpdateIcon()
{
    wxString name = "info";
    if (m_flags & wxICON_ERROR) {
        name = "error";
    } else if (m_flags & wxICON_WARNING) {
        name = "warning";
    } else if (m_flags & wxICON_QUESTION) {
        name = "help";
    }
    m_icon->SetBitmap(clGetManager()->GetStdIcons()->LoadBitmap(name));
}

void clInfoBar::OnPaint(wxPaintEvent& WXUNUSED(event))
{
    wxAutoBufferedPaintDC dc(this);
    dc.SetPen(clTheme::Get(clThemeColour::kInputBorder));
    dc.SetBrush(clTheme::Get(clThemeColour::kPopupBg));
    dc.DrawRectangle(GetClientRect());
}

void clInfoBar::OnParentSize(wxSizeEvent& event)
{
    event.Skip();
    if (IsShown()) {
        CallAfter(&clInfoBar::Place);
    }
}

void clInfoBar::OnTimer(wxTimerEvent& WXUNUSED(event))
{
    if (IsShown()) {
        RememberFocus();
        Place();
    } else {
        m_timer.Stop();
    }
}

void clInfoBar::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    UpdateColours();
    if (IsShown()) {
        UpdateIcon();
        m_wrapWidth = 0; // the zoom may be new
        Place();
    }
}
