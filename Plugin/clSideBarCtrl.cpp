#include "clSideBarCtrl.hpp"

#include "Keyboard/clKeyboardManager.h"
#include "Theme/clTheme.hpp"
#include "aui/clAuiToolBarArt.h"
#include "aui/clSideBarToolBarArt.hpp"
#include "bitmap_loader.h"
#include "clSystemSettings.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <cstdlib>
#include <wx/anybutton.h>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/gdicmn.h>
#include <wx/log.h>
#include <wx/sizer.h>
#include <wx/toolbar.h>
#include <wx/tooltip.h>
#include <wx/utils.h>
#include <wx/wupdlock.h>

wxDEFINE_EVENT(wxEVT_SIDEBAR_SELECTION_CHANGED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_SIDEBAR_CONTEXT_MENU, clContextMenuEvent);
wxDEFINE_EVENT(wxEVT_SIDEBAR_COLLAPSED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_SIDEBAR_STRIP_RESIZED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_SIDEBAR_PAGE_DRAGGED_OUT, clCommandEvent);

#define CHECK_POINTER_RETURN(ptr, WHAT) \
    if (!ptr)                           \
        return WHAT;

#define CHECK_POSITION_RETURN(pos, WHAT)         \
    if ((size_t)pos >= m_book->GetPageCount()) { \
        return WHAT;                             \
    }

#if USE_NATIVETOOLBAR
#define TOOL_SET_BITMAP(tool, bmp) tool->SetNormalBitmap(bmp)
#define TOOL_IS_CHECKED(tool) tool->IsToggled()
#else
#define TOOL_SET_BITMAP(tool, bmp) tool->SetBitmap(bmp)
#define TOOL_IS_CHECKED(tool) tool->IsActive()
#endif

namespace
{

// Return the wxBORDER_SIMPLE that matches the current application theme
wxBorder border_simple_theme_aware_bit()
{
#ifdef __WXMAC__
    return wxBORDER_NONE;
#elif defined(__WXGTK__)
    return wxBORDER_STATIC;
#else
    // Windows
    return wxBORDER_NONE;
#endif
} // border_simple_theme_aware_bit

/// Return true if we are running under Windows 11 in dark mode
bool IsWindows11DarkMode()
{
#ifdef __WXMSW__
    static int major = wxNOT_FOUND;
    static int min = wxNOT_FOUND;
    static int build = wxNOT_FOUND;
    if (major == wxNOT_FOUND) {
        ::wxGetOsVersion(&major, &min, &build);
    }
    return major == 10 && build >= 22000 && clSystemSettings::IsDark();
#else
    return false;
#endif
}

/// The art of the toolbars of the side bar. wxWidgets older than 3.3 do not have the base class of the new art
wxAuiToolBarArt* CreateSideBarToolBarArt()
{
#if wxCHECK_VERSION(3, 3, 0)
    return new clSideBarToolBarArt();
#else
    return new clAuiToolBarArt();
#endif
}

wxString BuildActionButtonTooltip(const wxString& tooltip, const wxString& action_name)
{
    if (action_name.empty()) {
        return tooltip;
    }

    auto shortcut = clKeyboardManager::Get()->GetShortcutForCommand(action_name);
    if (!shortcut.IsOk()) {
        return tooltip;
    }
    // The shortcut goes on its own line: long tooltips are not read
    return wxString::Format("%s\n%s", tooltip, shortcut.DisplayString());
}
} // namespace

#if USE_NATIVETOOLBAR
// SideBarToolBar
SideBarToolBar::SideBarToolBar(wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style)
{
    long tb_style = wxTB_NODIVIDER;
    wxSize sz = wxDefaultSize;
    wxBitmap dark_theme_bmp, light_theme_bmp;
    ::clLoadSidebarBitmap("workspace-button", parent, &light_theme_bmp, &dark_theme_bmp);
    if (style & wxAUI_TB_VERTICAL) {
        tb_style |= wxTB_VERTICAL;
        sz.SetWidth(dark_theme_bmp.GetScaledWidth());
    } else if (style & wxAUI_TB_HORIZONTAL) {
        tb_style |= wxTB_HORIZONTAL;
        sz.SetHeight(dark_theme_bmp.GetScaledHeight());
    }

    wxUnusedVar(size);
    wxToolBar::Create(parent, id, pos, wxDefaultSize, tb_style);
}
#endif

//---------------------------------
// SideBarToolBarContainer
//---------------------------------

SideBarToolBarContainer::SideBarToolBarContainer(wxWindow* parent, int orientation, long tb_style)
    : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
{
    SetSizer(new wxBoxSizer(orientation));
    m_toolbar = new SideBarToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, tb_style);
    m_buttonsBar = new SideBarToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, tb_style);
#if !USE_NATIVETOOLBAR
    m_buttonsBar->SetArtProvider(CreateSideBarToolBarArt());
    m_toolbar->SetArtProvider(CreateSideBarToolBarArt());
#endif
    // The action buttons come right after the pages: one group of icons
    GetSizer()->Add(m_toolbar, wxSizerFlags(0).Expand());
    GetSizer()->Add(m_buttonsBar, wxSizerFlags(0).Expand());
    GetSizer()->AddStretchSpacer();
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxPaintDC dc(this);
        dc.SetBackground(clTheme::Get(clThemeColour::kBarBg));
        dc.Clear();
    });
    Layout();
}

// -----------------------
// SideBar control
// -----------------------

clSideBarCtrl::clSideBarCtrl(wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style)
    : wxControl(parent, id, pos, size, border_simple_theme_aware_bit())
{
    bool vertical_sizer = style & (wxBK_TOP | wxBK_BOTTOM);
    m_mainSizer = new wxBoxSizer(vertical_sizer ? wxVERTICAL : wxHORIZONTAL);

    SetSizer(m_mainSizer);
    m_book = new wxSimplebook(this);

    // when we use a vertical sizer (i.e. the buttons are placed under or on top of the book,
    // we set the buttons layout to be horizontal)
    m_buttonsPosition = wxLEFT;
    if (style & wxBK_TOP) {
        m_buttonsPosition = wxTOP;
    } else if (style & wxBK_RIGHT) {
        m_buttonsPosition = wxRIGHT;
    } else if (style & wxBK_BOTTOM) {
        m_buttonsPosition = wxBOTTOM;
    } else /* assume left, the default */ {
        m_buttonsPosition = wxLEFT;
    }
    PlaceButtons();
    Bind(wxEVT_SIZE, &clSideBarCtrl::OnSize, this);
    Bind(wxEVT_DPI_CHANGED, &clSideBarCtrl::OnDPIChangedEvent, this);
    m_dragTimer.SetOwner(this);
    Bind(wxEVT_TIMER, &clSideBarCtrl::OnDragTimer, this, m_dragTimer.GetId());
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &clSideBarCtrl::OnBitmapsUpdated, this);
}

clSideBarCtrl::~clSideBarCtrl()
{
    Unbind(wxEVT_SIZE, &clSideBarCtrl::OnSize, this);
    Unbind(wxEVT_DPI_CHANGED, &clSideBarCtrl::OnDPIChangedEvent, this);
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &clSideBarCtrl::OnBitmapsUpdated, this);
    if (m_dragging) {
        wxEvtHandler::RemoveFilter(this);
    }
}

const clSideBarToolData* clSideBarCtrl::GetToolData(long id) const
{
    if (m_toolDataMap.count(id) == 0) {
        return nullptr;
    }
    return &m_toolDataMap.find(id)->second;
}

void clSideBarCtrl::DeleteToolData(long id) { m_toolDataMap.erase(id); }

long clSideBarCtrl::AddToolData(clSideBarToolData data)
{
    static long tool_data_id = 0;

    long next_id = ++tool_data_id;
    m_toolDataMap.insert({next_id, data});
    return next_id;
}

void clSideBarCtrl::ClearAllToolData() { m_toolDataMap.clear(); }

void clSideBarCtrl::PlaceButtons()
{
    wxWindowUpdateLocker locker{this};
    GetSizer()->Detach(m_book);
    bool vertical_toolbar = (m_buttonsPosition == wxLEFT || m_buttonsPosition == wxRIGHT);

    long tb_style = wxAUI_TB_DEFAULT_STYLE;
    if (vertical_toolbar) {
        tb_style |= wxAUI_TB_VERTICAL;
#if !wxCHECK_VERSION(3, 3, 0)
        // The new art draws the gradient of the bar, the old one needs a plain background
        tb_style |= wxAUI_TB_PLAIN_BACKGROUND;
#endif
    } else {
        tb_style |= wxAUI_TB_HORIZONTAL;
    }

    tb_style |= wxBORDER_NONE;
    if (!m_buttonsBar) {
        m_buttonsBar = new SideBarToolBarContainer(this, vertical_toolbar ? wxVERTICAL : wxHORIZONTAL, tb_style);

    } else {
        GetSizer()->Detach(m_buttonsBar);
    }

    // need to re-create the toolbar
    SideBarToolBarContainer* old_toolbar =
        new SideBarToolBarContainer(this, vertical_toolbar ? wxVERTICAL : wxHORIZONTAL, tb_style);
    wxSwap(old_toolbar, m_buttonsBar);

    // The tools have the order of the pages
    std::unordered_map<wxString, wxString> bitmaps;
    for (size_t i = 0; i < old_toolbar->GetToolBar()->GetToolCount(); ++i) {
        auto tool = old_toolbar->GetToolBar()->FindToolByIndex(i);
        auto tool_data = old_toolbar->GetToolData(tool->GetId());
        if (tool_data.has_value()) {
            bitmaps.insert({tool->GetLabel(), tool_data->data});
        }
    }
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        AddTool(m_book->GetPageText(i), bitmaps[m_book->GetPageText(i)], i);
    }
    ApplyBadges();

    // Copy the action buttons
    size_t action_buttons_count = old_toolbar->GetButtonsToolBar()->GetToolCount();
    for (size_t i = 0; i < action_buttons_count; ++i) {
        auto tool = old_toolbar->GetButtonsToolBar()->FindToolByIndex(i);
        auto data_opt = old_toolbar->GetActionButtonData(tool->GetId());
        if (data_opt.has_value()) {
            const auto& data = data_opt.value();
            AddActionButton(data.bmpname_, data.tooltip_, data.action_name_, data.callback_);
        }
    }

    wxDELETE(old_toolbar);

    // Reconnect the event
#if USE_NATIVETOOLBAR
    m_buttonsBar->GetToolBar()->Bind(wxEVT_TOOL_RCLICKED, &clSideBarCtrl::OnContextMenu, this);
#else
    m_buttonsBar->GetToolBar()->Bind(wxEVT_AUITOOLBAR_RIGHT_CLICK, &clSideBarCtrl::OnContextMenu, this);
    m_buttonsBar->GetToolBar()->Bind(wxEVT_LEFT_DOWN, &clSideBarCtrl::OnToolLeftDown, this);
    m_buttonsBar->GetToolBar()->Bind(wxEVT_LEFT_DCLICK, &clSideBarCtrl::OnToolLeftDown, this);
    m_buttonsBar->GetToolBar()->Bind(wxEVT_LEFT_UP, &clSideBarCtrl::OnToolLeftUp, this);
    m_buttonsBar->GetToolBar()->Bind(wxEVT_MOTION, &clSideBarCtrl::OnToolMotion, this);
    m_buttonsBar->GetToolBar()->Bind(wxEVT_MOUSE_CAPTURE_LOST, &clSideBarCtrl::OnToolCaptureLost, this);
#endif
    m_buttonsBar->GetToolBar()->Realize();

    // adjust the sizer orientation
    m_mainSizer->SetOrientation((m_buttonsPosition == wxLEFT || m_buttonsPosition == wxRIGHT) ? wxHORIZONTAL
                                                                                              : wxVERTICAL);
    int border = 0;
    switch (m_buttonsPosition) {
    case wxRIGHT:
    case wxBOTTOM:
        GetSizer()->Add(m_book, 1, wxEXPAND);
        GetSizer()->Add(m_buttonsBar, 0, wxEXPAND | wxALL, border);
        break;
    default:
    case wxLEFT:
    case wxTOP:
        GetSizer()->Add(m_buttonsBar, 0, wxEXPAND | wxALL, border);
        GetSizer()->Add(m_book, 1, wxEXPAND);
        break;
    }
    GetSizer()->Layout();
}

void clSideBarCtrl::MSWUpdateToolbarBitmaps(int new_selection, int old_selection)
{
    wxUnusedVar(new_selection);
    wxUnusedVar(old_selection);
}

void clSideBarCtrl::AddTool(const wxString& label, const wxString& bmpname, size_t book_index)
{
    wxBitmap dark_theme_bmp, light_theme_bmp;
    ::clLoadSidebarBitmap(bmpname, this, &light_theme_bmp, &dark_theme_bmp);
    if (!light_theme_bmp.IsOk() || !dark_theme_bmp.IsOk()) {
        clWARNING() << "clSideBarCtrl::AddPage(): Invalid bitmap:" << bmpname << endl;
    }

    const wxBitmap& bmp = clSystemSettings::IsDark() ? dark_theme_bmp : light_theme_bmp;

    auto tool = m_buttonsBar->GetToolBar()->AddTool(wxID_ANY, label, wxBitmapBundle(bmp), label, wxITEM_CHECK);
    auto tool_id = tool->GetId();
    m_buttonsBar->SetToolData(tool_id, clSideBarToolData{.data = bmpname});

    m_buttonsBar->GetToolBar()->Bind(
        wxEVT_TOOL,
        [label, this](wxCommandEvent& event) {
            wxUnusedVar(event);
            int book_index = GetPageIndex(label);
            ChangeSelection(book_index);
        },
        tool->GetId());

    m_buttonsBar->GetToolBar()->Bind(
        wxEVT_UPDATE_UI,
        [label, this](wxUpdateUIEvent& event) {
            int book_index = GetPageIndex(label);
            bool is_checked = m_book->GetSelection() == book_index;
            event.Check(is_checked);
        },
        tool->GetId());
}

void clSideBarCtrl::AddActionButton(const wxString& bmpname, const wxString& tooltip, ActionButtonCallbackPtr func)
{
    AddActionButton(bmpname, tooltip, wxEmptyString, std::move(func));
}

void clSideBarCtrl::AddActionButton(const wxString& bmpname,
                                    const wxString& tooltip,
                                    const wxString& action_name,
                                    ActionButtonCallbackPtr func)
{
    CHECK_PTR_RET(func);

    wxBitmap dark_theme_bmp, light_theme_bmp;
    ::clLoadSidebarBitmap(bmpname, this, &light_theme_bmp, &dark_theme_bmp);
    if (!light_theme_bmp.IsOk() || !dark_theme_bmp.IsOk()) {
        clWARNING() << "clSideBarCtrl::AddActionButton(): Invalid bitmap:" << bmpname << endl;
    }

    auto tb = m_buttonsBar->GetButtonsToolBar();
    const wxString displayed_tooltip = BuildActionButtonTooltip(tooltip, action_name);
    const wxBitmap& bmp = clSystemSettings::IsDark() ? dark_theme_bmp : light_theme_bmp;
    auto tool = tb->AddTool(wxID_ANY, displayed_tooltip, wxBitmapBundle(bmp), displayed_tooltip);
    m_buttonsBar->SetActionButtonData(
        tool->GetId(),
        ActionButtonData{.bmpname_ = bmpname, .tooltip_ = tooltip, .action_name_ = action_name, .callback_ = func});

    tb->Bind(
        wxEVT_TOOL,
        [func](wxCommandEvent& event) {
            wxUnusedVar(event);
            (*func)();
        },
        tool->GetId());
    Realize();
}

void clSideBarCtrl::UpdateActionButtonTooltip(const wxString& action_name)
{
    auto tb = m_buttonsBar->GetButtonsToolBar();
    for (size_t i = 0; i < tb->GetToolCount(); ++i) {
        auto tool = tb->FindToolByIndex(i);
        if (!tool) {
            continue;
        }

        auto data = m_buttonsBar->GetActionButtonData(tool->GetId());
        if (data.has_value() && data->action_name_ == action_name) {
            tb->SetToolShortHelp(tool->GetId(), BuildActionButtonTooltip(data->tooltip_, action_name));
        }
    }
}

void clSideBarCtrl::RemoveActionButton(const wxString& action_name)
{
    auto tb = m_buttonsBar->GetButtonsToolBar();
    for (size_t i = 0; i < tb->GetToolCount(); ++i) {
        const int tool_id = tb->FindToolByIndex(i)->GetId();
        const auto data = m_buttonsBar->GetActionButtonData(tool_id);
        if (data.has_value() && data->action_name_ == action_name) {
            tb->DeleteTool(tool_id);
            m_buttonsBar->RemoveActionButtonData(tool_id);
            Realize();
            return;
        }
    }
}

void clSideBarCtrl::AddPage(wxWindow* page, const wxString& label, const wxString& bmpname, bool selected)
{
    page->Reparent(m_book);
    size_t page_index = m_book->GetPageCount();
    m_book->AddPage(page, label, selected);
    AddTool(label, bmpname, page_index);
    ApplyBadges();
    if (std::find(m_defaultOrder.begin(), m_defaultOrder.end(), label) == m_defaultOrder.end()) {
        m_defaultOrder.push_back(label);
    }
}

void clSideBarCtrl::DoRemovePage(size_t pos, bool delete_it)
{
    // remove the button and return the associated page
    auto tool = m_buttonsBar->GetToolBar()->FindToolByIndex(pos);
    CHECK_POINTER_RETURN(tool, );
    if (delete_it) {
        m_book->DeletePage(pos);
    } else {
        m_book->RemovePage(pos);
    }

    bool was_selection = TOOL_IS_CHECKED(tool);

    m_buttonsBar->GetToolBar()->DeleteTool(tool->GetId());

    // sync the selection between the book and the button bar
    if (was_selection && m_book->GetPageCount()) {
        ChangeSelection(0);
    }
}

void clSideBarCtrl::RemovePage(size_t pos) { DoRemovePage(pos, false); }

void clSideBarCtrl::DeletePage(size_t pos) { DoRemovePage(pos, true); }

void clSideBarCtrl::SetSelection(size_t pos) { ChangeSelection(pos); }

int clSideBarCtrl::GetToolIdForBookPos(int book_index) const
{
    if (book_index < 0 || book_index >= (int)m_book->GetPageCount()) {
        return wxNOT_FOUND;
    }

    wxString label = m_book->GetPageText(book_index);
    for (size_t i = 0; i < m_buttonsBar->GetToolBar()->GetToolCount(); ++i) {
#if USE_NATIVETOOLBAR
        auto tool = m_buttonsBar->GetToolBar()->GetToolByPos(i);
#else
        auto tool = m_buttonsBar->GetToolBar()->FindToolByIndex(i);
#endif
        if (tool->GetLabel() == label) {
            return tool->GetId();
        }
    }
    return wxNOT_FOUND;
}

void clSideBarCtrl::UpdatePageSizes()
{
    wxWindow* page = m_book->GetCurrentPage();
    if (page && page->IsShownOnScreen() && m_pagesWithOldSizes.erase(page) > 0) {
        clThemeManager::UpdateSizes(page);
    }
}

void clSideBarCtrl::ChangeSelection(size_t pos)
{
    if (pos >= m_book->GetPageCount()) {
        return;
    }

    int new_tool_id = GetToolIdForBookPos(pos);
    int old_tool_id = GetToolIdForBookPos(m_book->GetSelection());
    CallAfter(&clSideBarCtrl::MSWUpdateToolbarBitmaps, new_tool_id, old_tool_id);
    m_selectedToolId = new_tool_id;
    m_book->ChangeSelection(pos);
    CallAfter(&clSideBarCtrl::UpdatePageSizes);

    clCommandEvent paged_changed_event{wxEVT_SIDEBAR_SELECTION_CHANGED};
    paged_changed_event.SetInt(pos);
    paged_changed_event.SetString(m_book->GetPageText(pos));
    paged_changed_event.SetEventObject(this);
    EventNotifier::Get()->AddPendingEvent(paged_changed_event);
}

size_t clSideBarCtrl::GetPageCount() const { return m_book->GetPageCount(); }

wxWindow* clSideBarCtrl::GetPage(size_t pos) const
{
    CHECK_POSITION_RETURN(pos, nullptr);
    return m_book->GetPage(pos);
}

wxString clSideBarCtrl::GetPageBitmap(size_t pos) const
{
    CHECK_POSITION_RETURN(pos, wxEmptyString);
    auto tool = m_buttonsBar->GetToolBar()->FindToolByIndex(pos);

    CHECK_POINTER_RETURN(tool, wxEmptyString);
    auto d = m_buttonsBar->GetToolData(tool->GetId());
    if (!d.has_value()) {
        return wxEmptyString;
    }
    return d.value().data;
}

void clSideBarCtrl::SetPageBitmap(size_t pos, const wxString& bmpname)
{
    CHECK_POSITION_RETURN(pos, );

    auto tool = m_buttonsBar->GetToolBar()->FindToolByIndex(pos);
    CHECK_POINTER_RETURN(tool, );
    m_buttonsBar->SetToolData(tool->GetId(), clSideBarToolData{.data = bmpname});

    wxBitmap light_theme_bmp, dark_theme_bmp;
    ::clLoadSidebarBitmap(bmpname, m_buttonsBar->GetToolBar(), &light_theme_bmp, &dark_theme_bmp);

    const wxBitmap& bmp = clSystemSettings::IsDark()
                              // Under Windows 11, the toolbar selection is "very light"
                              // so use the light theme bitmap
                              ? (IsWindows11DarkMode() ? light_theme_bmp : dark_theme_bmp)
                              : light_theme_bmp;
    TOOL_SET_BITMAP(tool, bmp);
}

wxString clSideBarCtrl::GetPageText(size_t pos) const { return m_book->GetPageText(pos); }

wxWindow* clSideBarCtrl::GetPage(const wxString& label) const
{
    // the index is managed by the buttons bar
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        if (m_book->GetPageText(i) == label) {
            return m_book->GetPage(i);
        }
    }
    return nullptr;
}

int clSideBarCtrl::SimpleBookGetPageIndex(wxWindow* page) const
{
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        if (m_book->GetPage(i) == page) {
            return i;
        }
    }
    return wxNOT_FOUND;
}

int clSideBarCtrl::GetSelection() const { return m_book->GetSelection(); }

int clSideBarCtrl::GetPageIndex(wxWindow* page) const
{
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        if (m_book->GetPage(i) == page) {
            return i;
        }
    }
    return wxNOT_FOUND;
}

int clSideBarCtrl::GetPageIndex(const wxString& label) const
{
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        if (m_book->GetPageText(i) == label) {
            return i;
        }
    }
    return wxNOT_FOUND;
}

void clSideBarCtrl::SetButtonPosition(wxDirection direction)
{
    m_buttonsPosition = direction;
    PlaceButtons();
}

void clSideBarCtrl::MovePageToIndex(const wxString& label, int new_pos)
{
    const int old_pos = GetPageIndex(label);
    const int count = static_cast<int>(m_book->GetPageCount());
    new_pos = std::clamp(new_pos, 0, std::max(0, count - 1));
    if (old_pos == wxNOT_FOUND || old_pos == new_pos) {
        return;
    }

    wxWindowUpdateLocker locker{this};
    const int selection = m_book->GetSelection();
    const wxString current = selection == wxNOT_FOUND ? wxString() : m_book->GetPageText(selection);
    wxWindow* page = m_book->GetPage(old_pos);
    m_book->RemovePage(old_pos);
    m_book->InsertPage(new_pos, page, label, false);
    // The page that was removed stays visible
    page->Hide();
    if (const int index = GetPageIndex(current); index != wxNOT_FOUND) {
        m_book->ChangeSelection(index);
        m_book->GetPage(index)->Show();
    }
    PlaceButtons();
    Realize();
}

void clSideBarCtrl::ResetOrder()
{
    int pos = 0;
    for (const wxString& label : m_defaultOrder) {
        if (GetPageIndex(label) != wxNOT_FOUND) {
            MovePageToIndex(label, pos++);
        }
    }
}

void clSideBarCtrl::SetBadge(const wxString& label, int count)
{
    int& badge = m_badges[label];
    if (badge != count) {
        badge = count;
        ApplyBadges();
    }
}

void clSideBarCtrl::SetPageBadge(const wxString& label, int count)
{
    // Both side bars: the user can move the page
    for (PaneId pane : {PaneId::SIDE_BAR, PaneId::SECONDARY_SIDE_BAR}) {
        if (auto* book = dynamic_cast<clSideBarCtrl*>(clGetManager()->BookGet(pane))) {
            book->SetBadge(label, count);
        }
    }
}

void clSideBarCtrl::ApplyBadges()
{
#if !USE_NATIVETOOLBAR
    SideBarToolBar* toolbar = m_buttonsBar->GetToolBar();
    for (size_t i = 0; i < toolbar->GetToolCount(); ++i) {
        wxAuiToolBarItem* tool = toolbar->FindToolByIndex(i);
        auto iter = m_badges.find(tool->GetLabel());
        tool->SetUserData(iter == m_badges.end() ? 0 : iter->second);
    }
    toolbar->Refresh();
#endif
}

int clSideBarCtrl::GetStripWidth() const
{
    return m_buttonsBar->GetBestSize().GetWidth() + GetSize().GetWidth() - GetClientSize().GetWidth();
}

void clSideBarCtrl::SetCollapsed(bool collapsed)
{
    if (m_collapsed == collapsed) {
        return;
    }
    m_collapsed = collapsed;
    m_book->Show(!collapsed);
    GetSizer()->Layout();
    CallAfter(&clSideBarCtrl::UpdatePageSizes);

    clCommandEvent event{wxEVT_SIDEBAR_COLLAPSED};
    event.SetEventObject(this);
    event.SetSelected(collapsed);
    GetEventHandler()->ProcessEvent(event);
}

void clSideBarCtrl::SetOtherSideBar(clSideBarCtrl* other, wxDirection edge)
{
    m_other = other;
    m_otherEdge = edge;
}

wxRect clSideBarCtrl::GetToolRectOnScreen(size_t index) const
{
#if USE_NATIVETOOLBAR
    wxUnusedVar(index);
    return wxRect();
#else
    SideBarToolBar* toolbar = m_buttonsBar->GetToolBar();
    const wxAuiToolBarItem* tool = toolbar->FindToolByIndex(static_cast<int>(index));
    if (!tool) {
        return wxRect();
    }
    const wxRect rect = toolbar->GetToolRect(tool->GetId());
    return wxRect(toolbar->ClientToScreen(rect.GetPosition()), rect.GetSize());
#endif
}

void clSideBarCtrl::OnToolLeftDown(wxMouseEvent& event)
{
    m_pressedLabel.clear();
#if !USE_NATIVETOOLBAR
    const wxAuiToolBarItem* tool = m_buttonsBar->GetToolBar()->FindToolByPosition(event.GetX(), event.GetY());
    if (tool && !tool->GetLabel().empty()) {
        // A click selects the page in OnToolLeftUp(): this can also be the start of a drag
        m_pressedLabel = tool->GetLabel();
        m_pressedAt = event.GetPosition();
        return;
    }
#endif
    event.Skip();
}

void clSideBarCtrl::OnToolLeftUp(wxMouseEvent& event)
{
    if (m_dragging) {
        EndDrag(true);
        return;
    }
    const wxString label = m_pressedLabel;
    m_pressedLabel.clear();
    const int index = label.empty() ? static_cast<int>(wxNOT_FOUND) : GetPageIndex(label);
    if (index == wxNOT_FOUND) {
        event.Skip();
        return;
    }
    // This event handler can not delete the toolbar
    CallAfter([this, index]() {
        if (index == m_book->GetSelection() || m_collapsed) {
            const bool collapse = !m_collapsed;
            if (!collapse) {
                ChangeSelection(index);
            }
            SetCollapsed(collapse);
        } else {
            ChangeSelection(index);
        }
    });
}

void clSideBarCtrl::OnToolMotion(wxMouseEvent& event)
{
    if (m_dragging) {
        if (event.LeftIsDown()) {
            UpdateDrag();
        } else {
            EndDrag(false);
        }
        return;
    }
    const wxPoint delta = event.GetPosition() - m_pressedAt;
    const int threshold = clTheme::Scale(5);
    if (m_pressedLabel.empty() || !event.LeftIsDown() || std::max(std::abs(delta.x), std::abs(delta.y)) < threshold) {
        event.Skip();
        return;
    }
    m_dragging = true;
    m_buttonsBar->GetToolBar()->UnsetToolTip();
    m_hint = std::make_unique<clDropHint>(this);
    m_dragGuard.Reset();
    m_dragTimer.Start(100);
    wxEvtHandler::AddFilter(this);
    if (!m_buttonsBar->GetToolBar()->HasCapture()) {
        m_buttonsBar->GetToolBar()->CaptureMouse();
    }
    UpdateDrag();
}

void clSideBarCtrl::OnDragTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_dragging && m_dragGuard.IsReleaseLost()) {
        EndDrag(false);
    }
}

void clSideBarCtrl::OnToolCaptureLost(wxMouseCaptureLostEvent& event)
{
    if (m_dragging) {
        EndDrag(false);
    } else {
        event.Skip();
    }
}

int clSideBarCtrl::FilterEvent(wxEvent& event)
{
    // wxGTK does not send wxEVT_CHAR_HOOK while the mouse is captured
    const wxEventType type = event.GetEventType();
    if (m_dragging && (type == wxEVT_CHAR_HOOK || type == wxEVT_KEY_DOWN) &&
        static_cast<wxKeyEvent&>(event).GetKeyCode() == WXK_ESCAPE) {
        EndDrag(false);
        return Event_Processed;
    }
    return Event_Skip;
}

int clSideBarCtrl::FindDropIndex(const wxPoint& mouse, wxRect* line) const
{
    // The whole strip: also the room below the last icon
    if (!m_buttonsBar->GetScreenRect().Contains(mouse)) {
        return wxNOT_FOUND;
    }
    const bool vertical = m_buttonsPosition == wxLEFT || m_buttonsPosition == wxRIGHT;
    const int count = static_cast<int>(m_book->GetPageCount());
    const int thickness = clTheme::Get(clThemeSize::kAccentLine);
    int index = 0;
    for (; index < count; ++index) {
        const wxRect rect = GetToolRectOnScreen(index);
        if (vertical ? mouse.y < rect.y + rect.height / 2 : mouse.x < rect.x + rect.width / 2) {
            break;
        }
    }
    if (count == 0) {
        *line = m_buttonsBar->GetToolBar()->GetScreenRect();
        return 0;
    }
    *line = GetToolRectOnScreen(std::min(index, count - 1));
    if (vertical) {
        line->y += (index == count ? line->height : 0) - thickness / 2;
        line->height = thickness;
    } else {
        line->x += (index == count ? line->width : 0) - thickness / 2;
        line->width = thickness;
    }
    return index;
}

void clSideBarCtrl::UpdateDrag()
{
    const wxPoint mouse = ::wxGetMousePosition();
    wxRect rect;
    if (FindDropIndex(mouse, &rect) != wxNOT_FOUND) {
        m_hint->ShowLine(rect);
    } else if (m_other && m_other->IsShownOnScreen() && m_other->GetScreenRect().Contains(mouse)) {
        if (m_other->FindDropIndex(mouse, &rect) != wxNOT_FOUND) {
            m_hint->ShowLine(rect);
        } else {
            m_hint->ShowArea(m_other->GetScreenRect());
        }
    } else if (m_other && !m_other->IsShownOnScreen() && GetHiddenBarRect().Contains(mouse)) {
        m_hint->ShowArea(GetHiddenBarRect());
    } else {
        m_hint->HideTarget();
    }
    m_hint->ShowLabel(mouse, m_pressedLabel);
}

wxRect clSideBarCtrl::GetHiddenBarRect() const
{
    // The other side bar will be there
    wxRect rect = GetScreenRect();
    const wxRect frame = wxGetTopLevelParent(const_cast<clSideBarCtrl*>(this))->GetScreenRect();
    rect.width = frame.width / 5;
    rect.x = m_otherEdge == wxLEFT ? frame.x : frame.GetRight() - rect.width;
    return rect;
}

void clSideBarCtrl::EndDrag(bool drop)
{
    const wxString label = m_pressedLabel;
    m_pressedLabel.clear();
    m_dragging = false;
    m_dragTimer.Stop();
    m_hint.reset();
    wxEvtHandler::RemoveFilter(this);
    if (m_buttonsBar->GetToolBar()->HasCapture()) {
        m_buttonsBar->GetToolBar()->ReleaseMouse();
    }
    if (!drop) {
        return;
    }

    const wxPoint mouse = ::wxGetMousePosition();
    wxRect rect;
    int index = FindDropIndex(mouse, &rect);
    if (index != wxNOT_FOUND) {
        // The page leaves its old place first
        if (index > GetPageIndex(label)) {
            --index;
        }
        CallAfter(&clSideBarCtrl::MovePageToIndex, label, index);
        return;
    }
    if (!m_other) {
        return;
    }
    const bool shown = m_other->IsShownOnScreen();
    if (shown ? m_other->GetScreenRect().Contains(mouse) : GetHiddenBarRect().Contains(mouse)) {
        index = shown ? m_other->FindDropIndex(mouse, &rect) : wxNOT_FOUND;
        clCommandEvent event{wxEVT_SIDEBAR_PAGE_DRAGGED_OUT};
        event.SetEventObject(this);
        event.SetString(label);
        event.SetInt(index == wxNOT_FOUND ? static_cast<int>(m_other->GetPageCount()) : index);
        GetEventHandler()->AddPendingEvent(event);
    }
}

void clSideBarCtrl::OnSize(wxSizeEvent& event)
{
    event.Skip();
    GetSizer()->Layout();
}

void clSideBarCtrl::Realize()
{
    m_buttonsBar->GetToolBar()->Realize();
    m_buttonsBar->GetButtonsToolBar()->Realize();
    SendSizeEvent(wxSEND_EVENT_POST);
}

void clSideBarCtrl::OnContextMenu(
#if USE_NATIVETOOLBAR
    wxCommandEvent& event
#else
    wxAuiToolBarEvent& event
#endif
)
{
    event.Skip();
#if USE_NATIVETOOLBAR
    int tool_id = event.GetId();
#else
    int tool_id = event.GetToolId();
#endif

    CHECK_COND_RET(tool_id != wxNOT_FOUND);

    auto tool = m_buttonsBar->GetToolBar()->FindTool(tool_id);
    CHECK_POINTER_RETURN(tool, );

    int book_index = GetPageIndex(tool->GetLabel());
    CHECK_COND_RET(book_index != wxNOT_FOUND);

    clContextMenuEvent menu_event{wxEVT_SIDEBAR_CONTEXT_MENU};
    menu_event.SetEventObject(this);
    menu_event.SetInt(book_index);
    GetEventHandler()->ProcessEvent(menu_event);
}

void clSideBarCtrl::OnBitmapsUpdated(clCommandEvent& event)
{
    // The colours or the size of the icons changed
    event.Skip();
    PlaceButtons();
    Realize();
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        m_pagesWithOldSizes.insert(m_book->GetPage(i));
    }

    clCommandEvent resized_event{wxEVT_SIDEBAR_STRIP_RESIZED};
    resized_event.SetEventObject(this);
    GetEventHandler()->ProcessEvent(resized_event);
}

void clSideBarCtrl::OnDPIChangedEvent(wxDPIChangedEvent& event)
{
    event.Skip();
    clDEBUG() << "DPI changed event captured. Rebuilding SideBar control" << endl;
    // clear the bitmaps cache and rebuild the control
    ::clClearSidebarBitmapCache();
    PlaceButtons();
}
