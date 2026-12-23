#pragma once

#include <wx/version.h>

#if wxCHECK_VERSION(3, 3, 0)

#include "aui/clDropHint.hpp"
#include "clDragGuard.hpp"

#include <memory>
#include <wx/aui/auibook.h>
#include <wx/clntdata.h>
#include <wx/eventfilter.h>
#include <wx/timer.h>

class clAuiBook;

/// Where a tab goes when it is dropped
struct clTabDropTarget {
    enum class Kind {
        kNone,  // not allowed: the tab stays where it is
        kTabs,  // between two tabs of `tabs`, at `index`
        kGroup, // the group of `tabs`, at the end
        kSplit, // a new group, at the `direction` side of the group of `tabs`
    };
    Kind kind = Kind::kNone;
    wxAuiTabCtrl* tabs = nullptr;
    int index = wxNOT_FOUND;
    wxDirection direction = wxRIGHT;
    wxRect hint; // on the screen
};

/// The mouse on the tabs of one group. wxAuiNotebook has its own drag, but it gives no feedback until the mouse is at
/// the edge of the window. This class handles the mouse before wxAuiNotebook does. It is the client object of the tab
/// control, which deletes it.
class clTabCtrlHandler : public wxClientData, public wxEvtHandler, public wxEventFilter
{
public:
    clTabCtrlHandler(clAuiBook* book, wxAuiTabCtrl* tabs);
    ~clTabCtrlHandler() override;

private:
    void OnLeftDown(wxMouseEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    void OnLeftDClick(wxMouseEvent& event);
    void OnMotion(wxMouseEvent& event);
    void OnMiddle(wxMouseEvent& event);
    void OnRightDown(wxMouseEvent& event);
    void OnWheel(wxMouseEvent& event);
    void OnCaptureLost(wxMouseCaptureLostEvent& event);
    void OnTimer(wxTimerEvent& event);
    /// Esc cancels the drag, wherever the keyboard focus is
    int FilterEvent(wxEvent& event) override;

    /// The tab at `pt`, or the one that is very near. nullptr: none
    wxWindow* FindPage(const wxPoint& pt) const;
    void HideToolTip();
    void StartDrag();
    void UpdateDrag();
    void EndDrag(bool drop);
    clTabDropTarget FindTarget(const wxPoint& mouse) const;
    clTabDropTarget FindTargetInTabs(wxAuiTabCtrl* tabs, const wxPoint& mouse) const;
    void ScrollTabs(const wxPoint& mouse);

    clAuiBook* m_book = nullptr;
    wxAuiTabCtrl* m_tabs = nullptr;
    wxWindow* m_page = nullptr; // the tab that was pressed
    wxPoint m_pressedAt;
    bool m_dragging = false;
    clTabDropTarget m_target;
    std::unique_ptr<clDropHint> m_hint;
    wxTimer m_timer;
    clDragGuard m_guard;
};

#endif // wxCHECK_VERSION(3, 3, 0)
