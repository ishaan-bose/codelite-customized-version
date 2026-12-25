#include "clSashGrabber.h"

#include <algorithm>
#include <wx/cursor.h>
#include <wx/dataview.h>
#include <wx/popupwin.h>
#include <wx/utils.h>

namespace
{
/// Show the cursor that `win` has from SetCursor(), and forget the one from a wxEVT_SET_CURSOR event
void RestoreCursor(wxWindow* win)
{
    if (win && !win->IsBeingDeleted()) {
#ifdef __WXGTK__
        win->GTKUpdateCursor();
#endif
    }
}

constexpr int kToleranceDIP = 4;
constexpr int kWatchInterval = 50;

wxPoint GetScreenPosition(const wxWindow* win, const wxMouseEvent& event)
{
    if (dynamic_cast<const wxDataViewCtrl*>(win)) {
        // The native list counts from the start of its content, also when it is scrolled to the right
        return ::wxGetMousePosition();
    }
    return win->ClientToScreen(event.GetPosition());
}
} // namespace

clSashGrabber::clSashGrabber() { wxEvtHandler::AddFilter(this); }

clSashGrabber::~clSashGrabber() { wxEvtHandler::RemoveFilter(this); }

clSashGrabber& clSashGrabber::Get()
{
    static clSashGrabber grabber;
    return grabber;
}

const wxWindow* clSashGrabber::GetRoot(const wxWindow* win)
{
    while (win && !win->IsTopLevel() && !dynamic_cast<const wxPopupWindow*>(win)) {
        win = win->GetParent();
    }
    return win;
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
    if (m_owners.empty()) {
        // This object lives longer than wxWidgets, the timer must not
        m_watcher.reset();
    }
}

clSashOwner* clSashGrabber::FindOwner(wxWindow* win, const wxPoint& screen_pt, int* orientation) const
{
    // The closest parent wins. A border that is behind a dialog or a popup does not count
    const wxWindow* root = GetRoot(win);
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
        if (w == root) {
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

void clSashGrabber::ResetCursors()
{
    for (const auto& win : m_cursorWindows) {
        RestoreCursor(win.get());
    }
    m_cursorWindows.clear();
}

void clSashGrabber::AddCursorWindow(wxWindow* win)
{
    if (std::find(m_cursorWindows.begin(), m_cursorWindows.end(), win) == m_cursorWindows.end()) {
        m_cursorWindows.push_back(win);
    }
}

void clSashGrabber::SetCursorWindow(wxWindow* win)
{
    if (m_cursorWindow.get() == win) {
        return;
    }
    // wxGTK gives a window its own cursor back when the mouse leaves it. But after a click, GTK sometimes does not tell
    // that the mouse left. The windows inside would then show the cursor of the old window, until the next click
    RestoreCursor(m_cursorWindow.get());
    m_cursorWindow = win;
}

void clSashGrabber::WatchMouse()
{
    if (!m_watcher) {
        m_watcher = std::make_unique<Watcher>();
    }
    if (!m_watcher->IsRunning()) {
        m_watcher->Start(kWatchInterval);
    }
}

void clSashGrabber::CheckMouse()
{
    if (wxWindow::GetCapture()) {
        // Wait for the end of the drag
        return;
    }
    const wxPoint mouse = ::wxGetMousePosition();
    int orientation = 0;
    wxWindow* win = ::wxFindWindowAtPoint(mouse);
    if (!win || !FindOwner(win, mouse, &orientation)) {
        m_watcher->Stop();
        ResetCursors();
        ClearHover();
    }
}

int clSashGrabber::FilterEvent(wxEvent& event)
{
    const wxEventType type = event.GetEventType();
    const bool is_mouse = type == wxEVT_MOTION || type == wxEVT_LEFT_DOWN || type == wxEVT_LEFT_DCLICK;
    if (!is_mouse && type != wxEVT_SET_CURSOR && type != wxEVT_LEAVE_WINDOW && type != wxEVT_CHAR_HOOK &&
        type != wxEVT_KEY_DOWN) {
        return Event_Skip;
    }

    if (m_owners.empty()) {
        return Event_Skip;
    }

    if (type == wxEVT_CHAR_HOOK || type == wxEVT_KEY_DOWN) {
        // wxGTK does not send wxEVT_CHAR_HOOK while the mouse is captured: there, Escape comes only as a key down event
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

    wxPoint screen_pt;
    if (type == wxEVT_SET_CURSOR) {
        // wxWidgets asks the parents too, using their coordinates but the same event object: do not use the position of
        // the event
        screen_pt = ::wxGetMousePosition();
    } else {
        const auto& mouse_event = static_cast<wxMouseEvent&>(event);
        if (type == wxEVT_MOTION && mouse_event.Dragging()) {
            return Event_Skip;
        }
        screen_pt = GetScreenPosition(win, mouse_event);
    }

    if (type == wxEVT_SET_CURSOR) {
        SetCursorWindow(win);
    }

    int orientation = 0;
    clSashOwner* owner = FindOwner(win, screen_pt, &orientation);
    if (!owner) {
        ResetCursors();
        if (type != wxEVT_SET_CURSOR && m_hoverWindow) {
            ClearHover();
        }
        return Event_Skip;
    }
    WatchMouse();

    wxWindow* owner_window = owner->GetSashWindow();
    if (owner_window == win) {
        // The owner handles its own events
        if (type == wxEVT_SET_CURSOR) {
            // It gets the resize cursor too, and all the panes are inside it
            AddCursorWindow(win);
        } else {
            m_hoverWindow = win;
        }
        return Event_Skip;
    }

    if (type == wxEVT_SET_CURSOR) {
        // On GTK, this window keeps the cursor until it gets another mouse event, and the windows inside it that have
        // no cursor of their own show it too. When the mouse enters a pane, GTK sends an "enter" event to all the
        // windows around the mouse, but later only the innermost one gets events: so remember to give the cursor back
        AddCursorWindow(win);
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
    owner_event.SetPosition(owner_window->ScreenToClient(screen_pt));
    owner_window->GetEventHandler()->ProcessEvent(owner_event);
    return Event_Processed;
}
