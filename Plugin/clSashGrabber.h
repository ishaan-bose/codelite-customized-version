#pragma once

#include "codelite_exports.h"

#include <memory>
#include <vector>
#include <wx/event.h>
#include <wx/eventfilter.h>
#include <wx/gdicmn.h>
#include <wx/timer.h>
#include <wx/weakref.h>
#include <wx/window.h>

/// Implemented by an object that has borders which the user can drag (for example: a splitter window).
class WXDLLIMPEXP_SDK clSashOwner
{
public:
    virtual ~clSashOwner() = default;

    /// The window that owns the borders, i.e. the one that handles the mouse events of the drag
    virtual wxWindow* GetSashWindow() const = 0;

    /// Return the border orientation (wxVERTICAL for a border that moves left and right, wxHORIZONTAL for a border that
    /// moves up and down) or 0 if the point (in client coordinates of GetSashWindow()) is not on, or near, a border
    virtual int GetSashAt(const wxPoint& pt) const = 0;

    /// Stop an active drag and restore the original position. Return false if there is no active drag
    virtual bool CancelSashDrag() = 0;
};

/// Makes thin borders easy to grab.
///
/// A border is only a few pixels wide, and the windows on both sides of it get the mouse events next to it. This filter
/// passes mouse events that are slightly off the border to the window that owns the border, so the windows below the
/// mouse never see them.
class WXDLLIMPEXP_SDK clSashGrabber : public wxEventFilter
{
public:
    static clSashGrabber& Get();

    void Add(clSashOwner* owner);
    void Remove(clSashOwner* owner);

    /// The dialog, frame or popup that has `win`
    static const wxWindow* GetRoot(const wxWindow* win);

    /// How far (in pixels) from the border the mouse can be and still grab it
    static int GetTolerance(const wxWindow* win);

    int FilterEvent(wxEvent& event) override;

private:
    clSashGrabber();
    ~clSashGrabber() override;

    clSashOwner* FindOwner(wxWindow* win, const wxPoint& screen_pt, int* orientation) const;
    void ClearHover();
    /// Give the windows that got the resize cursor their own cursor back
    void ResetCursors();
    /// Remember a window that shows the resize cursor
    void AddCursorWindow(wxWindow* win);
    /// Called when wxWidgets chooses the cursor of `win`: only the window under the mouse may have a temporary cursor
    void SetCursorWindow(wxWindow* win);
    void WatchMouse();
    /// Called by the timer: is the mouse still near a border?
    void CheckMouse();

    class Watcher : public wxTimer
    {
        void Notify() override { clSashGrabber::Get().CheckMouse(); }
    };

    std::vector<clSashOwner*> m_owners;
    /// The window that got a mouse event from us, and should be told when the mouse leaves its border
    wxWeakRef<wxWindow> m_hoverWindow;
    /// The windows that show the resize cursor because of us, or because they own the border
    std::vector<wxWeakRef<wxWindow>> m_cursorWindows;
    /// The last window that was asked for its cursor
    wxWeakRef<wxWindow> m_cursorWindow;
    std::unique_ptr<Watcher> m_watcher;
};
