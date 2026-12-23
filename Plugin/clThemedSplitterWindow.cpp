#include "clThemedSplitterWindow.h"

#include "clSystemSettings.h"
#include "cl_config.h"
#include "drawingutils.h"
#include "event_notifier.h"

#include <algorithm>
#include <wx/dcbuffer.h>

namespace
{
/// The smallest size of each side that the user can choose
constexpr int kMinSideSizeDIP = 60;
constexpr double kRatioScale = 10000.0;
} // namespace

clThemedSplitterWindow::clThemedSplitterWindow(
    wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style, const wxString& name)
{
    Create(parent, id, pos, size, style);
}

clThemedSplitterWindow::~clThemedSplitterWindow() { clSashGrabber::Get().Remove(this); }

bool clThemedSplitterWindow::Create(
    wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style, const wxString& name)
{
    style = wxSP_LIVE_UPDATE;
#ifdef __WXMSW__
    if (clSystemSettings::IsDark()) {
        style |= wxSP_BORDER;
    } else {
        style |= wxBORDER_THEME;
    }
#endif
    if (!wxSplitterWindow::Create(parent, id, pos, size, style, name)) {
        return false;
    }
    clSashGrabber::Get().Add(this);
    Bind(wxEVT_SIZE, &clThemedSplitterWindow::OnSizeRatio, this);
    Bind(wxEVT_LEFT_DOWN, &clThemedSplitterWindow::OnDragStart, this);
    Bind(wxEVT_LEFT_UP, &clThemedSplitterWindow::OnDragEnd, this);
    Bind(wxEVT_MOTION, &clThemedSplitterWindow::OnDragMotion, this);
    return true;
}

double clThemedSplitterWindow::GetRatio() const
{
    const int size = GetWindowSize();
    return size > 0 ? static_cast<double>(m_sashPosition) / size : 0;
}

void clThemedSplitterWindow::ApplyRatio(double ratio)
{
    if (!IsSplit() || ratio <= 0 || GetWindowSize() <= 0) {
        return;
    }
    SetSashPosition(wxRound(GetWindowSize() * ratio));
}

void clThemedSplitterWindow::SetSashRatio(double ratio, const wxString& config_name)
{
    m_defaultRatio = ratio;
    m_configName = config_name;
    m_pendingRatio = ratio;
    if (!m_configName.empty()) {
        const double saved = clConfig::Get().Read("splitter/" + m_configName, 0) / kRatioScale;
        if (saved > 0.02 && saved < 0.98) {
            m_pendingRatio = saved;
        }
    }
    SetSashGravity(ratio);
    ApplyRatio(m_pendingRatio);
}

void clThemedSplitterWindow::SaveRatio()
{
    if (!m_configName.empty() && IsSplit()) {
        clConfig::Get().Write("splitter/" + m_configName, wxRound(GetRatio() * kRatioScale));
    }
}

void clThemedSplitterWindow::OnSizeRatio(wxSizeEvent& event)
{
    event.Skip();
    if (m_pendingRatio > 0 && IsSplit()) {
        // Until the user moves the border, keep the requested proportion
        CallAfter([this]() { ApplyRatio(m_pendingRatio); });
    }
}

void clThemedSplitterWindow::OnDragStart(wxMouseEvent& event)
{
    event.Skip();
    if (m_defaultRatio <= 0 && SashHitTest(event.GetX(), event.GetY())) {
        // Remember the original position, a double click restores it
        m_defaultRatio = GetRatio();
    }
}

void clThemedSplitterWindow::OnDragEnd(wxMouseEvent& event)
{
    event.Skip();
    if (m_dragMode != wxSPLIT_DRAG_DRAGGING) {
        return;
    }
    CallAfter([this]() {
        const wxPoint pt = ScreenToClient(::wxGetMousePosition());
        SetSashHot(GetSashAt(pt) != 0);
        if (m_pendingRatio > 0) {
            m_pendingRatio = GetRatio();
        }
        SaveRatio();
    });
}

void clThemedSplitterWindow::OnDragMotion(wxMouseEvent& event)
{
    if (m_dragMode != wxSPLIT_DRAG_DRAGGING || event.LeftIsDown()) {
        event.Skip();
        return;
    }
    // The release of the button was lost: keep the border where it is
    m_dragMode = wxSPLIT_DRAG_NONE;
    if (HasCapture()) {
        ReleaseMouse();
    }
    SetCursor(wxNullCursor);
    SetSashHot(false);
    if (m_pendingRatio > 0) {
        m_pendingRatio = GetRatio();
    }
    SaveRatio();
}

int clThemedSplitterWindow::GetSashAt(const wxPoint& pt) const
{
    if (!m_windowTwo || m_sashPosition == 0 || !IsShownOnScreen() || !GetClientRect().Contains(pt)) {
        return 0;
    }
    const int pos = m_splitMode == wxSPLIT_VERTICAL ? pt.x : pt.y;
    const int tolerance = clSashGrabber::GetTolerance(this);
    if (pos < m_sashPosition - tolerance || pos >= m_sashPosition + GetSashSize() + tolerance) {
        return 0;
    }
    return m_splitMode == wxSPLIT_VERTICAL ? wxVERTICAL : wxHORIZONTAL;
}

bool clThemedSplitterWindow::SashHitTest(int x, int y) { return GetSashAt(wxPoint(x, y)) != 0; }

int clThemedSplitterWindow::OnSashPositionChanging(int newSashPosition)
{
    // Never let a side disappear: there is no way to get it back
    const int size = GetWindowSize();
    const int min_size = std::max(1, std::min(FromDIP(kMinSideSizeDIP), size / 3));
    newSashPosition = std::min(newSashPosition, size - GetSashSize() - min_size);
    newSashPosition = std::max(newSashPosition, min_size);
    return wxSplitterWindow::OnSashPositionChanging(newSashPosition);
}

void clThemedSplitterWindow::OnDoubleClickSash(int x, int y)
{
    if (!SashHitTest(x, y)) {
        return;
    }
    // Do not call the base class: it closes one of the sides
    ApplyRatio(m_defaultRatio > 0 ? m_defaultRatio : 0.5);
    if (m_pendingRatio > 0) {
        m_pendingRatio = m_defaultRatio;
    }
    SaveRatio();
}

bool clThemedSplitterWindow::CancelSashDrag()
{
    if (m_dragMode != wxSPLIT_DRAG_DRAGGING) {
        return false;
    }
    m_dragMode = wxSPLIT_DRAG_NONE;
    if (HasCapture()) {
        ReleaseMouse();
    }
    SetSashPosition(m_sashStart);
    SetSashHot(false);
    SetCursor(wxNullCursor);
    return true;
}

void clThemedSplitterWindow::SetSashHot(bool hot)
{
    if (m_isSashHot != hot) {
        m_isSashHot = hot;
        Refresh();
    }
}

void clThemedSplitterWindow::OnEnterSash()
{
    wxSplitterWindow::OnEnterSash();
    SetSashHot(true);
}

void clThemedSplitterWindow::OnLeaveSash()
{
    wxSplitterWindow::OnLeaveSash();
    SetSashHot(false);
}
