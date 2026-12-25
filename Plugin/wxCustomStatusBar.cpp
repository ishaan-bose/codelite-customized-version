#include "wxCustomStatusBar.h"

#include "Theme/clTheme.hpp"
#include "drawingutils.h"

#include <algorithm>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/dcgraph.h>
#include <wx/dcmemory.h>
#include <wx/msgdlg.h>
#include <wx/settings.h>

//========================------------------------------------
//========================------------------------------------

wxDEFINE_EVENT(wxEVT_STATUSBAR_CLICKED, clCommandEvent);

wxCustomStatusBarArt::wxCustomStatusBarArt(const wxString& name)
    : m_name(name)
{
}

void wxCustomStatusBarArt::DrawText(wxDC& dc, wxCoord x, wxCoord y, const wxString& text)
{
    dc.SetTextForeground(GetTextColour());
    dc.DrawText(text, x, y);
}

void wxCustomStatusBarArt::DrawFieldSeparator(wxDC& dc, const wxRect& fieldRect)
{
    if (GetPenColour() == GetBgColour()) {
        // Not visible
        return;
    }

    // draw border line
    dc.SetPen(GetPenColour());
    wxPoint bottomPt, topPt;

    topPt = fieldRect.GetTopLeft();
    topPt.y += 2;

    bottomPt = fieldRect.GetBottomLeft();
    bottomPt.y += 1;
    dc.DrawLine(topPt, bottomPt);
}

wxColour wxCustomStatusBarArt::GetBgColour() const { return clTheme::Get(clThemeColour::kBarBg); }

wxColour wxCustomStatusBarArt::GetPenColour() const { return GetBgColour(); }
wxColour wxCustomStatusBarArt::GetTextColour() const { return clTheme::Get(clThemeColour::kText); }
wxColour wxCustomStatusBarArt::GetSeparatorColour() const { return GetBgColour(); }

//========================------------------------------------
//========================------------------------------------

void wxCustomStatusBarSpacerField::Render(wxDC& dc, const wxRect& rect, wxCustomStatusBarArt::Ptr_t art)
{
    m_rect = rect;

    // draw border line
    art->DrawFieldSeparator(dc, rect);
}

//========================------------------------------------
//========================------------------------------------

void wxCustomStatusBarFieldText::Render(wxDC& dc, const wxRect& rect, wxCustomStatusBarArt::Ptr_t art)
{
    m_rect = rect;
    wxString text;
    DrawingUtils::TruncateText(m_text, rect.GetWidth() - 5, dc, text);
    wxSize textSize = dc.GetTextExtent(text);

    // Center text
    wxCoord textY = (rect.GetHeight() - textSize.GetHeight()) / 2 + rect.y;
    wxCoord textX;
    if (m_textAlign == wxALIGN_CENTER) {
        textX = (rect.GetWidth() - textSize.GetWidth()) / 2 + rect.x;
    } else {
        // left
        textX = rect.x + 5;
    }

    // draw border line
    art->DrawFieldSeparator(dc, rect);

    // Draw the text
    art->DrawText(dc, textX, textY + 1, text);
}

namespace
{
/// The space at the left and at the right of the content of a field
int GetFieldPadding() { return clTheme::Get(clThemeSize::kPadding); }

int GetTextWidth(const wxWindow* parent, const wxString& text)
{
    const wxFont font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    int width = 0;
    int height = 0;
    parent->GetTextExtent(text, &width, &height, nullptr, nullptr, &font);
    return width;
}
} // namespace

size_t wxCustomStatusBarFieldText::GetWidth() const
{
    if (m_width > 0 || m_text.empty() || m_parent == nullptr) {
        return m_width;
    }
    return GetTextWidth(m_parent, m_text) + 2 * GetFieldPadding();
}

void wxCustomStatusBarFieldText::SetText(const wxString& text)
{
    m_text = text;
    // Render the new text
    if ((m_rect != wxRect()) && m_parent) {
        // valid rect
        wxCustomStatusBarArt::Ptr_t art = m_parent->GetArt();
        if (art->GetName() == m_parent->GetLastArtNameUsedForPaint()) {
            m_parent->Refresh();
            return;
        }
    }
}

//========================------------------------------------
// wxCustomStatusBarControlField
//========================------------------------------------

wxCustomStatusBarControlField::wxCustomStatusBarControlField(wxCustomStatusBar* parent, wxControl* control)
    : wxCustomStatusBarField(parent)
    , m_control(control)
{
}

void wxCustomStatusBarControlField::Render(wxDC& dc, const wxRect& rect, wxCustomStatusBarArt::Ptr_t art)
{
    CHECK_PTR_RET(m_control);
    wxUnusedVar(dc);
    m_rect = rect;
    if (!m_control->IsShown()) {
        return;
    }

    // Draw the left side border
    art->DrawFieldSeparator(dc, rect);

    // Position the animation
    wxRect control_rect = m_control->GetRect();
    control_rect = control_rect.CenterIn(m_rect);
    // Do not cover the line at the top of the status bar
    const int top = std::max(control_rect.GetTop(), 1);
    m_control->SetSize(control_rect.GetLeft(), top, wxDefaultCoord, m_rect.GetHeight() - top);
}

//========================------------------------------------
//========================------------------------------------

wxCustomStatusBarAnimationField::wxCustomStatusBarAnimationField(wxCustomStatusBar* parent,
                                                                 const wxBitmap& sprite,
                                                                 wxOrientation spriteOrientation,
                                                                 const wxSize& animSize)
    : wxCustomStatusBarField(parent)
{
    m_animation = new wxPNGAnimation(parent, sprite, spriteOrientation, animSize);

    m_width = animSize.GetWidth() + (2 * 5); // 2*5 here for spaces from the left and right
    // We need to tie the animation mouse events to the status bar, otherwise, whenever we hover or
    // move over the animation control - it will not be seen by the status bar
    m_animation->Bind(wxEVT_LEFT_DOWN, &wxCustomStatusBarAnimationField::OnAnimationClicked, this);
}

void wxCustomStatusBarAnimationField::Render(wxDC& dc, const wxRect& rect, wxCustomStatusBarArt::Ptr_t art)
{
    m_rect = rect;

    // Draw the left side border
    art->DrawFieldSeparator(dc, rect);

    // Position the animation
    wxSize animSize = m_animation->GetSize();
    wxCoord y = (rect.GetHeight() - animSize.GetHeight()) / 2 + rect.y;
    wxCoord x = (rect.GetWidth() - animSize.GetWidth()) / 2 + rect.x;
    m_animation->SetPanelColour(art->GetBgColour());
    m_animation->Move(wxPoint(x, y + 1));
}

void wxCustomStatusBarAnimationField::Start(long refreshRate) { m_animation->Start(refreshRate); }

void wxCustomStatusBarAnimationField::Stop() { m_animation->Stop(); }

void wxCustomStatusBarAnimationField::OnAnimationClicked(wxMouseEvent& event)
{
    event.Skip();
    wxCustomStatusBar* bar = dynamic_cast<wxCustomStatusBar*>(m_animation->GetParent());
    if (bar) {
        // Notify the bar that the animation owned by this field was clicked
        bar->AnimationClicked(this);
    }
}

//========================------------------------------------
//========================------------------------------------

size_t wxCustomStatusBarBitmapField::GetWidth() const
{
    if ((!m_bitmap.IsOk() && m_label.empty()) || m_parent == nullptr) {
        return 0;
    }
    size_t width = 2 * GetFieldPadding();
    if (m_bitmap.IsOk()) {
        width += m_bitmap.GetLogicalWidth();
    }
    if (!m_label.empty()) {
        width += GetTextWidth(m_parent, m_label) + clTheme::Get(clThemeSize::kGap);
    }
    return std::min(width, m_width);
}

void wxCustomStatusBarBitmapField::Render(wxDC& dc, const wxRect& rect, wxCustomStatusBarArt::Ptr_t art)
{
    m_rect = rect;

    // draw border line
    art->DrawFieldSeparator(dc, rect);

    const int spacer = clTheme::Get(clThemeSize::kGap);
    int xx = rect.GetLeft() + GetFieldPadding();
    if (m_bitmap.IsOk()) {
        const wxSize size = m_bitmap.GetLogicalSize();
        dc.DrawBitmap(m_bitmap, xx, rect.GetTop() + (rect.GetHeight() - size.GetHeight()) / 2, true);
        xx += size.GetWidth() + spacer;
    }

    if (!m_label.empty()) {
        wxString fixed_text;
        DrawingUtils::TruncateText(m_label, rect.GetRight() - GetFieldPadding() + spacer - xx, dc, fixed_text);
        const int text_height = dc.GetTextExtent(fixed_text).GetHeight();
        art->DrawText(dc, xx, rect.GetTop() + (rect.GetHeight() - text_height) / 2 + 1, fixed_text);
    }
}

//========================------------------------------------
//========================------------------------------------

wxCustomStatusBar::wxCustomStatusBar(wxWindow* parent, wxWindowID id, long style)
    : wxStatusBar(parent, id, style)
    , m_art(new wxCustomStatusBarArt("Dark"))
    , m_mainText(new wxCustomStatusBarFieldText(this, 0))
{
    m_mainText->SetAutoWidth(true);

    SetBackgroundStyle(wxBG_STYLE_PAINT);
    m_mainText->Cast<wxCustomStatusBarFieldText>()->SetTextAlignment(wxALIGN_LEFT);

    Bind(wxEVT_PAINT, &wxCustomStatusBar::OnPaint, this);
    Bind(wxEVT_ERASE_BACKGROUND, &wxCustomStatusBar::OnEraseBackground, this);
    Bind(wxEVT_LEFT_DOWN, &wxCustomStatusBar::OnLeftDown, this);
    Bind(wxEVT_LEFT_DCLICK, &wxCustomStatusBar::OnLeftDown, this);
    Bind(wxEVT_LEFT_UP, &wxCustomStatusBar::OnLeftUp, this);
    Bind(wxEVT_LEAVE_WINDOW, &wxCustomStatusBar::OnLeaveWindow, this);
    Bind(wxEVT_MOTION, &wxCustomStatusBar::OnMouseMotion, this);
    m_timer = new wxTimer(this);
    Bind(wxEVT_TIMER, &wxCustomStatusBar::OnTimer, this, m_timer->GetId());

    m_fields.push_back(m_mainText);
    // 1 second event interval
    m_timer->Start(1000);
}

wxCustomStatusBar::~wxCustomStatusBar()
{
    // unbind the timer before we delete it
    Unbind(wxEVT_TIMER, &wxCustomStatusBar::OnTimer, this, m_timer->GetId());

    m_timer->Stop();
    wxDELETE(m_timer);

    Unbind(wxEVT_PAINT, &wxCustomStatusBar::OnPaint, this);
    Unbind(wxEVT_ERASE_BACKGROUND, &wxCustomStatusBar::OnEraseBackground, this);
    Unbind(wxEVT_LEFT_DOWN, &wxCustomStatusBar::OnLeftDown, this);
    Unbind(wxEVT_LEFT_DCLICK, &wxCustomStatusBar::OnLeftDown, this);
    Unbind(wxEVT_LEFT_UP, &wxCustomStatusBar::OnLeftUp, this);
    Unbind(wxEVT_LEAVE_WINDOW, &wxCustomStatusBar::OnLeaveWindow, this);
    Unbind(wxEVT_MOTION, &wxCustomStatusBar::OnMouseMotion, this);
}

void wxCustomStatusBar::OnPaint(wxPaintEvent& event)
{
    wxUnusedVar(event);
    wxAutoBufferedPaintDC dc(this);
    PrepareDC(dc);
    wxRect rect = GetClientRect();
    rect.Inflate(1);

    dc.SetFont(wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT));

    // Remember which art name used for painting
    SetLastArtNameUsedForPaint(m_art->GetName());

    // Fill the background
    wxColour bgColour = m_art->GetBgColour();
    dc.SetBrush(bgColour);
    dc.SetPen(bgColour);
    dc.DrawRectangle(rect);

    // One thin line between the status bar and the rest of the window
    dc.SetPen(clTheme::Get(clThemeColour::kBorder));
    dc.DrawLine(0, 0, rect.GetWidth(), 0);

    // Update the fields width
    Finalize();

    //===----------------------
    // Draw the fields
    //===----------------------
    size_t offset_x = 0;
    for (auto field : m_fields) {
        // Prepare the rect
        size_t width = field->IsAutoWidth() ? field->GetAutoWidth() : field->GetWidth();
        wxRect fieldRect(offset_x, rect.y, width, rect.height);
        if (width == 0) {
            // An empty field
            field->SetRect({});
            continue;
        }
        dc.SetClippingRegion(fieldRect);
        if (field->IsHovered()) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(clTheme::Get(clThemeColour::kHoverBg));
            dc.DrawRectangle(offset_x, 1, width, rect.height);
        }
        field->Render(dc, fieldRect, m_art);
        dc.DestroyClippingRegion();
        offset_x += width;
    }
}

void wxCustomStatusBar::OnEraseBackground(wxEraseEvent& event) { wxUnusedVar(event); }

size_t wxCustomStatusBar::DoGetFieldsWidth()
{
    size_t width(0);
    for (size_t i = 0; i < m_fields.size(); ++i) {
        width += m_fields.at(i)->GetWidth();
    }
    return width;
}

wxCustomStatusBarField::Ptr_t wxCustomStatusBar::GetField(size_t index)
{
    if (index >= m_fields.size())
        return wxCustomStatusBarField::Ptr_t(nullptr);
    return m_fields.at(index);
}

void wxCustomStatusBar::RemoveField(size_t index)
{
    if (index >= m_fields.size())
        return;
    m_fields.erase(m_fields.begin() + index);
    Refresh();
}

int wxCustomStatusBar::FindField(const wxPoint& point) const
{
    for (size_t i = 0; i < m_fields.size(); ++i) {
        if (m_fields.at(i)->HitTest(point)) {
            return static_cast<int>(i);
        }
    }
    return wxNOT_FOUND;
}

void wxCustomStatusBar::SetHoveredField(int index)
{
    if (index != wxNOT_FOUND && !m_fields.at(index)->IsClickable()) {
        index = wxNOT_FOUND;
    }
    if (index == m_hoveredField) {
        return;
    }
    m_hoveredField = index;
    for (size_t i = 0; i < m_fields.size(); ++i) {
        m_fields.at(i)->SetHovered(static_cast<int>(i) == index);
    }
    SetCursor(index == wxNOT_FOUND ? wxNullCursor : wxCursor(wxCURSOR_HAND));
    Refresh();
}

void wxCustomStatusBar::OnLeftDown(wxMouseEvent& event)
{
    event.Skip();
    m_pressedField = FindField(event.GetPosition());

    // The tooltip hides the menu that the click opens
    m_hideTooltip = true;
    UnsetToolTip();
}

void wxCustomStatusBar::OnLeftUp(wxMouseEvent& event)
{
    event.Skip();
    const int pressed = m_pressedField;
    m_pressedField = wxNOT_FOUND;
    if (pressed == wxNOT_FOUND || FindField(event.GetPosition()) != pressed) {
        // Press and release must be on the same field
        return;
    }

    // fire an event
    clCommandEvent click_event(wxEVT_STATUSBAR_CLICKED);
    click_event.SetEventObject(this);
    click_event.SetInt(pressed);
    GetEventHandler()->ProcessEvent(click_event);
}

void wxCustomStatusBar::OnLeaveWindow(wxMouseEvent& event)
{
    event.Skip();
    m_hideTooltip = false;
    SetHoveredField(wxNOT_FOUND);
    UnsetToolTip();
}

void wxCustomStatusBar::ClearText()
{
    m_text.clear();
    Refresh();
}

void wxCustomStatusBar::UpdateMainTextField()
{
    // Make sure we draw only when the "art" objects are in sync with the field
    // and with the bar itself
    wxRect mainRect = DoGetMainFieldRect();

    // update the rect
    m_mainText->SetRect(mainRect);
    m_mainText->Cast<wxCustomStatusBarFieldText>()->SetText(GetText());
    m_mainText->Cast<wxCustomStatusBarFieldText>()->SetTooltip(GetText());
}

void wxCustomStatusBar::Finalize()
{
    decltype(m_fields) dyn_width_fields;
    size_t fixed_field_width = 0;
    for (auto field : m_fields) {
        if (field->IsAutoWidth()) {
            dyn_width_fields.push_back(field);
        } else {
            fixed_field_width += field->GetWidth();
        }
    }

    if (dyn_width_fields.empty())
        return; // nothing to be done here

    const int free_width = GetClientRect().GetWidth() - static_cast<int>(fixed_field_width);
    size_t dyn_width = std::max(free_width, 0) / dyn_width_fields.size();
    for (auto field : dyn_width_fields) {
        field->SetAutoWidth(dyn_width);
    }
}

void wxCustomStatusBar::SetText(const wxString& message, int secondsToLive)
{
    if (message.empty()) {
        // passing an empty string suggests that we want to clear the text field completely
        ClearText();
        return;
    }

    if (secondsToLive < 0) {
        secondsToLive = 1; // default to 1 second message
    } else if (secondsToLive == 0) {
        secondsToLive = 5; // this is how forever looks like
    }

    m_text.push_back({message, time(nullptr) + secondsToLive});

    UpdateMainTextField();
}

void wxCustomStatusBar::OnMouseMotion(wxMouseEvent& event)
{
    event.Skip();
    const int index = FindField(event.GetPosition());
    const int old_hovered = m_hoveredField;
    SetHoveredField(index);
    if (old_hovered != m_hoveredField) {
        m_hideTooltip = false;
    }

    const wxString tip_text = (index == wxNOT_FOUND || m_hideTooltip) ? wxString() : m_fields.at(index)->GetTooltip();
    if (GetToolTipText() != tip_text) {
        if (tip_text.empty()) {
            UnsetToolTip();
        } else {
            SetToolTip(tip_text);
        }
    }
}

void wxCustomStatusBar::AnimationClicked(wxCustomStatusBarField* field)
{
    for (size_t i = 0; i < m_fields.size(); ++i) {
        if (m_fields.at(i).get() == field) {
            // fire an event
            clCommandEvent event(wxEVT_STATUSBAR_CLICKED);
            event.SetEventObject(this);
            event.SetInt(i);
            GetEventHandler()->ProcessEvent(event);
            break;
        }
    }
}

void wxCustomStatusBar::SetArt(wxCustomStatusBarArt::Ptr_t art)
{
    this->m_art = art;
    Refresh();
}

wxRect wxCustomStatusBar::DoGetMainFieldRect()
{
    wxRect rect = GetClientRect();
    size_t offset_x = 0;
    for (auto field : m_fields) {
        // Prepare the rect
        if (field.get() == m_mainText.get()) {
            // found the main text field
            break;
        }
        size_t width = field->IsAutoWidth() ? field->GetAutoWidth() : field->GetWidth();
        offset_x += width;
    }

    // Calculate the fields length
    wxRect mainRect(
        offset_x, rect.y, m_mainText->IsAutoWidth() ? m_mainText->GetAutoWidth() : m_mainText->GetWidth(), rect.height);
    return mainRect;
}

void wxCustomStatusBar::OnTimer(wxTimerEvent& event)
{
    event.Skip();

    time_t current_timestamp = time(nullptr);

    // filter expired items from the list and display the back() of the queue
    // find the best text to display
    decltype(m_text) filtered_queue;
    for (const auto& entry : m_text) {
        if (entry.second > current_timestamp) {
            // we keep this entry
            filtered_queue.push_back(entry);
        }
    }
    m_text.swap(filtered_queue);

    // this will use the back of the stack as the display item
    UpdateMainTextField();
}

bool wxCustomStatusBarField::HitTest(const wxPoint& point) const { return m_rect.Contains(point); }

thread_local wxString EMPTY_STRING;
const wxString& wxCustomStatusBar::GetText() const
{
    if (m_text.empty()) {
        return EMPTY_STRING;
    }
    return m_text.back().first;
}
