#include "clStartPanel.hpp"

#include "Theme/clTheme.hpp"
#include "bitmap_loader.h"
#include "clSystemSettings.h"
#include "clWorkspaceManager.h"
#include "cl_config.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/dcbuffer.h>
#include <wx/filename.h>
#include <wx/frame.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/xrc/xmlres.h>

namespace
{
const wxString kRecentFolders = "explorer/recent_folders";
constexpr size_t kMaxFolders = 10;
constexpr size_t kVisibleFolders = 5;
} // namespace

clLinkButton::clLinkButton(
    wxWindow* parent, wxWindowID id, const wxString& bitmap, const wxString& text, const wxString& detail)
    : m_bitmap(bitmap)
    , m_text(text)
    , m_detail(detail)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Create(parent, id, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxWANTS_CHARS);
    SetCursor(wxCURSOR_HAND);
    if (!m_detail.empty()) {
        SetToolTip(m_detail);
    }

    Bind(wxEVT_PAINT, &clLinkButton::OnPaint, this);
    Bind(wxEVT_KEY_DOWN, &clLinkButton::OnKeyDown, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        Refresh();
    });
    const auto refresh = [this](wxFocusEvent& event) {
        event.Skip();
        Refresh();
    };
    Bind(wxEVT_SET_FOCUS, refresh);
    Bind(wxEVT_KILL_FOCUS, refresh);
    Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent& event) {
        event.Skip();
        m_hover = true;
        Refresh();
    });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent& event) {
        event.Skip();
        m_hover = false;
        Refresh();
    });
    // The whole row works. Like other buttons: the click counts when the mouse button is released on the row
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& event) {
        event.Skip();
        if (GetClientRect().Contains(event.GetPosition())) {
            Click();
        }
    });
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &clLinkButton::OnThemeChanged, this);
}

clLinkButton::~clLinkButton()
{
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &clLinkButton::OnThemeChanged, this);
}

void clLinkButton::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    InvalidateBestSize();
    Refresh();
}

wxSize clLinkButton::DoGetBestClientSize() const
{
    const int padding = clTheme::Get(clThemeSize::kPadding);
    const int icon = clTheme::Get(clThemeSize::kIcon);
    // The detail is cut when there is no space
    return {GetTextExtent(m_text).GetWidth() + icon + 3 * padding, std::max(GetCharHeight(), icon) + padding};
}

void clLinkButton::OnPaint(wxPaintEvent& event)
{
    wxUnusedVar(event);
    wxAutoBufferedPaintDC dc(this);
    const wxRect rect = GetClientRect();
    const int padding = clTheme::Get(clThemeSize::kPadding);

    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(GetParent()->GetBackgroundColour());
    dc.DrawRectangle(rect);
    if (m_hover || HasFocus()) {
        dc.SetBrush(m_hover ? wxBrush(clTheme::Get(clThemeColour::kHoverBg)) : *wxTRANSPARENT_BRUSH);
        dc.SetPen(HasFocus() ? wxPen(clTheme::Get(clThemeColour::kAccent)) : *wxTRANSPARENT_PEN);
        dc.DrawRoundedRectangle(rect, clTheme::Get(clThemeSize::kRadius));
    }

    int x = padding;
    const wxBitmap bitmap = clGetManager()->GetStdIcons()->LoadBitmap(m_bitmap);
    if (bitmap.IsOk()) {
        const wxSize size = bitmap.GetLogicalSize();
        dc.DrawBitmap(bitmap, x, (rect.GetHeight() - size.GetHeight()) / 2, true);
        x += size.GetWidth() + padding;
    }

    dc.SetFont(GetFont());
    dc.SetBackgroundMode(wxBRUSHSTYLE_TRANSPARENT);
    const int y = (rect.GetHeight() - dc.GetCharHeight()) / 2;
    const auto draw = [&](const wxString& text, const wxColour& colour, wxEllipsizeMode mode) {
        const int space = rect.GetWidth() - padding - x;
        if (space <= 0 || text.empty()) {
            return;
        }
        dc.SetTextForeground(colour);
        const wxString shown = wxControl::Ellipsize(text, dc, mode, space);
        dc.DrawText(shown, x, y);
        x += dc.GetTextExtent(shown).GetWidth() + padding;
    };
    draw(m_text, clTheme::Get(clThemeColour::kLink), wxELLIPSIZE_END);
    draw(m_detail, clTheme::Get(clThemeColour::kDimText), wxELLIPSIZE_MIDDLE);
}

void clLinkButton::OnKeyDown(wxKeyEvent& event)
{
    switch (event.GetKeyCode()) {
    case WXK_RETURN:
    case WXK_NUMPAD_ENTER:
    case WXK_SPACE:
        Click();
        break;
    case WXK_TAB:
        Navigate(event.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
        break;
    case WXK_DOWN:
        Navigate(wxNavigationKeyEvent::IsForward);
        break;
    case WXK_UP:
        Navigate(wxNavigationKeyEvent::IsBackward);
        break;
    default:
        event.Skip();
        break;
    }
}

void clLinkButton::Click()
{
    wxCommandEvent event(wxEVT_BUTTON, GetId());
    event.SetEventObject(this);
    // The handler may delete this window
    GetEventHandler()->AddPendingEvent(event);
}

clStartPanel::clStartPanel(wxWindow* parent)
    : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL | wxTAB_TRAVERSAL)
{
    SetBackgroundColour(clSystemSettings::GetDefaultPanelColour());
    // At a large zoom the links do not all fit into the side bar
    SetScrollRate(0, clTheme::Scale(10));

    auto* sizer = new wxBoxSizer(wxVERTICAL);
    const int padding = clTheme::Get(clThemeSize::kPadding);
    m_text = new wxStaticText(this, wxID_ANY, _("No workspace or project is open. Drop a folder here, or:"));
    sizer->Add(m_text, wxSizerFlags().Expand().Border(wxALL, padding));
    AddLink(sizer, "folder-yellow-opened", _("Open Folder..."), "open_folder");
    AddLink(sizer, "workspace-button", _("Open Workspace..."), "switch_to_workspace");
    AddLink(sizer, "plus", _("Other Project Types..."), "new_project");
    AddTitle(sizer, "C++");
    AddLink(sizer, "plus", _("New C++ Project..."), "new_cpp_project");
    AddTitle(sizer, "Rust");
    AddLink(sizer, "plus", _("New Rust Project..."), "new_rust_project");
    AddTitle(sizer, "Python");
    AddLink(sizer, "plus", _("New Python Project..."), "new_python_project");

    m_foldersSizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(m_foldersSizer, wxSizerFlags().Expand().Border(wxTOP, padding));
    SetSizer(sizer);
    UpdateFolders();

    WrapText();
    Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        WrapText();
    });
    Bind(wxEVT_SHOW, &clStartPanel::OnShow, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &clStartPanel::OnThemeChanged, this);
}

clStartPanel::~clStartPanel()
{
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &clStartPanel::OnThemeChanged, this);
}

void clStartPanel::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    SetBackgroundColour(clSystemSettings::GetDefaultPanelColour());
    // The zoom may be new too
    WrapText();
    Refresh();
}

void clStartPanel::WrapText()
{
    // The panel can be narrower than the text, above all at a large zoom
    const int padding = 2 * clTheme::Get(clThemeSize::kPadding);
    const int width = std::clamp(GetClientSize().x - padding, clTheme::Scale(80), clTheme::Scale(220));
    // wxWidgets 3.3.2 does nothing for a width that it had before, also when the font is new
    m_text->Wrap(-1);
    m_text->Wrap(width);
    m_text->InvalidateBestSize();
    // Else the sizer can keep the height of fewer lines, and the last words are cut off
    m_text->SetMinSize(wxDefaultSize);
    m_text->SetMinSize(m_text->GetBestSize());
    FitInside();
    Layout();
}

void clStartPanel::OnShow(wxShowEvent& event)
{
    event.Skip();
    if (event.IsShown()) {
        CallAfter(&clStartPanel::UpdateFolders);
    }
}

void clStartPanel::AddTitle(wxSizer* sizer, const wxString& text)
{
    auto* title = new wxStaticText(this, wxID_ANY, text);
    title->SetFont(title->GetFont().Bold());
    sizer->Add(title, wxSizerFlags().Border(wxALL, clTheme::Get(clThemeSize::kPadding)));
}

void clStartPanel::AddLink(wxSizer* sizer, const wxString& bitmap, const wxString& text, const wxString& command)
{
    auto* link = new clLinkButton(this, wxID_ANY, bitmap, text);
    link->Bind(wxEVT_BUTTON, [command](wxCommandEvent&) { RunCommand(command); });
    sizer->Add(link, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT, clTheme::Get(clThemeSize::kGap)));
}

void clStartPanel::UpdateFolders()
{
    const wxArrayString folders = GetRecentFolders();
    if (folders == m_folders) {
        return;
    }
    m_folders = folders;
    m_foldersSizer->Clear(true);
    if (folders.empty()) {
        Layout();
        return;
    }

    AddTitle(m_foldersSizer, _("Recent folders"));
    for (size_t i = 0; i < std::min(kVisibleFolders, folders.size()); ++i) {
        const wxString& folder = folders[i];
        auto* link = new clLinkButton(this, wxID_ANY, "folder-yellow", folder.AfterLast('/').AfterLast('\\'), folder);
        link->Bind(wxEVT_BUTTON, [folder](wxCommandEvent&) { OpenFolder(folder); });
        m_foldersSizer->Add(link, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT, clTheme::Get(clThemeSize::kGap)));
    }
    Layout();
}

void clStartPanel::AddRecentFolder(const wxString& path)
{
    wxArrayString folders = clConfig::Get().Read(kRecentFolders, wxArrayString());
    if (folders.Index(path) != wxNOT_FOUND) {
        folders.Remove(path);
    }
    folders.Insert(path, 0);
    if (folders.size() > kMaxFolders) {
        folders.RemoveAt(kMaxFolders, folders.size() - kMaxFolders);
    }
    clConfig::Get().Write(kRecentFolders, folders);
}

wxArrayString clStartPanel::GetRecentFolders()
{
    wxArrayString result;
    for (const wxString& folder : clConfig::Get().Read(kRecentFolders, wxArrayString())) {
        if (wxFileName::DirExists(folder)) {
            result.Add(folder);
        }
    }
    return result;
}

void clStartPanel::RunCommand(const wxString& id)
{
    wxString command = id;
    if (command == "new_project" && !clWorkspaceManager::Get().IsWorkspaceOpened()) {
        // A project is part of a workspace, so start with that
        command = "new_workspace";
    }
    wxCommandEvent event(wxEVT_MENU, wxXmlResource::GetXRCID(command));
    event.SetEventObject(EventNotifier::Get()->TopFrame());
    EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
}

void clStartPanel::OpenFolder(const wxString& path)
{
    wxArrayString folders;
    folders.Add(path);
    clCommandEvent event(wxEVT_DND_FOLDER_DROPPED);
    event.SetStrings(folders);
    EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
}
