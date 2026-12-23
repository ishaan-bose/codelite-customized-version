#include "clTabCtrlHandler.hpp"

#if wxCHECK_VERSION(3, 3, 0)

#include "Notebook.h"
#include "Theme/clTheme.hpp"
#include "aui/clAuiBook.hpp"
#include "aui/clTabArt.hpp"
#include "editor_config.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace
{
constexpr int kNear = 12;           // a press this near to a tab counts as a press on it
constexpr int kDragDistance = 5;    // a smaller movement is a click
constexpr int kTabBarTolerance = 8; // above and below the tabs, while dragging
constexpr int kEdgePercent = 30;    // a drop this near to an edge of the editor splits it
constexpr int kScrollInterval = 150;

wxRect ToScreen(const wxWindow* window, const wxRect& rect)
{
    return wxRect(window->ClientToScreen(rect.GetPosition()), rect.GetSize());
}
} // namespace

clTabCtrlHandler::clTabCtrlHandler(clAuiBook* book, wxAuiTabCtrl* tabs)
    : m_book(book)
    , m_tabs(tabs)
{
    // Bound after the handlers of wxAuiTabCtrl: ours are called first
    m_tabs->Bind(wxEVT_LEFT_DOWN, &clTabCtrlHandler::OnLeftDown, this);
    m_tabs->Bind(wxEVT_LEFT_UP, &clTabCtrlHandler::OnLeftUp, this);
    m_tabs->Bind(wxEVT_LEFT_DCLICK, &clTabCtrlHandler::OnLeftDClick, this);
    m_tabs->Bind(wxEVT_MOTION, &clTabCtrlHandler::OnMotion, this);
    m_tabs->Bind(wxEVT_MIDDLE_DOWN, &clTabCtrlHandler::OnMiddle, this);
    m_tabs->Bind(wxEVT_MIDDLE_UP, &clTabCtrlHandler::OnMiddle, this);
    m_tabs->Bind(wxEVT_RIGHT_DOWN, &clTabCtrlHandler::OnRightDown, this);
    m_tabs->Bind(wxEVT_MOUSEWHEEL, &clTabCtrlHandler::OnWheel, this);
    m_tabs->Bind(wxEVT_MOUSE_CAPTURE_LOST, &clTabCtrlHandler::OnCaptureLost, this);
    m_timer.SetOwner(this);
    Bind(wxEVT_TIMER, &clTabCtrlHandler::OnTimer, this);
}

clTabCtrlHandler::~clTabCtrlHandler()
{
    if (m_dragging) {
        wxEvtHandler::RemoveFilter(this);
    }
}

wxWindow* clTabCtrlHandler::FindPage(const wxPoint& pt) const
{
    if (const auto hit = m_tabs->TabHitTest(pt)) {
        return hit.window;
    }
    if (m_tabs->ButtonHitTest(pt)) {
        return nullptr;
    }
    wxWindow* nearest = nullptr;
    int nearest_distance = clTheme::Scale(kNear) + 1;
    for (size_t i = m_tabs->GetTabOffset(); i < m_tabs->GetPageCount(); ++i) {
        const wxRect& rect = m_tabs->GetPage(i).rect;
        if (rect.IsEmpty()) {
            continue;
        }
        const int distance = std::max({rect.x - pt.x, pt.x - rect.GetRight(), 0});
        if (distance < nearest_distance) {
            nearest = m_tabs->GetPage(i).window;
            nearest_distance = distance;
        }
    }
    return nearest;
}

void clTabCtrlHandler::HideToolTip()
{
#if wxUSE_TOOLTIPS
    m_tabs->UnsetToolTip();
#endif
}

void clTabCtrlHandler::OnLeftDown(wxMouseEvent& event)
{
    event.Skip();
    HideToolTip();
    m_pressedAt = event.GetPosition();
    m_page = FindPage(m_pressedAt);
    if (m_page && !m_tabs->TabHitTest(m_pressedAt)) {
        // Just beside the tab: wxAuiTabCtrl does not see this as a click on it
        const int index = m_book->FindPage(m_page);
        if (index != wxNOT_FOUND && m_book->GetSelection() != index) {
            m_book->SetSelection(index);
        }
    }
}

void clTabCtrlHandler::OnLeftUp(wxMouseEvent& event)
{
    if (m_dragging) {
        EndDrag(true);
        return;
    }

    event.Skip();
    wxWindow* page = m_page;
    m_page = nullptr;
    const wxAuiTabContainerButton* button = m_tabs->ButtonHitTest(event.GetPosition());
    if (!button || !(button->curState & wxAUI_BUTTON_STATE_PRESSED)) {
        return;
    }

    const int id = button->id;
    if (id == clTabArt::BUTTON_MORE || id == clTabArt::BUTTON_MAXIMISE || id == clTabArt::BUTTON_CLOSE_PANEL) {
        m_book->CallAfter(&clAuiBook::OnPanelButton, id);
        return;
    }

    const int index = page ? m_book->FindPage(page) : wxNOT_FOUND;
    if (id == wxAUI_BUTTON_CLOSE && index != wxNOT_FOUND && m_book->IsPinned(index)) {
        // The pin of a pinned tab does not close the file. The release outside of the button resets its state
        event.SetPosition(wxPoint(-1000, -1000));
        m_book->CallAfter(&clAuiBook::PinWindow, page, false);
    }
}

void clTabCtrlHandler::OnLeftDClick(wxMouseEvent& event)
{
    if (m_tabs->ButtonHitTest(event.GetPosition())) {
        event.Skip();
        return;
    }
    wxWindow* page = FindPage(event.GetPosition());
    if (!page) {
        event.Skip();
        return;
    }
    wxBookCtrlEvent dclick(wxEVT_BOOK_TAB_DCLICKED);
    dclick.SetEventObject(m_book);
    dclick.SetSelection(m_book->FindPage(page));
    m_book->GetEventHandler()->AddPendingEvent(dclick);
}

void clTabCtrlHandler::OnMotion(wxMouseEvent& event)
{
    if (!m_page || !event.LeftIsDown()) {
        event.Skip();
        return;
    }
    if (!m_dragging) {
        const wxPoint moved = event.GetPosition() - m_pressedAt;
        const int distance = clTheme::Scale(kDragDistance);
        if ((std::abs(moved.x) <= distance && std::abs(moved.y) <= distance) || !m_book->CanDragTabs() ||
            m_book->FindPage(m_page) == wxNOT_FOUND) {
            // The event is not skipped: wxAuiTabCtrl would start its own drag
            return;
        }
        StartDrag();
    }
    UpdateDrag();
}

void clTabCtrlHandler::OnMiddle(wxMouseEvent& event)
{
    HideToolTip();
    const auto hit = m_tabs->TabHitTest(event.GetPosition());
    if (hit && m_book->IsPinned(m_book->FindPage(hit.window))) {
        // A pinned tab is not closed by accident
        return;
    }
    event.Skip();
}

void clTabCtrlHandler::OnRightDown(wxMouseEvent& event)
{
    event.Skip();
    HideToolTip();
}

void clTabCtrlHandler::OnWheel(wxMouseEvent& event)
{
    if (event.GetWheelRotation() == 0 || m_dragging) {
        return;
    }
    const bool forward = (event.GetWheelRotation() < 0) == (event.GetWheelAxis() == wxMOUSE_WHEEL_VERTICAL);
    if (EditorConfigST::Get()->GetOptions()->IsMouseScrollSwitchTabs()) {
        m_book->SelectNextTab(m_tabs, forward);
    } else {
        m_book->ScrollTabs(m_tabs, forward);
    }
}

void clTabCtrlHandler::OnCaptureLost(wxMouseCaptureLostEvent& event)
{
    event.Skip();
    m_page = nullptr;
    if (m_dragging) {
        EndDrag(false);
    }
}

void clTabCtrlHandler::StartDrag()
{
    m_dragging = true;
    HideToolTip();
    wxEvtHandler::AddFilter(this);
    m_hint = std::make_unique<clDropHint>(wxGetTopLevelParent(m_book));
    m_guard.Reset();
    m_timer.Start(kScrollInterval);
}

void clTabCtrlHandler::UpdateDrag()
{
    const wxPoint mouse = ::wxGetMousePosition();
    m_target = FindTarget(mouse);

    const int index = m_tabs->GetIdxFromWindow(m_page);
    if (index == wxNOT_FOUND) {
        EndDrag(false);
        return;
    }
    const wxAuiNotebookPage& page = m_tabs->GetPage(index);
    m_hint->ShowLabel(
        mouse, page.caption, page.bitmap.IsOk() ? page.bitmap.GetBitmapFor(m_tabs) : wxBitmap(wxNullBitmap));

    if (m_target.hint.IsEmpty()) {
        m_hint->HideTarget();
    } else if (m_target.kind == clTabDropTarget::Kind::kTabs) {
        m_hint->ShowLine(m_target.hint);
    } else {
        m_hint->ShowArea(m_target.hint);
    }
    m_tabs->SetCursor(m_target.kind == clTabDropTarget::Kind::kNone ? wxCursor(wxCURSOR_NO_ENTRY)
                                                                    : wxCursor(wxCURSOR_ARROW));
}

void clTabCtrlHandler::EndDrag(bool drop)
{
    m_dragging = false;
    m_timer.Stop();
    m_hint.reset();
    wxEvtHandler::RemoveFilter(this);
    m_tabs->SetCursor(wxCursor(wxCURSOR_ARROW));

    wxWindow* page = m_page;
    m_page = nullptr;

    // Let wxAuiTabCtrl release the mouse and forget the click
    wxMouseEvent release(wxEVT_LEFT_UP);
    release.SetEventObject(m_tabs);
    release.SetPosition(wxPoint(-1000, -1000));
    m_tabs->ProcessWindowEventLocally(release);

    if (drop && m_target.kind != clTabDropTarget::Kind::kNone) {
        // The drop can delete the tab control, and this object with it
        m_book->CallAfter(&clAuiBook::DropTab, page, m_target);
    }
}

void clTabCtrlHandler::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_dragging && m_guard.IsReleaseLost()) {
        EndDrag(false);
        return;
    }
    if (m_dragging) {
        ScrollTabs(::wxGetMousePosition());
        UpdateDrag();
    }
}

int clTabCtrlHandler::FilterEvent(wxEvent& event)
{
    const wxEventType type = event.GetEventType();
    if ((type == wxEVT_CHAR_HOOK || type == wxEVT_KEY_DOWN) &&
        static_cast<wxKeyEvent&>(event).GetKeyCode() == WXK_ESCAPE) {
        CallAfter([this]() {
            if (m_dragging) {
                EndDrag(false);
            }
        });
        return Event_Processed;
    }
    return Event_Skip;
}

clTabDropTarget clTabCtrlHandler::FindTargetInTabs(wxAuiTabCtrl* tabs, const wxPoint& mouse) const
{
    clTabDropTarget target;
    target.kind = clTabDropTarget::Kind::kTabs;
    target.tabs = tabs;

    const int x = tabs->ScreenToClient(mouse).x;
    int index = static_cast<int>(tabs->GetTabOffset());
    const int count = static_cast<int>(tabs->GetPageCount());
    int line = 0;
    for (; index < count; ++index) {
        const wxRect& rect = tabs->GetPage(index).rect;
        if (rect.IsEmpty()) {
            continue;
        }
        line = rect.x;
        if (x < rect.x + rect.width / 2) {
            break;
        }
        line = rect.GetRight() + 1;
    }

    // The pinned tabs stay together, at the left
    const int pinned = tabs->GetFirstTabOfKind(wxAuiTabKind::Normal);
    const bool is_pinned = m_book->IsPinned(m_book->FindPage(m_page));
    const int allowed = is_pinned ? std::min(index, pinned) : std::max(index, pinned);
    if (allowed != index && allowed <= count) {
        index = allowed;
        line = index < count ? tabs->GetPage(index).rect.x : tabs->GetPage(count - 1).rect.GetRight() + 1;
    }

    const int width = clTheme::Get(clThemeSize::kAccentLine);
    line = std::clamp(line - width / 2, 0, std::max(0, tabs->GetClientSize().x - width));
    target.index = index;
    target.hint = ToScreen(tabs, wxRect(line, 0, width, tabs->GetClientSize().y));
    return target;
}

clTabDropTarget clTabCtrlHandler::FindTarget(const wxPoint& mouse) const
{
    const auto all_tabs = m_book->GetAllTabCtrls();
    for (wxAuiTabCtrl* tabs : all_tabs) {
        wxRect rect = tabs->GetScreenRect();
        rect.Inflate(0, clTheme::Scale(kTabBarTolerance));
        if (rect.Contains(mouse)) {
            return FindTargetInTabs(tabs, mouse);
        }
    }

    clTabDropTarget target;
    for (wxAuiTabCtrl* tabs : all_tabs) {
        const int active = tabs->GetActivePage();
        if (active == wxNOT_FOUND) {
            continue;
        }
        const wxRect rect = tabs->GetPage(active).window->GetScreenRect();
        if (!rect.Contains(mouse) || rect.IsEmpty()) {
            continue;
        }
        target.tabs = tabs;
        target.hint = rect;

        const int x = (mouse.x - rect.x) * 100 / rect.width;
        const int y = (mouse.y - rect.y) * 100 / rect.height;
        const std::array<int, 4> distances = {x, 100 - x, y, 100 - y};
        const auto nearest = std::min_element(distances.begin(), distances.end()) - distances.begin();
        const bool same_group = tabs == m_tabs;
        if (distances[nearest] < kEdgePercent && !(same_group && tabs->GetPageCount() < 2)) {
            constexpr std::array<wxDirection, 4> directions = {wxLEFT, wxRIGHT, wxTOP, wxBOTTOM};
            target.kind = clTabDropTarget::Kind::kSplit;
            target.direction = directions[nearest];
            if (target.direction == wxLEFT || target.direction == wxRIGHT) {
                target.hint.width /= 2;
                target.hint.x += target.direction == wxRIGHT ? rect.width - target.hint.width : 0;
            } else {
                target.hint.height /= 2;
                target.hint.y += target.direction == wxBOTTOM ? rect.height - target.hint.height : 0;
            }
        } else if (same_group) {
            // The middle of its own group: nothing changes
            target = clTabDropTarget();
        } else {
            target.kind = clTabDropTarget::Kind::kGroup;
        }
        break;
    }
    return target;
}

void clTabCtrlHandler::ScrollTabs(const wxPoint& mouse)
{
    for (wxAuiTabCtrl* tabs : m_book->GetAllTabCtrls()) {
        const wxRect rect = tabs->GetScreenRect();
        if (!rect.Contains(mouse)) {
            continue;
        }
        const int margin = clTheme::Get(clThemeSize::kButton) * 3 / 2;
        if (mouse.x < rect.x + margin) {
            m_book->ScrollTabs(tabs, false);
        } else if (mouse.x > rect.GetRight() - margin) {
            m_book->ScrollTabs(tabs, true);
        }
        return;
    }
}

#endif // wxCHECK_VERSION(3, 3, 0)
