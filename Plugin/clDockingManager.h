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
#include "codelite_exports.h"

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
    void SetDockSize(wxAuiDockInfo& dock, int size);
    int GetMaxDockSize(const wxAuiDockInfo& dock) const;
    void DragTo(const wxPoint& pt);
    void HideDraggedPanes();
    void ShowDraggedPanes(int size);
    void EndDrag();
    void SetHotRect(const wxRect& rect);

    void OnSashLeftDown(wxMouseEvent& event);
    void OnSashLeftUp(wxMouseEvent& event);
    void OnSashDClick(wxMouseEvent& event);
    void OnSashMotion(wxMouseEvent& event);
    void OnSashLeave(wxMouseEvent& event);
    void OnSashCaptureLost(wxMouseCaptureLostEvent& event);
    void OnSashCursor(wxSetCursorEvent& event);

    Drag m_drag;
    static wxRect m_hotRect;
};
