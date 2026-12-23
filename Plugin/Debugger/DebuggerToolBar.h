#pragma once

#include "clToolBar.h"
#include "codelite_exports.h"

#include <wx/frame.h>
#include <wx/minifram.h>
#include <wx/panel.h>
#include <wx/popupwin.h>

/// The handle at the left side of the debugger toolbar, drag it to move the toolbar
class WXDLLIMPEXP_SDK Gripper : public wxPanel
{
    wxPoint m_offset;
    bool m_moved = false;

protected:
    void OnLeftDown(wxMouseEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    void OnLeftDClick(wxMouseEvent& event);
    void OnMotion(wxMouseEvent& event);
    void OnPaint(wxPaintEvent& event);
    void OnCaptureLost(wxMouseCaptureLostEvent& event);

public:
    Gripper(wxWindow* parent);
    ~Gripper() override = default;
};

/// A small toolbar that floats over the editor. The user can move it, but only inside its parent window.
class WXDLLIMPEXP_SDK DebuggerToolBar : public wxPanel
{
    clToolBarGeneric* m_tb = nullptr;
    Gripper* m_gripper = nullptr;

    void OnParentSize(wxSizeEvent& event);
    void RestorePosition();

public:
    DebuggerToolBar(wxWindow* parent);
    ~DebuggerToolBar() override;
    bool Show(bool show = true) override;

    /// Move the toolbar near `pt` (in parent coordinates): it stays inside the parent, and snaps to its edges
    void MoveInsideParent(wxPoint pt);
    /// Remember the current position
    void SavePosition();
    /// Back to the default position: top, center
    void ResetPosition();
};

