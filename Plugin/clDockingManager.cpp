#include "clDockingManager.h"

#include "Theme/clTheme.hpp"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"

#include <algorithm>
#include <wx/utils.h>
#include <wx/wupdlock.h>

wxDEFINE_EVENT(wxEVT_PANE_MAXIMISED_CHANGED, clCommandEvent);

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

clDockingManager::~clDockingManager()
{
    EventNotifier::Get()->Unbind(wxEVT_INIT_DONE, &clDockingManager::OnInitDone, this);
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &clDockingManager::OnBitmapsUpdated, this);
    clSashGrabber::Get().Remove(this);
}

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
    managedWnd->Bind(wxEVT_SIZE, &clDockingManager::OnFrameSize, this);
    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &clDockingManager::OnInitDone, this);
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &clDockingManager::OnBitmapsUpdated, this);
    m_zoom = clTheme::ScaleDIP(100);
    clSashGrabber::Get().Add(this);
}

void clDockingManager::SetLayoutSize(const wxSize& size)
{
    m_layoutSize = size;
    m_shares.clear();
    if (m_frame) {
        ScalePanes(m_frame->GetClientSize());
    }
}

void clDockingManager::UseBestSizes()
{
    for (auto& dock : m_docks) {
        if (dock.dock_direction == wxAUI_DOCK_CENTER || dock.toolbar || dock.fixed) {
            continue;
        }
        const bool is_side = IsSideDock(dock.dock_direction);
        for (const auto* pane : dock.panes) {
            dock.size = std::max(dock.size, is_side ? pane->best_size.x : pane->best_size.y);
        }
    }
    Update();
}

void clDockingManager::OnInitDone(wxCommandEvent& event)
{
    event.Skip();
    m_canScale = true;
    if (m_frame) {
        ScalePanes(m_frame->GetClientSize());
        Update();
    }
}

void clDockingManager::OnFrameSize(wxSizeEvent& event)
{
    event.Skip();
    if (m_frame && !(m_frame->IsTopLevel() && static_cast<wxTopLevelWindow*>(m_frame)->IsIconized()) &&
        ScalePanes(m_frame->GetClientSize())) {
        // The base class only repeats the last layout: it does not look at the new sizes
        Update();
    }
}

bool clDockingManager::ScalePanes(const wxSize& new_size)
{
    if (m_maximised && !GetPane(m_maximised).IsMaximized()) {
        // It ended without us, for example because another layout was loaded
        EndMaximised();
    }
    if (!m_canScale || m_maximised) {
        return false;
    }

    const wxSize old_size = m_layoutSize;
    if (new_size.x <= 0 || new_size.y <= 0 || new_size == old_size) {
        return false;
    }
    m_layoutSize = new_size;
    if (old_size.x <= 0 || old_size.y <= 0) {
        return false;
    }

    bool changed = false;
    for (const bool sides : {true, false}) {
        const int old_length = sides ? old_size.x : old_size.y;
        const int new_length = sides ? new_size.x : new_size.y;
        const std::vector<wxAuiDockInfo*> docks = GetResizableDocks(sides);
        for (wxAuiDockInfo* resizable_dock : docks) {
            wxAuiDockInfo& dock = *resizable_dock;
            Share& share = m_shares[dock.dock_direction * 10000 + dock.dock_layer * 100 + dock.dock_row];
            if (share.size != dock.size) {
                // The user changed it
                share.share = static_cast<double>(dock.size) / old_length;
            }
            const int min_size = m_frame->FromDIP(sides ? kMinPaneWidthDIP : kMinPaneHeightDIP);
            share.size = std::max(static_cast<int>(share.share * new_length + 0.5), std::min(min_size, dock.size));
            changed = changed || dock.size != share.size;
            dock.size = share.size;
        }
        KeepEditorSpace(docks, new_length);
    }
    return changed;
}

std::vector<wxAuiDockInfo*> clDockingManager::GetResizableDocks(bool sides)
{
    std::vector<wxAuiDockInfo*> docks;
    for (auto& dock : m_docks) {
        if (dock.dock_direction != wxAUI_DOCK_CENTER && IsSideDock(dock.dock_direction) == sides && !dock.toolbar &&
            !dock.fixed && dock.resizable && dock.size > 0 && !dock.panes.IsEmpty()) {
            docks.push_back(&dock);
        }
    }
    return docks;
}

void clDockingManager::KeepEditorSpace(const std::vector<wxAuiDockInfo*>& docks, int length)
{
    int total = 0;
    for (const wxAuiDockInfo* dock : docks) {
        total += dock->size;
    }
    const int available = length - m_frame->FromDIP(kMinCenterSizeDIP);
    if (total <= available || available <= 0) {
        return;
    }
    for (wxAuiDockInfo* dock : docks) {
        dock->size = dock->size * available / total;
        m_shares[dock->dock_direction * 10000 + dock->dock_layer * 100 + dock->dock_row].size = dock->size;
    }
}

void clDockingManager::OnBitmapsUpdated(clCommandEvent& event)
{
    event.Skip();
    const int old_zoom = m_zoom;
    m_zoom = clTheme::ScaleDIP(100);
    for (auto& [_, width] : m_collapsed) {
        width = width * m_zoom / old_zoom;
    }
    ScaleForZoom(old_zoom);
}

void clDockingManager::ScaleForZoom(int zoom)
{
    const int new_zoom = clTheme::ScaleDIP(100);
    if (!m_frame || zoom <= 0 || zoom == new_zoom) {
        return;
    }
    const auto scale = [zoom, new_zoom](int size) { return size > 0 ? size * new_zoom / zoom : size; };
    if (!m_maximised) {
        for (const bool sides : {true, false}) {
            const auto docks = GetResizableDocks(sides);
            for (wxAuiDockInfo* dock : docks) {
                dock->size = scale(dock->size);
            }
            // The window is very small while the program starts. OnInitDone() looks at the space later
            if (m_canScale) {
                const wxSize size = m_frame->GetClientSize();
                KeepEditorSpace(docks, sides ? size.x : size.y);
            }
        }
    }
    // The panes that are hidden now use these when they are shown
    for (size_t i = 0; i < m_panes.GetCount(); ++i) {
        wxAuiPaneInfo& pane = m_panes.Item(i);
        if (!pane.IsResizable() || pane.IsToolbar() || pane.dock_direction == wxAUI_DOCK_CENTER) {
            continue;
        }
        pane.BestSize(scale(pane.best_size.x), scale(pane.best_size.y));
        pane.dock_size = scale(pane.dock_size);
    }
    Update();
}

wxAuiDockInfo* clDockingManager::FindDock(wxWindow* window)
{
    const wxAuiPaneInfo& pane = GetPane(window);
    return pane.IsOk() && pane.IsShown() ? FindDock(pane.dock_direction, pane.dock_layer, pane.dock_row) : nullptr;
}

void clDockingManager::CollapsePane(wxWindow* window, int strip_width)
{
    wxAuiPaneInfo& pane = GetPane(window);
    if (!pane.IsOk()) {
        return;
    }
    wxAuiDockInfo* dock = FindDock(window);
    if (dock && dock->size > strip_width && pane.IsResizable()) {
        m_collapsed[window] = dock->size;
    }
    pane.MinSize(strip_width, -1).BestSize(strip_width, -1).Resizable(false);
    pane.dock_size = strip_width;
    if (dock) {
        dock->size = strip_width;
        dock->min_size = strip_width;
    }
    Update();
}

void clDockingManager::ExpandPane(wxWindow* window, int width)
{
    wxAuiPaneInfo& pane = GetPane(window);
    if (!pane.IsOk()) {
        return;
    }
    auto iter = m_collapsed.find(window);
    if (iter != m_collapsed.end()) {
        width = iter->second;
        m_collapsed.erase(iter);
    }
    pane.MinSize(10, 5).BestSize(width, -1).Resizable(true);
    pane.dock_size = width;
    if (wxAuiDockInfo* dock = FindDock(window)) {
        dock->size = width;
    }
    Update();
}

void clDockingManager::MaximisePane(wxWindow* window, bool maximise)
{
    wxAuiPaneInfo& pane = GetPane(window);
    if (maximise == IsPaneMaximised(window) || !pane.IsOk() || (maximise && !pane.IsShown())) {
        return;
    }
    // The base class hides the other panes, and shows them again later
    if (maximise) {
        m_maximised = window;
        MaximizePane(pane);
        Update();
    } else {
        EndMaximised();
        return;
    }
    clCommandEvent event{wxEVT_PANE_MAXIMISED_CHANGED};
    EventNotifier::Get()->ProcessEvent(event);
}

void clDockingManager::EndMaximised()
{
    if (!m_maximised) {
        return;
    }
    wxAuiPaneInfo& pane = GetPane(m_maximised);
    m_maximised = nullptr;
    if (pane.IsOk() && pane.IsMaximized()) {
        RestorePane(pane);
        Update();
    }
    if (m_frame && ScalePanes(m_frame->GetClientSize())) {
        // The size of the window changed in the meantime
        Update();
    }
    clCommandEvent event{wxEVT_PANE_MAXIMISED_CHANGED};
    EventNotifier::Get()->ProcessEvent(event);
}

void clDockingManager::PrepareToShow(wxAuiManager* aui, wxAuiPaneInfo& pane, bool show)
{
    auto* docking = dynamic_cast<clDockingManager*>(aui);
    if (!docking) {
        return;
    }
    if (docking->m_maximised) {
        const bool is_maximised = pane.window == docking->m_maximised;
        if (show != is_maximised) {
            docking->EndMaximised();
        }
    }
    if (show) {
        docking->LimitHiddenPane(pane);
    }
}

void clDockingManager::LimitHiddenPane(wxAuiPaneInfo& pane)
{
    if (!m_frame || pane.IsShown() || !pane.IsDocked() || pane.dock_direction == wxAUI_DOCK_CENTER) {
        return;
    }
    // The saved size can be too big, for example from a pane that was maximised: it would cover the editor
    const bool is_side = IsSideDock(pane.dock_direction);
    const wxSize client_size = m_frame->GetClientSize();
    const int limit = (is_side ? client_size.x : client_size.y) - m_frame->FromDIP(kMinCenterSizeDIP);
    int& saved_size = is_side ? pane.best_size.x : pane.best_size.y;
    if (limit <= 0 || saved_size <= limit) {
        return;
    }
    // Same as the sizes of a new CodeLite window
    saved_size = is_side ? client_size.x / 5 : client_size.y / 4;
    pane.dock_size = 0;
    if (wxAuiDockInfo* dock = FindDock(pane.dock_direction, pane.dock_layer, pane.dock_row)) {
        if (dock->size > limit) {
            dock->size = saved_size;
        }
    }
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
        m_paneProportions.clear();
        if (sash->dock) {
            for (size_t i = 0; i < sash->dock->panes.GetCount(); ++i) {
                const wxAuiPaneInfo* pane = sash->dock->panes.Item(i);
                m_paneProportions.push_back({pane->window, pane->dock_proportion});
            }
        }
        m_frame->CaptureMouse();
        ShowDragCursor(sash->orientation);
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
    ShowDragCursor(sash->orientation);
}

void clDockingManager::OnSashMotion(wxMouseEvent& event)
{
    if (m_drag.active) {
        if (event.LeftIsDown()) {
            DragTo(event.GetPosition());
        } else {
            // The release of the button was lost
            EndDrag();
        }
        return;
    }
    if (m_action == actionResize && !event.LeftIsDown()) {
        EndPaneDrag();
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
    HideDragCursor();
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

void clDockingManager::EndPaneDrag()
{
    m_action = actionNone;
    m_actionPart = nullptr;
    m_currentDragItem = -1;
    m_paneProportions.clear();
    HideDragCursor();
    if (m_frame->HasCapture()) {
        m_frame->ReleaseMouse();
    }
    SetHotRect(wxRect());
}

void clDockingManager::ShowDragCursor(int orientation)
{
    // During a drag the mouse can be over any window, and each one has its own cursor
    m_hasDragCursor = true;
    ::wxSetCursor(wxCursor(orientation == wxVERTICAL ? wxCURSOR_SIZEWE : wxCURSOR_SIZENS));
}

void clDockingManager::HideDragCursor()
{
    if (m_hasDragCursor) {
        m_hasDragCursor = false;
        ::wxSetCursor(wxNullCursor);
    }
}

void clDockingManager::OnSashLeftUp(wxMouseEvent& event)
{
    if (!m_drag.active) {
        m_paneProportions.clear();
        HideDragCursor();
        event.Skip();
        return;
    }
    EndDrag();
}

bool clDockingManager::CancelSashDrag()
{
    if (!m_drag.active && m_action == actionResize && !m_paneProportions.empty()) {
        for (const auto& [window, proportion] : m_paneProportions) {
            wxAuiPaneInfo& pane = GetPane(window);
            if (pane.IsOk()) {
                pane.dock_proportion = proportion;
            }
        }
        EndPaneDrag();
        Update();
        return true;
    }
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
        m_paneProportions.clear();
        HideDragCursor();
        event.Skip();
    }
}

void clDockingManager::OnSashCursor(wxSetCursorEvent& event)
{
    auto* win = wxDynamicCast(event.GetEventObject(), wxWindow);
    if (win && clSashGrabber::GetRoot(win) != clSashGrabber::GetRoot(m_frame)) {
        // wxWidgets asks the parents of a dialog or of a popup too. The borders that are behind it do not count
        return;
    }
    const int orientation = m_drag.active ? (IsSideDock(m_drag.direction) ? wxVERTICAL : wxHORIZONTAL)
                                          : GetSashAt(wxPoint(event.GetX(), event.GetY()));
    if (orientation == 0) {
        event.Skip();
        return;
    }
    event.SetCursor(wxCursor(orientation == wxVERTICAL ? wxCURSOR_SIZEWE : wxCURSOR_SIZENS));
}
