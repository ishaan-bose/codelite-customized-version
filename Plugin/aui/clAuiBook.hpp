#pragma once

#include "JSON.h"
#include "aui/clTabArt.hpp"
#include "clTabHistory.h"
#include "clTabRenderer.h"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <unordered_map>
#include <vector>
#include <wx/aui/auibook.h>
#include <wx/colour.h>

struct clTabDropTarget;

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverloaded-virtual"
#endif

class WXDLLIMPEXP_SDK clAuiBook : public wxAuiNotebook
{
public:
    clAuiBook(wxWindow* parent,
              wxWindowID id,
              const wxPoint& pos = wxDefaultPosition,
              const wxSize& size = wxDefaultSize,
              long style = 0);
    ~clAuiBook() override;

    /// Fills the provided vector with info for all current tabs
    size_t GetAllTabs(clTabInfo::Vec_t& tabs);

    /// Returns the tab history object
    clTabHistory::Ptr_t GetHistory() const { return m_history; }

    /// Moves the currently active page to the specified index
    void MoveActivePage(int newIndex);

    int SetSelection(size_t newPage) override;
    int ChangeSelection(size_t n) override;
    wxBorder GetDefaultBorder() const override;

    /// Enable or disable events fired from the book
    void EnableEvents(bool b);

    bool AreEventsEnabled() const { return m_eventsEnabled; }

    /// Removes pages from history that are no longer present in the book
    void UpdateHistory();

    /// Sets whether the tabs are allowed to have close buttons
    void SetCanHaveCloseButton(bool b) { m_canHaveCloseButton = b; }

    int GetPageIndex(const wxString& name) const;
    int GetPageIndex(wxWindow* win) const;

    /// Deletes a page. If notify is true, triggers closing/closed events.
    bool DeletePage(size_t index, bool notify = true);

    /// Removes a page. If notify is true, triggers closing/closed events.
    bool RemovePage(size_t index, bool notify = true);

    int GetPageBitmapIndex(size_t n) const;

    /// The tabs go to the top or to the bottom (wxLEFT is the same as wxTOP, and wxRIGHT is the same as wxBOTTOM)
    void SetTabDirection(wxDirection d);

    /// What the tab of `page` shows besides its label and its icon
    clTabState GetTabState(const wxWindow* page) const;
    void SetTabState(const wxWindow* page, const clTabState& state);

    /// A hidden tab takes no space. It is visible again when its page is selected
    void HideTab(const wxWindow* page, bool hide);

    /// A pinned tab stays at the left of the others, and is not closed by accident
    bool IsPinned(int index) const;
    void PinWindow(wxWindow* page, bool pin);

    /// The pages in the order of their tabs on the screen, group after group. (The index of a page is the order in
    /// which it was opened)
    std::vector<wxWindow*> GetPagesInDisplayOrder();
    /// The same, but only the group of tabs that has `page`
    std::vector<wxWindow*> GetPagesOfGroup(const wxWindow* page);

    /// Move the tab of `page` to the right of the one of `other`, also when that one is in another group
    void PlaceTabAfter(wxWindow* page, wxWindow* other);
    /// Move the current tab one place to the right or to the left, in its group
    void MoveCurrentTab(bool right);

    /// Move `page` to a new group, at the `direction` side of its present group
    void SplitWithNeighbour(wxWindow* page, wxDirection direction);

    /// Buttons at the right of the tabs (clTabArt::BUTTON_...). A click sends wxEVT_BOOK_PANEL_BUTTON, with the button
    /// in GetInt()
    void SetPanelButtons(const std::vector<int>& buttons);
    /// Changes only the icon of clTabArt::BUTTON_MAXIMISE
    void SetMaximised(bool maximised);
    bool IsMaximised() const { return m_maximised; }

    // Used by clTabCtrlHandler
    bool CanDragTabs() const;
    void SelectNextTab(wxAuiTabCtrl* tabs, bool forward);
    static void ScrollTabs(wxAuiTabCtrl* tabs, bool forward);
    void DropTab(wxWindow* page, const clTabDropTarget& target);
    void OnPanelButton(int button);

    bool DeleteAllPages() override;
    void OnInternalIdle() override;
    void SetWindowStyleFlag(long style) override;

    /// Applies the CodeLite tab art to the specified AuiNotebook.
    /// @param book The notebook to update
    /// @param outlineColour The colour of the line of the current tab. If not valid, it is the accent colour. Used with
    /// wxWidgets 3.3 and later only
    /// @param followTheme When true (wxWidgets 3.3 and later), the art replaces itself when the theme or the settings
    /// of the editor change. Pass false if the caller updates the art by itself (the outline colour is then the one of
    /// the caller)
    static void ApplyTabArt(wxAuiNotebook* book, const wxColour& outlineColour = wxNullColour, bool followTheme = true);

    static void ApplyTabArtSimple(wxAuiNotebook* book);

protected:
    void OnPageClosed(wxAuiNotebookEvent& event);
    void OnPageClosing(wxAuiNotebookEvent& event);
    void OnPageChanged(wxAuiNotebookEvent& event);
    void OnPageChanging(wxAuiNotebookEvent& event);
    void OnPageRightDown(wxAuiNotebookEvent& event);
    void OnTabAreaDoubleClick(wxAuiNotebookEvent& event);
    void OnPreferences(clCommandEvent& event);
    void OnEditorConfig(wxCommandEvent& event);

    void UpdatePreferences();
    /// Call UpdatePreferences() once, after the pending events. The colours and the editor settings usually change
    /// together, and updating the art is expensive
    void ScheduleUpdatePreferences();
    void SetBookArt();
    wxWindow* DoRemovePage(size_t page) override;

private:
    void PrepareTabCtrls();
    void AddPanelButtons(wxAuiTabCtrl* tabs);
    void RefreshTabs();
    void RevealTab(const wxWindow* page);
    wxWindow* GetVisiblePage(wxAuiTabCtrl* tabs) const;
    wxWindow* GetNeighbour(wxAuiTabCtrl* tabs, wxWindow* page) const;
    void MoveToGroup(wxWindow* page, wxAuiTabCtrl* source, wxAuiTabCtrl* target, int index);

    std::unordered_map<const wxWindow*, clTabState> m_tabStates;
    std::vector<int> m_panelButtons;
    bool m_maximised{false};
    clTabHistory::Ptr_t m_history;
    bool m_eventsEnabled{true};
    bool m_canHaveCloseButton{false};
    bool m_updatePreferencesPending{false};
};

class WXDLLIMPEXP_SDK clAuiBookEventsDisabler
{
public:
    clAuiBookEventsDisabler(clAuiBook* book)
        : m_book(book)
    {
        if (m_book) {
            m_oldState = m_book->AreEventsEnabled();
            m_book->EnableEvents(false);
        }
    }
    ~clAuiBookEventsDisabler()
    {
        if (m_book) {
            m_book->EnableEvents(m_oldState);
        }
    }

private:
    clAuiBook* m_book = nullptr;
    bool m_oldState = true;
};

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
