#pragma once

// clang-format off
#include "clDragGuard.hpp"
#include "aui/clDropHint.hpp"
#include "cl_defs.h"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <wx/aui/auibar.h>
#include <wx/bitmap.h>
#include <wx/control.h>
#include <wx/eventfilter.h>
#include <wx/panel.h>
#include <wx/settings.h>
#include <wx/simplebook.h>
#include <wx/sizer.h>
#include <wx/toolbar.h>
#include <wx/weakref.h>
#include <wx/timer.h>
// clang-format on

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

using ActionButtonCallbackPtr = std::shared_ptr<std::function<void()>>;

#if USE_NATIVETOOLBAR
struct LongClientData : wxObject {
    long m_data = wxNOT_FOUND;
    LongClientData(long l)
        : m_data(l)
    {
    }
    ~LongClientData() override {}
};

class SideBarToolBar : public wxToolBar
{
public:
    SideBarToolBar(wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style);
    size_t GetToolCount() const { return this->GetToolsCount(); }
    wxToolBarToolBase* FindToolByIndex(size_t pos) { return GetToolByPos(pos); }
    void SetUserData(wxToolBarToolBase* tool, long data)
    {
        LongClientData* cd = new LongClientData(data);
        tool->SetClientData(cd);
    }
    long GetUserData(wxToolBarToolBase* tool)
    {
        LongClientData* cd = reinterpret_cast<LongClientData*>(tool->GetClientData());
        return cd->m_data;
    }
    wxToolBarToolBase* FindTool(int tool_id)
    {
        for (size_t i = 0; i < GetToolsCount(); ++i) {
            auto tool = GetToolByPos(i);
            if (tool->GetId() == tool_id) {
                return tool;
            }
        }
        return nullptr;
    }
};
#else
using SideBarToolBar = wxAuiToolBar;
#endif

struct clSideBarToolData {
    wxString data;
};

struct ActionButtonData {
    wxString bmpname_;
    wxString tooltip_;
    wxString action_name_;
    ActionButtonCallbackPtr callback_;
};

class WXDLLIMPEXP_SDK SideBarToolBarContainer : public wxControl
{
public:
    SideBarToolBarContainer(wxWindow* parent, int orientation, long tb_style);
    ~SideBarToolBarContainer() override = default;

    SideBarToolBar* GetToolBar() { return m_toolbar; }
    SideBarToolBar* GetButtonsToolBar() { return m_buttonsBar; }

    std::optional<ActionButtonData> GetActionButtonData(int tool_id)
    {
        if (!m_actions.contains(tool_id)) {
            return std::nullopt;
        }
        return m_actions.find(tool_id)->second;
    }

    void RemoveActionButtonData(int tool_id) { m_actions.erase(tool_id); }

    void SetActionButtonData(int tool_id, ActionButtonData action_data)
    {
        m_actions.erase(tool_id);
        m_actions.insert({tool_id, std::move(action_data)});
    }

    std::optional<clSideBarToolData> GetToolData(int tool_id)
    {
        if (!m_toolsData.contains(tool_id)) {
            return std::nullopt;
        }
        return m_toolsData.find(tool_id)->second;
    }

    void SetToolData(int tool_id, clSideBarToolData d)
    {
        m_toolsData.erase(tool_id);
        m_toolsData.insert({tool_id, std::move(d)});
    }

private:
    SideBarToolBar* m_toolbar{nullptr};
    SideBarToolBar* m_buttonsBar{nullptr};
    std::unordered_map<int, ActionButtonData> m_actions;
    std::unordered_map<int, clSideBarToolData> m_toolsData;
};

class WXDLLIMPEXP_SDK clSideBarCtrl : public wxControl, public wxEventFilter
{
public:
    clSideBarCtrl(wxWindow* parent,
                  wxWindowID id = wxID_ANY,
                  const wxPoint& pos = wxDefaultPosition,
                  const wxSize& size = wxDefaultSize,
                  long style = 0);
    ~clSideBarCtrl() override;

    /// Return the toolbar
    SideBarToolBar* GetToolBar()
    {
        if (m_buttonsBar) {
            return m_buttonsBar->GetToolBar();
        }
        return nullptr;
    }

    /// Book API
    void AddPage(wxWindow* page, const wxString& label, const wxString& bmpname, bool selected = false);

    void AddActionButton(const wxString& bmpname, const wxString& tooltip, ActionButtonCallbackPtr func);
    void AddActionButton(const wxString& bmpname,
                         const wxString& tooltip,
                         const wxString& action_name,
                         ActionButtonCallbackPtr func);
    void UpdateActionButtonTooltip(const wxString& action_name);
    void RemoveActionButton(const wxString& action_name);

    /// Move page identified by `label` to a new position
    void MovePageToIndex(const wxString& label, int new_pos);

    /// Put the pages in the order in which they were added
    void ResetOrder();

    /// Show a number on the icon of the page: 0 for nothing, -1 for a dot
    void SetBadge(const wxString& label, int count);
    /// The same, for the side bar that has the page now
    static void SetPageBadge(const wxString& label, int count);

    /// Show only the icons. Sends wxEVT_SIDEBAR_COLLAPSED: the owner changes the width
    void SetCollapsed(bool collapsed);
    bool IsCollapsed() const { return m_collapsed; }

    /// The width of the icons
    int GetStripWidth() const;

    /// The other side bar. An icon can be dragged to it, or to `edge` of the window when it is hidden. The owner of
    /// this one gets wxEVT_SIDEBAR_PAGE_DRAGGED_OUT and moves the page
    void SetOtherSideBar(clSideBarCtrl* other, wxDirection edge);

    /// return the number of pages in the control
    size_t GetPageCount() const;

    /// return page by index
    wxWindow* GetPage(size_t pos) const;

    /// return page by its label
    wxWindow* GetPage(const wxString& label) const;

    /// return page label
    wxString GetPageText(size_t pos) const;

    /// return the page bitmap
    wxString GetPageBitmap(size_t pos) const;

    /// Set the page bitmap
    void SetPageBitmap(size_t pos, const wxString& bmp);

    /// Remove page (this does not delete it)
    void RemovePage(size_t pos);

    /// Delete page
    void DeletePage(size_t pos);

    /// Change selection and fire an event
    void SetSelection(size_t pos);

    /// Change selection - no event is fired
    void ChangeSelection(size_t pos);

    /// return the current selection
    int GetSelection() const;

    /// Return the page position
    int GetPageIndex(wxWindow* page) const;

    /// Return the page position
    int GetPageIndex(const wxString& label) const;

    /// place the buttons position (top, left, right or bottom)
    void SetButtonPosition(wxDirection direction);

    void Realize();

protected:
    /// Return the page position
    int SimpleBookGetPageIndex(wxWindow* page) const;
    void DoRemovePage(size_t pos, bool delete_it);
    void PlaceButtons();
    void OnSize(wxSizeEvent& event);
    void AddTool(const wxString& label, const wxString& bmpname, size_t book_index);
    void OnDPIChangedEvent(wxDPIChangedEvent& event);
    void OnBitmapsUpdated(clCommandEvent& event);
    void OnContextMenu(
#if USE_NATIVETOOLBAR
        wxCommandEvent& event
#else
        wxAuiToolBarEvent& event
#endif
    );

    const clSideBarToolData* GetToolData(long id) const;
    /// add tool data, return its unique ID
    long AddToolData(clSideBarToolData data);
    void DeleteToolData(long id);
    void ClearAllToolData();
    /// Call this when a page is shown
    void UpdatePageSizes();
    void MSWUpdateToolbarBitmaps(int new_selection, int old_selection);
    int GetToolIdForBookPos(int book_index) const;
    void ApplyBadges();

    // The mouse on the icons
    void OnToolLeftDown(wxMouseEvent& event);
    void OnToolLeftUp(wxMouseEvent& event);
    void OnToolMotion(wxMouseEvent& event);
    void OnToolCaptureLost(wxMouseCaptureLostEvent& event);
    void OnDragTimer(wxTimerEvent& event);
    /// Esc cancels a drag
    int FilterEvent(wxEvent& event) override;
    void UpdateDrag();
    void EndDrag(bool drop);
    /// Where a page goes when it is dropped at `mouse`, and the rectangle that shows it. wxNOT_FOUND: not on the icons
    int FindDropIndex(const wxPoint& mouse, wxRect* line) const;
    wxRect GetToolRectOnScreen(size_t index) const;
    /// Where the other side bar will be, when it is hidden now
    wxRect GetHiddenBarRect() const;

private:
    SideBarToolBarContainer* m_buttonsBar{nullptr};
    wxSimplebook* m_book{nullptr};
    wxDirection m_buttonsPosition{wxLEFT};
    wxBoxSizer* m_mainSizer{nullptr};
    std::unordered_map<long, clSideBarToolData> m_toolDataMap;
    int m_selectedToolId{wxNOT_FOUND};
    std::vector<wxString> m_defaultOrder; // the labels, in the order of AddPage()
    std::unordered_map<wxString, int> m_badges;
    bool m_collapsed{false};
    std::set<wxWindow*> m_pagesWithOldSizes; // the zoom changed while they were hidden

    wxString m_pressedLabel;
    wxPoint m_pressedAt;
    bool m_dragging{false};
    std::unique_ptr<clDropHint> m_hint;
    wxTimer m_dragTimer;
    clDragGuard m_dragGuard;
    wxWeakRef<clSideBarCtrl> m_other;
    wxDirection m_otherEdge{wxRIGHT};
};

wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_SIDEBAR_SELECTION_CHANGED, clCommandEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_SIDEBAR_CONTEXT_MENU, clContextMenuEvent);
/// Sent to the control. IsSelected(): is it collapsed?
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_SIDEBAR_COLLAPSED, clCommandEvent);
/// The strip with the icons can have another width now, see GetStripWidth(): the zoom changed
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_SIDEBAR_STRIP_RESIZED, clCommandEvent);
/// Sent to the control. GetString(): the label of the page. GetInt(): the new index in the other side bar
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_SIDEBAR_PAGE_DRAGGED_OUT, clCommandEvent);
