#include "clDockingManager.h"

#include "globals.h"
#include "ieditor.h"
#include "imanager.h"

#include <algorithm>
#include <wx/wupdlock.h>

namespace
{
/// The user can not make a pane smaller than this (dragging much further closes the pane)
constexpr int kMinPaneWidthDIP = 160;
constexpr int kMinPaneHeightDIP = 90;
/// Keep some space for the editor
constexpr int kMinCenterSizeDIP = 150;

bool IsSideDock(int direction) { return direction == wxAUI_DOCK_LEFT || direction == wxAUI_DOCK_RIGHT; }

bool IsFixedSash(const wxAuiDockUIPart& part)
{
    // same rules as wxAuiManager
    if (part.type == wxAuiDockUIPart::typeDockSizer && part.dock && part.dock->panes.GetCount() == 1 &&
        part.dock->panes.Item(0)->IsFixed()) {
        return true;
    }
    return part.pane && part.pane->IsFixed();
}
} // namespace

wxRect clDockingManager::m_hotRect;

clDockingManager::~clDockingManager() { clSashGrabber::Get().Remove(this); }

void clDockingManager::OnRender(wxAuiManagerEvent& event) { event.Skip(); }

void clDockingManager::SetManagedWindow(wxWindow* managedWnd)
{
    wxAuiManager::SetManagedWindow(managedWnd);
    if (!managedWnd) {
        return;
    }
    // Bound after the base class handlers: ours are called first
    managedWnd->Bind(wxEVT_LEFT_DOWN, &clDockingManager::OnSashLeftDown, this);
    managedWnd->Bind(wxEVT_LEFT_UP, &clDockingManager::OnSashLeftUp, this);
    managedWnd->Bind(wxEVT_LEFT_DCLICK, &clDockingManager::OnSashDClick, this);
    managedWnd->Bind(wxEVT_MOTION, &clDockingManager::OnSashMotion, this);
    managedWnd->Bind(wxEVT_LEAVE_WINDOW, &clDockingManager::OnSashLeave, this);
    managedWnd->Bind(wxEVT_MOUSE_CAPTURE_LOST, &clDockingManager::OnSashCaptureLost, this);
    managedWnd->Bind(wxEVT_SET_CURSOR, &clDockingManager::OnSashCursor, this);
    clSashGrabber::Get().Add(this);
}

bool clDockingManager::IsSashHot(const wxRect& rect) { return !m_hotRect.IsEmpty() && m_hotRect == rect; }

void clDockingManager::SetHotRect(const wxRect& rect)
{
    if (rect == m_hotRect) {
        return;
    }
    const wxRect old_rect = m_hotRect;
    m_hotRect = rect;
    if (!m_frame) {
        return;
    }
    if (!old_rect.IsEmpty()) {
        m_frame->RefreshRect(old_rect);
    }
    if (!rect.IsEmpty()) {
        m_frame->RefreshRect(rect);
    }
}

const wxAuiDockUIPart* clDockingManager::FindSash(const wxPoint& pt) const
{
    const wxAuiDockUIPart* nearest = nullptr;
    const int tolerance = clSashGrabber::GetTolerance(m_frame);
    for (const auto& part : m_uiParts) {
        if ((part.type != wxAuiDockUIPart::typeDockSizer && part.type != wxAuiDockUIPart::typePaneSizer) ||
            IsFixedSash(part)) {
            continue;
        }
        if (part.rect.Contains(pt)) {
            return &part;
        }
        wxRect rect = part.rect;
        if (part.orientation == wxVERTICAL) {
            rect.Inflate(tolerance, 0);
        } else {
            rect.Inflate(0, tolerance);
        }
        if (!nearest && rect.Contains(pt)) {
            nearest = &part;
        }
    }
    return nearest;
}

int clDockingManager::GetSashAt(const wxPoint& pt) const
{
    if (!m_frame) {
        return 0;
    }
    const wxAuiDockUIPart* part = FindSash(pt);
    return part ? part->orientation : 0;
}

wxAuiDockInfo* clDockingManager::FindDock(int direction, int layer, int row)
{
    for (auto& dock : m_docks) {
        if (dock.dock_direction == direction && dock.dock_layer == layer && dock.dock_row == row) {
            return &dock;
        }
    }
    return nullptr;
}

int clDockingManager::GetMaxDockSize(const wxAuiDockInfo& dock) const
{
    const bool is_side = IsSideDock(dock.dock_direction);
    int center = 0;
    for (const auto& d : m_docks) {
        if (d.dock_direction == wxAUI_DOCK_CENTER) {
            center = is_side ? d.rect.GetWidth() : d.rect.GetHeight();
            break;
        }
    }
    return std::max(dock.size, dock.size + center - m_frame->FromDIP(kMinCenterSizeDIP));
}

void clDockingManager::SetDockSize(wxAuiDockInfo& dock, int size)
{
    if (dock.size != size) {
        dock.size = size;
        Update();
    }
}

void clDockingManager::OnSashLeftDown(wxMouseEvent& event)
{
    const wxAuiDockUIPart* sash = FindSash(event.GetPosition());
    if (!sash) {
        event.Skip();
        return;
    }

    SetHotRect(sash->rect);
    if (sash->type == wxAuiDockUIPart::typePaneSizer) {
        // Start the default action, but accept a click which is near the border
        m_currentDragItem = -1;
        m_action = actionResize;
        m_actionPart = const_cast<wxAuiDockUIPart*>(sash);
        m_actionHintRect = wxRect();
        m_actionStart = event.GetPosition();
        m_actionOffset = event.GetPosition() - sash->rect.GetPosition();
        m_frame->CaptureMouse();
        return;
    }

    const wxAuiDockInfo& dock = *sash->dock;
    m_drag = Drag();
    m_drag.active = true;
    m_drag.direction = dock.dock_direction;
    m_drag.layer = dock.dock_layer;
    m_drag.row = dock.dock_row;
    m_drag.start_size = dock.size;
    m_drag.max_size = GetMaxDockSize(dock);
    m_drag.start_pt = event.GetPosition();
    m_drag.start_sash = sash->rect;
    for (size_t i = 0; i < dock.panes.GetCount(); ++i) {
        m_drag.panes.push_back(dock.panes.Item(i)->window);
    }
    m_frame->CaptureMouse();
}

void clDockingManager::OnSashMotion(wxMouseEvent& event)
{
    if (m_drag.active) {
        DragTo(event.GetPosition());
        return;
    }
    event.Skip();
    if (m_action == actionNone) {
        const wxAuiDockUIPart* sash = FindSash(event.GetPosition());
        SetHotRect(sash ? sash->rect : wxRect());
    }
}

void clDockingManager::DragTo(const wxPoint& pt)
{
    const bool is_side = IsSideDock(m_drag.direction);
    int delta = is_side ? pt.x - m_drag.start_pt.x : pt.y - m_drag.start_pt.y;
    if (m_drag.direction == wxAUI_DOCK_RIGHT || m_drag.direction == wxAUI_DOCK_BOTTOM) {
        delta = -delta;
    }

    int min_size = m_frame->FromDIP(is_side ? kMinPaneWidthDIP : kMinPaneHeightDIP);
    if (wxAuiDockInfo* dock = FindDock(m_drag.direction, m_drag.layer, m_drag.row)) {
        min_size = std::max(min_size, dock->min_size);
    }
    // Do not jump if the pane is already smaller
    min_size = std::min(min_size, m_drag.start_size);

    const int wanted = m_drag.start_size + delta;
    if (wanted < min_size / 2) {
        HideDraggedPanes();
        return;
    }

    const int size = std::max(min_size, std::min(wanted, m_drag.max_size));
    if (m_drag.hidden) {
        ShowDraggedPanes(size);
    } else if (wxAuiDockInfo* dock = FindDock(m_drag.direction, m_drag.layer, m_drag.row)) {
        SetDockSize(*dock, size);
    }

    for (const auto& part : m_uiParts) {
        if (part.type == wxAuiDockUIPart::typeDockSizer && part.dock && part.dock->dock_direction == m_drag.direction &&
            part.dock->dock_layer == m_drag.layer && part.dock->dock_row == m_drag.row) {
            SetHotRect(part.rect);
            break;
        }
    }
}

void clDockingManager::HideDraggedPanes()
{
    if (m_drag.hidden) {
        return;
    }
    wxWindowUpdateLocker locker{m_frame};
    m_drag.hidden = true;
    const bool is_side = IsSideDock(m_drag.direction);
    for (wxWindow* win : m_drag.panes) {
        wxAuiPaneInfo& pane = GetPane(win);
        if (!pane.IsOk()) {
            continue;
        }
        // Keep the size from before the drag: the pane uses it when it is opened again
        wxSize size = win->GetSize();
        (is_side ? size.x : size.y) = m_drag.start_size;
        pane.BestSize(size);
        pane.dock_size = m_drag.start_size;
        pane.Hide();
    }
    Update();
    SetHotRect(wxRect());
}

void clDockingManager::ShowDraggedPanes(int size)
{
    wxWindowUpdateLocker locker{m_frame};
    m_drag.hidden = false;
    for (wxWindow* win : m_drag.panes) {
        wxAuiPaneInfo& pane = GetPane(win);
        if (pane.IsOk()) {
            pane.dock_size = size;
            pane.Show();
        }
    }
    Update();
    if (wxAuiDockInfo* dock = FindDock(m_drag.direction, m_drag.layer, m_drag.row)) {
        SetDockSize(*dock, size);
    }
}

void clDockingManager::EndDrag()
{
    const bool closed = m_drag.hidden;
    m_drag = Drag();
    if (m_frame->HasCapture()) {
        m_frame->ReleaseMouse();
    }
    SetHotRect(wxRect());

    // Do not leave the keyboard focus in a pane that was closed
    IEditor* editor = closed ? clGetManager()->GetActiveEditor() : nullptr;
    if (editor) {
        editor->SetActive();
    }
}

void clDockingManager::OnSashLeftUp(wxMouseEvent& event)
{
    if (!m_drag.active) {
        event.Skip();
        return;
    }
    EndDrag();
}

bool clDockingManager::CancelSashDrag()
{
    if (!m_drag.active) {
        return false;
    }
    if (m_drag.hidden) {
        ShowDraggedPanes(m_drag.start_size);
    } else if (wxAuiDockInfo* dock = FindDock(m_drag.direction, m_drag.layer, m_drag.row)) {
        SetDockSize(*dock, m_drag.start_size);
    }
    EndDrag();
    return true;
}

void clDockingManager::OnSashDClick(wxMouseEvent& event)
{
    const wxAuiDockUIPart* sash = FindSash(event.GetPosition());
    if (!sash) {
        event.Skip();
        return;
    }
    if (sash->type != wxAuiDockUIPart::typeDockSizer) {
        return;
    }
    // Same as the sizes of a new CodeLite window
    wxAuiDockInfo& dock = *sash->dock;
    const wxSize client_size = m_frame->GetClientSize();
    const int size = IsSideDock(dock.dock_direction) ? client_size.GetWidth() / 5 : client_size.GetHeight() / 4;
    SetDockSize(dock, std::min(std::max(size, dock.min_size), GetMaxDockSize(dock)));
}

void clDockingManager::OnSashLeave(wxMouseEvent& event)
{
    event.Skip();
    if (!m_drag.active && m_action == actionNone) {
        SetHotRect(wxRect());
    }
}

void clDockingManager::OnSashCaptureLost(wxMouseCaptureLostEvent& event)
{
    if (m_drag.active) {
        CancelSashDrag();
    } else {
        event.Skip();
    }
}

void clDockingManager::OnSashCursor(wxSetCursorEvent& event)
{
    const int orientation = m_drag.active ? (IsSideDock(m_drag.direction) ? wxVERTICAL : wxHORIZONTAL)
                                          : GetSashAt(wxPoint(event.GetX(), event.GetY()));
    if (orientation == 0) {
        event.Skip();
        return;
    }
    event.SetCursor(wxCursor(orientation == wxVERTICAL ? wxCURSOR_SIZEWE : wxCURSOR_SIZENS));
}
