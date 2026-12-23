#include "clSashGrabber.h"

#include <algorithm>
#include <wx/cursor.h>

namespace
{
constexpr int kToleranceDIP = 4;
} // namespace

clSashGrabber::clSashGrabber() { wxEvtHandler::AddFilter(this); }

clSashGrabber::~clSashGrabber() { wxEvtHandler::RemoveFilter(this); }

clSashGrabber& clSashGrabber::Get()
{
    static clSashGrabber grabber;
    return grabber;
}

int clSashGrabber::GetTolerance(const wxWindow* win) { return wxWindow::FromDIP(kToleranceDIP, win); }

void clSashGrabber::Add(clSashOwner* owner)
{
    if (std::find(m_owners.begin(), m_owners.end(), owner) == m_owners.end()) {
        m_owners.push_back(owner);
    }
}

void clSashGrabber::Remove(clSashOwner* owner)
{
    m_owners.erase(std::remove(m_owners.begin(), m_owners.end(), owner), m_owners.end());
}

clSashOwner* clSashGrabber::FindOwner(wxWindow* win, const wxPoint& screen_pt, int* orientation) const
{
    // The closest parent wins
    for (wxWindow* w = win; w; w = w->GetParent()) {
        for (clSashOwner* owner : m_owners) {
            if (owner->GetSashWindow() != w) {
                continue;
            }
            *orientation = owner->GetSashAt(w->ScreenToClient(screen_pt));
            if (*orientation != 0) {
                return owner;
            }
        }
        if (w->IsTopLevel()) {
            break;
        }
    }
    return nullptr;
}

void clSashGrabber::ClearHover()
{
    wxWindow* win = m_hoverWindow.get();
    m_hoverWindow = nullptr;
    if (win && !win->IsBeingDeleted()) {
        wxMouseEvent leave(wxEVT_LEAVE_WINDOW);
        leave.SetEventObject(win);
        leave.SetPosition(win->ScreenToClient(::wxGetMousePosition()));
        win->GetEventHandler()->ProcessEvent(leave);
    }
}

int clSashGrabber::FilterEvent(wxEvent& event)
{
    const wxEventType type = event.GetEventType();
    const bool is_mouse = type == wxEVT_MOTION || type == wxEVT_LEFT_DOWN || type == wxEVT_LEFT_DCLICK;
    if (!is_mouse && type != wxEVT_SET_CURSOR && type != wxEVT_LEAVE_WINDOW && type != wxEVT_CHAR_HOOK) {
        return Event_Skip;
    }

    if (m_owners.empty()) {
        return Event_Skip;
    }

    if (type == wxEVT_CHAR_HOOK) {
        if (static_cast<wxKeyEvent&>(event).GetKeyCode() == WXK_ESCAPE && wxWindow::GetCapture()) {
            // An owner may go away while we loop
            const auto owners = m_owners;
            if (std::any_of(owners.begin(), owners.end(), [](clSashOwner* owner) { return owner->CancelSashDrag(); })) {
                return Event_Processed;
            }
        }
        return Event_Skip;
    }

    auto* win = wxDynamicCast(event.GetEventObject(), wxWindow);
    if (!win || wxWindow::GetCapture()) {
        // During a drag, all the events belong to the window that captured the mouse
        return Event_Skip;
    }

    if (type == wxEVT_LEAVE_WINDOW) {
        if (m_hoverWindow && m_hoverWindow.get() != win) {
            ClearHover();
        }
        return Event_Skip;
    }

    wxPoint pt;
    if (type == wxEVT_SET_CURSOR) {
        const auto& cursor_event = static_cast<wxSetCursorEvent&>(event);
        pt = wxPoint(cursor_event.GetX(), cursor_event.GetY());
        if (!win->GetClientRect().Contains(pt)) {
            // The event is passed to the parents too, using their coordinates
            return Event_Skip;
        }
    } else {
        const auto& mouse_event = static_cast<wxMouseEvent&>(event);
        if (type == wxEVT_MOTION && mouse_event.Dragging()) {
            return Event_Skip;
        }
        pt = mouse_event.GetPosition();
    }

    int orientation = 0;
    clSashOwner* owner = FindOwner(win, win->ClientToScreen(pt), &orientation);
    if (!owner) {
        if (type != wxEVT_SET_CURSOR && m_hoverWindow) {
            ClearHover();
        }
        return Event_Skip;
    }

    wxWindow* owner_window = owner->GetSashWindow();
    if (owner_window == win) {
        // The owner handles its own events
        if (type != wxEVT_SET_CURSOR) {
            m_hoverWindow = win;
        }
        return Event_Skip;
    }

    if (type == wxEVT_SET_CURSOR) {
        static_cast<wxSetCursorEvent&>(event).SetCursor(
            wxCursor(orientation == wxVERTICAL ? wxCURSOR_SIZEWE : wxCURSOR_SIZENS));
        return Event_Processed;
    }

    if (m_hoverWindow.get() != owner_window) {
        ClearHover();
        m_hoverWindow = owner_window;
    }

    wxMouseEvent owner_event(static_cast<wxMouseEvent&>(event));
    owner_event.SetEventObject(owner_window);
    owner_event.SetId(owner_window->GetId());
    owner_event.SetPosition(owner_window->ScreenToClient(win->ClientToScreen(pt)));
    owner_window->GetEventHandler()->ProcessEvent(owner_event);
    return Event_Processed;
}
