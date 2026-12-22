#include "clAuiBook.hpp"

#include "ColoursAndFontsManager.h"
#include "Notebook.h" // For the book events.
#include "Theme/clTheme.hpp"
#include "aui/clAuiFlatTabArt.hpp"
#include "aui/clTabArt.hpp"
#include "aui/clTabCtrlHandler.hpp"
#include "clSystemSettings.h"
#include "editor_config.h"
#include "event_notifier.h"
#include "globals.h"

#include <algorithm>
#include <memory>
#include <vector>
#include <wx/aui/tabart.h>
#include <wx/wupdlock.h>

#ifdef __WXGTK__
static constexpr size_t X_SPACER = 15;
#else
static constexpr size_t X_SPACER = 10;
#endif

// Configurable via Settings -> Preferences -> Tabs
namespace
{
int NotebookFlagsToAuiBookStyle(long style_flags, NotebookStyle style, wxAuiNotebookOption option)
{
    if (style_flags & style) {
        return option;
    } else {
        return 0;
    }
}
} // namespace

clAuiBook::clAuiBook(wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style)
{
    long aui_book_style = 0;
    aui_book_style |= NotebookFlagsToAuiBookStyle(style, kNotebook_BottomTabs, wxAUI_NB_BOTTOM);
    aui_book_style |= NotebookFlagsToAuiBookStyle(style, kNotebook_ShowFileListButton, wxAUI_NB_WINDOWLIST_BUTTON);
    aui_book_style |= NotebookFlagsToAuiBookStyle(
        style,
        static_cast<NotebookStyle>(kNotebook_ShowFileListButton | kNotebook_ShowScrollButtons),
        wxAUI_NB_SCROLL_BUTTONS);
    aui_book_style |=
        NotebookFlagsToAuiBookStyle(style, kNotebook_CloseButtonOnActiveTab, wxAUI_NB_CLOSE_ON_ACTIVE_TAB);
    aui_book_style |=
        NotebookFlagsToAuiBookStyle(style, kNotebook_MouseMiddleClickClosesTab, wxAUI_NB_MIDDLE_CLICK_CLOSE);
    aui_book_style |= NotebookFlagsToAuiBookStyle(style, kNotebook_FixedWidth, wxAUI_NB_TAB_FIXED_WIDTH);
    aui_book_style |= NotebookFlagsToAuiBookStyle(style, kNotebook_AllowDnD, wxAUI_NB_TAB_MOVE);
    aui_book_style |= NotebookFlagsToAuiBookStyle(style, kNotebook_AllowDnD, wxAUI_NB_TAB_SPLIT);
    if ((aui_book_style & wxAUI_NB_BOTTOM) == 0) {
        aui_book_style |= wxAUI_NB_TOP;
    }
    wxAuiNotebook::Create(parent, id, pos, size, aui_book_style);
    SetBookArt();

    wxFont font = clTabRenderer::GetTabFont(false);
    SetFont(font);
    SetMeasuringFont(font);
    SetNormalFont(font);
    SetSelectedFont(font);

    m_history = std::make_shared<clTabHistory>();
    Bind(wxEVT_AUINOTEBOOK_PAGE_CHANGING, &clAuiBook::OnPageChanging, this);
    Bind(wxEVT_AUINOTEBOOK_PAGE_CHANGED, &clAuiBook::OnPageChanged, this);
    Bind(wxEVT_AUINOTEBOOK_PAGE_CLOSE, &clAuiBook::OnPageClosing, this);
    Bind(wxEVT_AUINOTEBOOK_PAGE_CLOSED, &clAuiBook::OnPageClosed, this);
    Bind(wxEVT_AUINOTEBOOK_TAB_RIGHT_UP, &clAuiBook::OnPageRightDown, this);
    Bind(wxEVT_AUINOTEBOOK_BG_DCLICK, &clAuiBook::OnTabAreaDoubleClick, this);
    EventNotifier::Get()->Bind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clAuiBook::OnPreferences, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &clAuiBook::OnEditorConfig, this);
    CallAfter(&clAuiBook::UpdatePreferences);
}

clAuiBook::~clAuiBook()
{
    Unbind(wxEVT_AUINOTEBOOK_PAGE_CHANGING, &clAuiBook::OnPageChanging, this);
    Unbind(wxEVT_AUINOTEBOOK_PAGE_CHANGED, &clAuiBook::OnPageChanged, this);
    Unbind(wxEVT_AUINOTEBOOK_PAGE_CLOSE, &clAuiBook::OnPageClosing, this);
    Unbind(wxEVT_AUINOTEBOOK_PAGE_CLOSED, &clAuiBook::OnPageClosed, this);
    Unbind(wxEVT_AUINOTEBOOK_TAB_RIGHT_UP, &clAuiBook::OnPageRightDown, this);
    Unbind(wxEVT_AUINOTEBOOK_BG_DCLICK, &clAuiBook::OnTabAreaDoubleClick, this);
    EventNotifier::Get()->Unbind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clAuiBook::OnPreferences, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &clAuiBook::OnEditorConfig, this);
}

size_t clAuiBook::GetAllTabs(clTabInfo::Vec_t& tabs)
{
    size_t count = GetPageCount();
    tabs.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        clTabInfo::Ptr_t info(new clTabInfo(nullptr, 0, GetPage(i), GetPageText(i), wxNOT_FOUND));
        tabs.emplace_back(info);
    }
    return tabs.size();
}

void clAuiBook::MoveActivePage(int newIndex)
{
    // freeze the UI
    wxWindowUpdateLocker locker{this};

    // no events while we are doing the tab movement
    clAuiBookEventsDisabler disabler{this};

    int cursel = GetSelection();
    CHECK_COND_RET(cursel != wxNOT_FOUND);

    wxWindow* page = GetCurrentPage();
    CHECK_PTR_RET(page);

    wxString label = GetPageText(cursel);
    wxBitmap bmp = GetPageBitmap(cursel);
    const wxString tooltip = GetPageToolTip(cursel);
    const clTabState state = GetTabState(page);
    const bool pinned = IsPinned(cursel);
    if (RemovePage(cursel, false)) {
        InsertPage(newIndex, page, label, true, bmp);
        SetPageToolTip(FindPage(page), tooltip);
        SetTabState(page, state);
        PinWindow(page, pinned);
    }
}

int clAuiBook::SetSelection(size_t newPage)
{
    size_t res = wxAuiNotebook::SetSelection(newPage);
    m_history->Push(GetCurrentPage());
    return res;
}

int clAuiBook::ChangeSelection(size_t n)
{
    size_t res = wxAuiNotebook::ChangeSelection(n);
    RevealTab(GetCurrentPage());
    m_history->Push(GetCurrentPage());
    return res;
}

wxBorder clAuiBook::GetDefaultBorder() const { return wxBORDER_NONE; }

void clAuiBook::OnPageClosed(wxAuiNotebookEvent& event)
{
    event.Skip();
    if (!m_eventsEnabled) {
        return;
    }
    // Ensure that the history contains only existing tabs
    std::vector<wxWindow*> windows;
    size_t count = GetPageCount();
    windows.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        windows.emplace_back(GetPage(i));
    }
    m_history->Compact(windows, false);

    wxBookCtrlEvent event_closed(wxEVT_BOOK_PAGE_CLOSED);
    event_closed.SetEventObject(this);
    GetEventHandler()->AddPendingEvent(event_closed);
}

void clAuiBook::OnPageChanged(wxAuiNotebookEvent& event)
{
    wxUnusedVar(event);
    RevealTab(GetCurrentPage());
    if (!m_eventsEnabled) {
        return;
    }

    // Get the new selection and move it to the top of the hisotry list
    wxWindow* win = GetCurrentPage();
    CHECK_PTR_RET(win);

    m_history->Pop(win);
    m_history->Push(win);

    // Send an event
    wxBookCtrlEvent changed_event(wxEVT_BOOK_PAGE_CHANGED);
    changed_event.SetEventObject(this);
    changed_event.SetSelection(GetSelection());
    GetEventHandler()->AddPendingEvent(changed_event);
}

void clAuiBook::OnPageChanging(wxAuiNotebookEvent& event)
{
    if (!m_eventsEnabled) {
        // Allow changing
        event.Skip();
        return;
    }

    // wrap this event with our own event
    wxBookCtrlEvent event_changing(wxEVT_BOOK_PAGE_CHANGING);
    event_changing.SetEventObject(this);
    event_changing.SetSelection(event.GetSelection());
    event_changing.SetOldSelection(GetSelection());
    GetEventHandler()->ProcessEvent(event_changing);
    if (!event_changing.IsAllowed()) {
        // Vetoed by the user, veto the original event and return
        event.Veto();
        return;
    }
    // Allow changing
    event.Skip();
}

void clAuiBook::OnTabAreaDoubleClick(wxAuiNotebookEvent& event)
{
    if (!m_eventsEnabled) {
        // Allow changing
        event.Skip();
        return;
    }

    wxBookCtrlEvent e(wxEVT_BOOK_NEW_PAGE);
    e.SetEventObject(this);
    GetEventHandler()->AddPendingEvent(e);
}

void clAuiBook::OnPageRightDown(wxAuiNotebookEvent& event)
{
    if (!m_eventsEnabled) {
        // Allow changing
        event.Skip();
        return;
    }

    // The menu commands (for example "Close") work on the active tab, so activate the tab that was clicked
    const int clicked = event.GetSelection();
    if (clicked != wxNOT_FOUND && clicked != GetSelection()) {
        SetSelection(clicked);
        if (GetSelection() != clicked) {
            // Vetoed
            return;
        }
    }

    wxBookCtrlEvent menuEvent(wxEVT_BOOK_TAB_CONTEXT_MENU);
    menuEvent.SetEventObject(this);
    menuEvent.SetSelection(GetSelection());
    GetEventHandler()->ProcessEvent(menuEvent);
}

void clAuiBook::OnPageClosing(wxAuiNotebookEvent& event)
{
    if (!m_eventsEnabled) {
        // Allow changing
        event.Skip();
        return;
    }

    wxBookCtrlEvent eventClosing(wxEVT_BOOK_PAGE_CLOSING);
    eventClosing.SetEventObject(this);
    eventClosing.SetSelection(event.GetSelection());
    GetEventHandler()->ProcessEvent(eventClosing);
    if (!eventClosing.IsAllowed()) {
        // Vetoed
        event.Veto();
        return;
    }
    event.Skip();
}

void clAuiBook::UpdatePreferences()
{
    auto style = GetWindowStyle();
    OptionsConfigPtr options = EditorConfigST::Get()->GetOptions();
    bool show_x_on_tab = options->IsTabHasXButton();

    style &= ~(wxAUI_NB_CLOSE_ON_ALL_TABS | wxAUI_NB_CLOSE_ON_ACTIVE_TAB);
    if (m_canHaveCloseButton && show_x_on_tab) {
        // The X of the other tabs is visible when the mouse is over them (see clTabArt)
        style |= wxAUI_NB_CLOSE_ON_ALL_TABS;
    }

    // update the tab height: the tab-height preference is read directly by
    // clTabArt::GetPageTabSize(). Recreating the art provider below
    // (via SetBookArt) updates the per-tab drawing, and UpdateTabCtrlHeight()
    // re-measures the tab strip itself so its background grows with the tabs.

    // update the art
    SetWindowStyle(style);
    SetBookArt();
    Refresh();
}

#if wxCHECK_VERSION(3, 3, 0)
namespace
{
/// Keeps the tabs of a notebook that is not a clAuiBook up to date, when the colours, the zoom or the settings change.
/// It is the client object of the notebook, which deletes it
class TabArtUpdater : public wxClientData, public wxEvtHandler
{
public:
    TabArtUpdater(wxAuiNotebook* book, const wxColour& outlineColour)
        : m_book(book)
        , m_outlineColour(outlineColour)
    {
        EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &TabArtUpdater::OnColoursChanged, this);
        EventNotifier::Get()->Bind(wxEVT_EDITOR_SETTINGS_CHANGED, &TabArtUpdater::OnSettingsChanged, this);
    }
    ~TabArtUpdater() override
    {
        EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &TabArtUpdater::OnColoursChanged, this);
        EventNotifier::Get()->Unbind(wxEVT_EDITOR_SETTINGS_CHANGED, &TabArtUpdater::OnSettingsChanged, this);
    }

    void SetOutlineColour(const wxColour& colour) { m_outlineColour = colour; }

private:
    void OnColoursChanged(clCommandEvent& event)
    {
        event.Skip();
        Schedule();
    }

    void OnSettingsChanged(wxCommandEvent& event)
    {
        event.Skip();
        Schedule();
    }

    /// The colours and the settings usually change together: update only once
    void Schedule()
    {
        if (m_pending) {
            return;
        }
        m_pending = true;
        CallAfter([this]() {
            m_pending = false;
            clAuiBook::ApplyTabArt(m_book, m_outlineColour, true);
            m_book->Refresh();
            m_book->SendSizeEvent();
        });
    }

    wxAuiNotebook* m_book = nullptr;
    wxColour m_outlineColour;
    bool m_pending = false;
};
} // namespace
#endif // wxCHECK_VERSION(3, 3, 0)

void clAuiBook::ApplyTabArt(wxAuiNotebook* book, const wxColour& outlineColour, bool followTheme)
{
    // Only the tabs of the editors have the list of the files
    auto* cl_book = dynamic_cast<clAuiBook*>(book);
    const bool is_editors = cl_book && book->HasFlag(wxAUI_NB_WINDOWLIST_BUTTON);

    // The area of a notebook without pages, and the space between two groups of tabs
    if (auto* dock_art = book->GetAuiManager().GetArtProvider()) {
        dock_art->SetColour(wxAUI_DOCKART_BACKGROUND_COLOUR,
                            clTheme::Get(is_editors ? clThemeColour::kEditorBg : clThemeColour::kPanelBg));
        dock_art->SetColour(wxAUI_DOCKART_SASH_COLOUR, clTheme::Get(clThemeColour::kBorder));
    }

#if wxCHECK_VERSION(3, 3, 0)
    book->SetArtProvider(
        new clTabArt(book, is_editors ? clTabArt::Kind::kEditors : clTabArt::Kind::kPanel, outlineColour));
    if (followTheme && !cl_book) {
        if (auto* updater = dynamic_cast<TabArtUpdater*>(book->GetClientObject())) {
            updater->SetOutlineColour(outlineColour);
        } else if (!book->GetClientObject()) {
            book->SetClientObject(new TabArtUpdater(book, outlineColour));
        }
    }
#else
    wxUnusedVar(outlineColour);
    wxUnusedVar(followTheme);
    wxFont font = clTabRenderer::GetTabFont(false);
    auto art = new clAuiFlatTabArt();
    art->SetMeasuringFont(font);
    art->SetNormalFont(font);
    art->SetSelectedFont(font);
    book->SetArtProvider(art);
#endif
}

void clAuiBook::ApplyTabArtSimple(wxAuiNotebook* book) { ApplyTabArt(book, wxNullColour, false); }

void clAuiBook::SetBookArt()
{
    ApplyTabArt(this);
    PrepareTabCtrls();
}

void clAuiBook::ScheduleUpdatePreferences()
{
    if (m_updatePreferencesPending) {
        return;
    }
    m_updatePreferencesPending = true;
    CallAfter([this]() {
        m_updatePreferencesPending = false;
        UpdatePreferences();
    });
}

void clAuiBook::OnEditorConfig(wxCommandEvent& event)
{
    event.Skip();
    ScheduleUpdatePreferences();
}

void clAuiBook::OnPreferences(clCommandEvent& event)
{
    event.Skip();
    ScheduleUpdatePreferences();
}

void clAuiBook::EnableEvents(bool b) { m_eventsEnabled = b; }

void clAuiBook::UpdateHistory()
{
    // Ensure that the history contains only existing tabs
    std::vector<wxWindow*> windows;
    size_t count = GetPageCount();
    windows.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        windows.emplace_back(GetPage(i));
    }
    m_history->Compact(windows, true);
}

int clAuiBook::GetPageIndex(wxWindow* win) const { return FindPage(win); }

int clAuiBook::GetPageIndex(const wxString& name) const
{
    for (size_t i = 0; i < GetPageCount(); ++i) {
        if (GetPageText(i) == name) {
            return i;
        }
    }
    return wxNOT_FOUND;
}

bool clAuiBook::DeletePage(size_t index, bool notify)
{
    if (notify) {
        wxBookCtrlEvent event(wxEVT_BOOK_PAGE_CLOSING);
        event.SetEventObject(this);
        event.SetSelection(index);
        GetEventHandler()->ProcessEvent(event);
        if (!event.IsAllowed()) {
            // Vetoed
            return false;
        }
    }

    if (!wxAuiNotebook::DeletePage(index)) {
        return false;
    }

    if (notify) {
        wxBookCtrlEvent event(wxEVT_BOOK_PAGE_CLOSED);
        event.SetEventObject(this);
        GetEventHandler()->ProcessEvent(event);
    }
    return true;
}

bool clAuiBook::RemovePage(size_t index, bool notify)
{
    if (notify) {
        wxBookCtrlEvent event(wxEVT_BOOK_PAGE_CLOSING);
        event.SetEventObject(this);
        event.SetSelection(index);
        GetEventHandler()->ProcessEvent(event);
        if (!event.IsAllowed()) {
            // Vetoed
            return false;
        }
    }

    if (!wxAuiNotebook::RemovePage(index)) {
        return false;
    }

    if (notify) {
        wxBookCtrlEvent event(wxEVT_BOOK_PAGE_CLOSED);
        event.SetEventObject(this);
        GetEventHandler()->ProcessEvent(event);
    }
    return true;
}

int clAuiBook::GetPageBitmapIndex([[maybe_unused]] size_t n) const
{
    // Stub method
    return wxNOT_FOUND;
}

void clAuiBook::SetTabDirection(wxDirection d)
{
    // wxAuiNotebook has its tabs at the top or at the bottom only
    const bool bottom = d == wxBOTTOM || d == wxRIGHT;
    long style = GetWindowStyle() & ~(wxAUI_NB_TOP | wxAUI_NB_BOTTOM);
    style |= bottom ? wxAUI_NB_BOTTOM : wxAUI_NB_TOP;
    if (style != GetWindowStyle()) {
        SetWindowStyle(style);
        SetBookArt();
        DoSizing();
        Refresh();
    }
}

void clAuiBook::SetWindowStyleFlag(long style)
{
    wxAuiNotebook::SetWindowStyleFlag(style);
    if (!m_history) {
        // Called by wxAuiNotebook::Create()
        return;
    }
    // wxAuiNotebook adds its own buttons again, after ours: restore the order
    for (wxAuiTabCtrl* tabs : GetAllTabCtrls()) {
        if (tabs->GetClientObject()) {
            AddPanelButtons(tabs);
        }
    }
}

clTabState clAuiBook::GetTabState(const wxWindow* page) const
{
    auto iter = m_tabStates.find(page);
    return iter == m_tabStates.end() ? clTabState{} : iter->second;
}

void clAuiBook::SetTabState(const wxWindow* page, const clTabState& state)
{
    if (GetTabState(page) == state) {
        return;
    }
    m_tabStates[page] = state;
    RefreshTabs();
}

void clAuiBook::RefreshTabs()
{
    for (wxAuiTabCtrl* tabs : GetAllTabCtrls()) {
        tabs->Refresh();
    }
}

void clAuiBook::HideTab(const wxWindow* page, bool hide)
{
    clTabState state = GetTabState(page);
    state.hidden = hide;
    SetTabState(page, state);
}

void clAuiBook::RevealTab(const wxWindow* page)
{
    if (page && GetTabState(page).hidden) {
        HideTab(page, false);
    }
}

wxWindow* clAuiBook::DoRemovePage(size_t page)
{
    wxWindow* window = wxAuiNotebook::DoRemovePage(page);
    m_tabStates.erase(window);
    return window;
}

bool clAuiBook::DeleteAllPages()
{
    const bool res = wxAuiNotebook::DeleteAllPages();
    m_tabStates.clear();
    return res;
}

void clAuiBook::OnInternalIdle()
{
    wxAuiNotebook::OnInternalIdle();
    // wxWidgets creates the tab controls, for example for a new group
    PrepareTabCtrls();
}

void clAuiBook::PrepareTabCtrls()
{
#if wxCHECK_VERSION(3, 3, 0)
    for (wxAuiTabCtrl* tabs : GetAllTabCtrls()) {
        if (!tabs->GetClientObject()) {
            tabs->SetClientObject(new clTabCtrlHandler(this, tabs));
            AddPanelButtons(tabs);
            tabs->Refresh();
        }
    }
#endif
}

void clAuiBook::AddPanelButtons(wxAuiTabCtrl* tabs)
{
    for (int id : m_panelButtons) {
        tabs->RemoveButton(id);
        tabs->AddButton(id, wxRIGHT);
    }
}

void clAuiBook::SetPanelButtons(const std::vector<int>& buttons)
{
    for (wxAuiTabCtrl* tabs : GetAllTabCtrls()) {
        for (int id : m_panelButtons) {
            tabs->RemoveButton(id);
        }
    }
    m_panelButtons = buttons;
    for (wxAuiTabCtrl* tabs : GetAllTabCtrls()) {
        // A tab control without a client object gets the buttons in PrepareTabCtrls()
        if (tabs->GetClientObject()) {
            AddPanelButtons(tabs);
        }
    }
    RefreshTabs();
}

void clAuiBook::OnPanelButton(int button)
{
    wxBookCtrlEvent event(wxEVT_BOOK_PANEL_BUTTON);
    event.SetEventObject(this);
    event.SetInt(button);
    GetEventHandler()->ProcessEvent(event);
}

void clAuiBook::SetMaximised(bool maximised)
{
    if (m_maximised != maximised) {
        m_maximised = maximised;
        RefreshTabs();
    }
}

bool clAuiBook::CanDragTabs() const { return (m_flags & wxAUI_NB_TAB_MOVE) != 0; }

wxWindow* clAuiBook::GetVisiblePage(wxAuiTabCtrl* tabs) const
{
    const int active = tabs->GetActivePage();
    return active == wxNOT_FOUND ? nullptr : tabs->GetWindowFromIdx(active);
}

std::vector<wxWindow*> clAuiBook::GetPagesInDisplayOrder()
{
    std::vector<wxWindow*> pages;
    pages.reserve(GetPageCount());
    for (wxAuiTabCtrl* tabs : GetAllTabCtrls()) {
        for (size_t i = 0; i < tabs->GetPageCount(); ++i) {
            pages.push_back(tabs->GetWindowFromIdx(i));
        }
    }
    return pages;
}

std::vector<wxWindow*> clAuiBook::GetPagesOfGroup(const wxWindow* page)
{
    std::vector<wxWindow*> pages;
    for (wxAuiTabCtrl* tabs : GetAllTabCtrls()) {
        if (tabs->GetIdxFromWindow(page) == wxNOT_FOUND) {
            continue;
        }
        for (size_t i = 0; i < tabs->GetPageCount(); ++i) {
            pages.push_back(tabs->GetWindowFromIdx(i));
        }
    }
    return pages;
}

void clAuiBook::SelectNextTab(wxAuiTabCtrl* tabs, bool forward)
{
    int index = tabs->GetActivePage();
    const int count = static_cast<int>(tabs->GetPageCount());
    do {
        index += forward ? 1 : -1;
        if (index < 0 || index >= count) {
            return;
        }
    } while (GetTabState(tabs->GetWindowFromIdx(index)).hidden);
    SetSelection(FindPage(tabs->GetWindowFromIdx(index)));
}

#if wxCHECK_VERSION(3, 3, 0)
bool clAuiBook::IsPinned(int index) const { return index != wxNOT_FOUND && GetPageKind(index) == wxAuiTabKind::Pinned; }

void clAuiBook::PinWindow(wxWindow* page, bool pin)
{
    const int index = FindPage(page);
    if (index != wxNOT_FOUND && IsPinned(index) != pin) {
        SetPageKind(index, pin ? wxAuiTabKind::Pinned : wxAuiTabKind::Normal);
        RefreshTabs();
    }
}

void clAuiBook::ScrollTabs(wxAuiTabCtrl* tabs, bool forward)
{
    const size_t offset = tabs->GetTabOffset();
    if (forward) {
        wxInfoDC dc(tabs);
        const int last = static_cast<int>(tabs->GetPageCount()) - 1;
        if (static_cast<int>(offset) >= last || tabs->IsTabVisible(last, offset, &dc, tabs)) {
            return;
        }
        tabs->SetTabOffset(offset + 1);
    } else {
        if (offset == 0) {
            return;
        }
        tabs->SetTabOffset(offset - 1);
    }
    tabs->Refresh();
    tabs->Update();
}

void clAuiBook::DropTab(wxWindow* page, const clTabDropTarget& target)
{
    const int page_index = FindPage(page);
    const auto groups = GetAllTabCtrls();
    if (page_index == wxNOT_FOUND || std::find(groups.begin(), groups.end(), target.tabs) == groups.end()) {
        return;
    }

    wxAuiTabCtrl* source = GetPagePosition(page_index).tabCtrl;
    if (target.kind == clTabDropTarget::Kind::kTabs && target.tabs == source) {
        const int from = source->GetIdxFromWindow(page);
        // The tab leaves its old place first
        int to = target.index > from ? target.index - 1 : target.index;
        const int first_normal = source->GetFirstTabOfKind(wxAuiTabKind::Normal);
        to = IsPinned(page_index) ? std::min(to, first_normal - 1) : std::max(to, first_normal);
        if (from != to) {
            source->MovePage(static_cast<size_t>(from), static_cast<size_t>(to));
            source->Refresh();
        }
    } else {
        wxWindowUpdateLocker locker{this};
        if (target.tabs != source) {
            const int count = static_cast<int>(target.tabs->GetPageCount());
            MoveToGroup(page, source, target.tabs, target.kind == clTabDropTarget::Kind::kTabs ? target.index : count);
        }
        if (target.kind == clTabDropTarget::Kind::kSplit) {
            SplitWithNeighbour(page, target.direction);
        }
    }

    wxBookCtrlEvent moved(wxEVT_BOOK_TAB_MOVED);
    moved.SetEventObject(this);
    moved.SetSelection(FindPage(page));
    GetEventHandler()->AddPendingEvent(moved);
}

void clAuiBook::PlaceTabAfter(wxWindow* page, wxWindow* other)
{
    const int page_index = FindPage(page);
    const int other_index = FindPage(other);
    if (page_index == wxNOT_FOUND || other_index == wxNOT_FOUND || page == other) {
        return;
    }
    wxAuiTabCtrl* source = GetPagePosition(page_index).tabCtrl;
    wxAuiTabCtrl* target = GetPagePosition(other_index).tabCtrl;
    const int to = target->GetIdxFromWindow(other) + 1;
    if (source != target) {
        MoveToGroup(page, source, target, to);
        return;
    }
    const int from = source->GetIdxFromWindow(page);
    source->MovePage(static_cast<size_t>(from), static_cast<size_t>(to > from ? to - 1 : to));
    source->Refresh();
}

void clAuiBook::MoveCurrentTab(bool right)
{
    wxWindow* page = GetCurrentPage();
    if (!page) {
        return;
    }
    clTabDropTarget target;
    target.kind = clTabDropTarget::Kind::kTabs;
    target.tabs = GetPagePosition(GetSelection()).tabCtrl;
    const int index = target.tabs->GetIdxFromWindow(page);
    if (right ? index + 1 < static_cast<int>(target.tabs->GetPageCount()) : index > 0) {
        target.index = right ? index + 2 : index - 1;
        DropTab(page, target);
    }
}

void clAuiBook::MoveToGroup(wxWindow* page, wxAuiTabCtrl* source, wxAuiTabCtrl* target, int index)
{
    const int from = source->GetIdxFromWindow(page);
    wxAuiNotebookPage info = source->GetPage(from);
    info.active = false;
    info.hover = false;
    wxWindow* neighbour = GetNeighbour(source, page);
    source->RemovePageAt(from);
    if (neighbour) {
        source->SetActivePage(static_cast<const wxWindow*>(neighbour));
        source->DoUpdateActive();
    }

    // The pinned tabs are always before the others
    const int first_normal = target->GetFirstTabOfKind(wxAuiTabKind::Normal);
    index = info.kind == wxAuiTabKind::Pinned ? std::min(index, first_normal) : std::max(index, first_normal);
    target->InsertPage(info, index);
    if (source->GetPageCount() == 0) {
        RemoveEmptyTabFrames();
    }
    DoSizing();
    target->DoUpdateActive();
    // Select it, also when the notebook believes that it already is the current page
    m_curPage = wxNOT_FOUND;
    SetSelectionToWindow(page);
    UpdateHintWindowSize();
}

wxWindow* clAuiBook::GetNeighbour(wxAuiTabCtrl* tabs, wxWindow* page) const
{
    // The page that is visible, or the one that takes the place of `page`
    wxWindow* visible = GetVisiblePage(tabs);
    if (visible != page) {
        return visible;
    }
    const int index = tabs->GetIdxFromWindow(page);
    const int count = static_cast<int>(tabs->GetPageCount());
    if (count < 2) {
        return nullptr;
    }
    return tabs->GetWindowFromIdx(index + 1 < count ? index + 1 : index - 1);
}

void clAuiBook::SplitWithNeighbour(wxWindow* page, wxDirection direction)
{
    const int index = FindPage(page);
    if (index == wxNOT_FOUND) {
        return;
    }
    wxAuiTabCtrl* source = GetPagePosition(index).tabCtrl;
    if (source->GetPageCount() < 2) {
        return;
    }
    wxWindow* neighbour = GetNeighbour(source, page);
    Split(index, direction);
    // wxAuiNotebook always shows the first page of the old group
    source->SetActivePage(static_cast<const wxWindow*>(neighbour));
    source->DoUpdateActive();
    PrepareTabCtrls();
}
#else
bool clAuiBook::IsPinned(int) const { return false; }
void clAuiBook::PinWindow(wxWindow*, bool) {}
void clAuiBook::PlaceTabAfter(wxWindow*, wxWindow*) {}
void clAuiBook::MoveCurrentTab(bool) {}
void clAuiBook::SplitWithNeighbour(wxWindow* page, wxDirection direction) { Split(FindPage(page), direction); }
#endif // wxCHECK_VERSION(3, 3, 0)
