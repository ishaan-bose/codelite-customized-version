//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// Copyright            : (C) 2015 Eran Ifrah
// File name            : clDockingManager.h
//
// -------------------------------------------------------------------------
// A
//              _____           _      _     _ _
//             /  __ \         | |    | |   (_) |
//             | /  \/ ___   __| | ___| |    _| |_ ___
//             | |    / _ \ / _  |/ _ \ |   | | __/ _ )
//             | \__/\ (_) | (_| |  __/ |___| | ||  __/
//              \____/\___/ \__,_|\___\_____/_|\__\___|
//
//                                                  F i l e
//
//    This program is free software; you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation; either version 2 of the License, or
//    (at your option) any later version.
//
//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Notebook.h"
#include "clSashGrabber.h"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <map>
#include <vector>
#include <wx/aui/framemanager.h>

/// The docking manager of the main window. The borders between the panes are easy to grab, a pane that is dragged to a
/// very small size is closed (dragging back opens it), and a double click on a border restores the default size.
class WXDLLIMPEXP_SDK clDockingManager : public wxAuiManager, public clSashOwner
{
protected:
    void OnRender(wxAuiManagerEvent& event);

public:
    clDockingManager() = default;
    ~clDockingManager() override;

    void SetManagedWindow(wxWindow* managedWnd);

    /// Make the pane (at the left or the right) `strip_width` wide. Its border can not be dragged until ExpandPane()
    void CollapsePane(wxWindow* window, int strip_width);
    /// Give the pane the width that it had before CollapsePane(), or `width` if that one is not known
    void ExpandPane(wxWindow* window, int width);

    /// Give the pane the space of the editors too, or give the space back
    void MaximisePane(wxWindow* window, bool maximise);
    bool IsPaneMaximised(wxWindow* window) const { return m_maximised && m_maximised == window; }
    /// Show all the panes again, if one is maximised
    void EndMaximised();
    /// Call this before `pane` is shown or hidden. A maximised pane hides all the others, the editor too: this state
    /// must end before the maximised pane is hidden, or before another pane is shown
    static void PrepareToShow(wxAuiManager* aui, wxAuiPaneInfo& pane, bool show);

    /// The size of the window that the sizes of the panes belong to. The panes keep their share of the window
    wxSize GetLayoutSize() const { return m_layoutSize; }
    void SetLayoutSize(const wxSize& size);

    /// The sizes of the panes belong to `zoom` (in percent). Change them to the zoom that the program has now
    void ScaleForZoom(int zoom);

    /// Give every pane its best size. A new pane gets at most a part of the window, and the window is very small while
    /// the program starts
    void UseBestSizes();

    /// Should this border be painted as "the mouse is on it"?
    static bool IsSashHot(const wxRect& rect);

    // clSashOwner
    wxWindow* GetSashWindow() const override { return m_frame; }
    int GetSashAt(const wxPoint& pt) const override;
    bool CancelSashDrag() override;

private:
    struct Drag {
        bool active = false;
        bool hidden = false;
        int direction = 0;
        int layer = 0;
        int row = 0;
        int start_size = 0;
        int max_size = 0;
        wxPoint start_pt;
        wxRect start_sash;
        std::vector<wxWindow*> panes;
    };

    const wxAuiDockUIPart* FindSash(const wxPoint& pt) const;
    wxAuiDockInfo* FindDock(int direction, int layer, int row);
    /// Make sure that a hidden pane does not cover the editor when it is shown
    void LimitHiddenPane(wxAuiPaneInfo& pane);
    void SetDockSize(wxAuiDockInfo& dock, int size);
    int GetMaxDockSize(const wxAuiDockInfo& dock) const;
    void DragTo(const wxPoint& pt);
    void HideDraggedPanes();
    void ShowDraggedPanes(int size);
    void EndDrag();
    /// The drag of the border between two panes of the same dock. The base class does the work
    void EndPaneDrag();
    void ShowDragCursor(int orientation);
    void HideDragCursor();
    void SetHotRect(const wxRect& rect);
    wxAuiDockInfo* FindDock(wxWindow* window);
    /// Return true if the size of a pane changed
    bool ScalePanes(const wxSize& new_size);
    void OnFrameSize(wxSizeEvent& event);
    void OnInitDone(wxCommandEvent& event);
    void OnBitmapsUpdated(clCommandEvent& event);
    /// Docks that the user can resize, at the sides or at the top and the bottom
    std::vector<wxAuiDockInfo*> GetResizableDocks(bool sides);
    /// Make the docks smaller when they leave no space for the editor
    void KeepEditorSpace(const std::vector<wxAuiDockInfo*>& docks, int length);

    void OnSashLeftDown(wxMouseEvent& event);
    void OnSashLeftUp(wxMouseEvent& event);
    void OnSashDClick(wxMouseEvent& event);
    void OnSashMotion(wxMouseEvent& event);
    void OnSashLeave(wxMouseEvent& event);
    void OnSashCaptureLost(wxMouseCaptureLostEvent& event);
    void OnSashCursor(wxSetCursorEvent& event);

    /// The share is not calculated from the size again and again: that would add up the rounding
    struct Share {
        int size = 0;
        double share = 0.0;
    };

    Drag m_drag;
    std::vector<std::pair<wxWindow*, int>> m_paneProportions; // before the drag of a border between two panes
    bool m_hasDragCursor = false;
    wxSize m_layoutSize;                  // The size of the window that the sizes of the panes belong to
    int m_zoom = 100;                     // The zoom that the sizes of the panes belong to
    bool m_canScale = false;              // The window has several temporary sizes while the program starts
    std::map<int, Share> m_shares;        // by the place of the dock
    std::map<wxWindow*, int> m_collapsed; // the width before CollapsePane()
    wxWindow* m_maximised = nullptr;
    static wxRect m_hotRect;
};

/// Sent by EventNotifier: a pane was maximised, or the panes got their normal sizes back
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_PANE_MAXIMISED_CHANGED, clCommandEvent);
