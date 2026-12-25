#include "AgentTerminal.hpp"

#include "AgentLinks.hpp"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"
#include "macros.h"
#include "terminal_view.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <wx/sizer.h>

AgentTerminal::AgentTerminal(wxWindow* parent, const wxString& shellCommand)
    : wxPanel(parent)
{
    SetSizer(new wxBoxSizer(wxVERTICAL));
    auto* manager = clGetManager()->GetTerminalManager();
    // The host is the parent of the terminal control: the control adds its progress bar to the sizer of the host,
    // above itself
    m_terminal = manager->NewTerminalHost(this, shellCommand, wxEmptyString, std::nullopt);
    if (m_terminal != nullptr) {
        GetSizer()->Add(m_terminal, wxSizerFlags(1).Expand());
        if (auto* terminal = GetTerminal()) {
            terminal->Bind(wxEVT_CHAR_HOOK, &AgentTerminal::OnUserInput, this);
            terminal->Bind(wxEVT_LEFT_UP, &AgentTerminal::OnUserInput, this);
            terminal->Bind(wxEVT_LEFT_DOWN, &AgentTerminal::OnLeftDown, this);
            terminal->Bind(wxEVT_LEFT_UP, &AgentTerminal::OnLeftUp, this);
            // Ctrl+Click: take the link before the agent sees the click
            terminal->RegisterTextClickedFilter([](const std::string&) -> bool { return true; });
            terminal->Bind(wxEVT_TERMINAL_APP_SELECTION_CHANGED, &AgentTerminal::OnAppSelectionChanged, this);
        }
    }
    Layout();

    EventNotifier::Get()->Bind(wxEVT_BUILTIN_TERMINAL_THEME_CHANGED, &AgentTerminal::OnTerminalThemeChanged, this);
    EventNotifier::Get()->Bind(
        wxEVT_BUILTIN_TERMINAL_SETTINGS_CHANGED, &AgentTerminal::OnTerminalSettingsChanged, this);
}

AgentTerminal::~AgentTerminal()
{
    EventNotifier::Get()->Unbind(wxEVT_BUILTIN_TERMINAL_THEME_CHANGED, &AgentTerminal::OnTerminalThemeChanged, this);
    EventNotifier::Get()->Unbind(
        wxEVT_BUILTIN_TERMINAL_SETTINGS_CHANGED, &AgentTerminal::OnTerminalSettingsChanged, this);
}

wxTerminalViewCtrl* AgentTerminal::GetTerminal() const
{
    CHECK_PTR_RET_NULL(m_terminal);
    return m_terminal->GetCtrl();
}

void AgentTerminal::OnUserInput(wxEvent& event)
{
    event.Skip();
    m_last_input = wxGetUTCTimeMillis();
}

wxString AgentTerminal::FindAddress(const wxPoint& pt) const
{
    const auto cell = GetTerminal()->PointToCell(pt);
    const auto last_cell = GetTerminal()->PointToCell(wxPoint(GetTerminal()->GetClientSize().x - 1, pt.y));
    if (!cell || !last_cell) {
        return {};
    }
    std::vector<std::u32string> rows;
    for (size_t i = 0; i < GetTerminal()->GetLinesOnScreen(); ++i) {
        std::u32string row;
        for (const wxUniChar c : GetTerminal()->GetViewLine(i)) {
            row += static_cast<char32_t>(c.GetValue());
        }
        rows.push_back(std::move(row));
    }
    wxString address;
    for (const char32_t c : AgentLinks::FindAt(rows, cell->y, cell->x, last_cell->x + 1)) {
        address << wxUniChar(static_cast<wxUniChar::value_type>(c));
    }
    return address;
}

void AgentTerminal::OnLeftDown(wxMouseEvent& event)
{
    event.Skip();
    m_pressed_pt = event.GetPosition();
    m_pressed_address = FindAddress(m_pressed_pt);
}

void AgentTerminal::OnLeftUp(wxMouseEvent& event)
{
    event.Skip();
    // A normal click on an address opens it too: the agents underline it below the mouse, but in the lock they have no
    // browser. With Ctrl the terminal itself sends the event
    const wxPoint moved = event.GetPosition() - m_pressed_pt;
    const int tolerance = FromDIP(4);
    if (m_pressed_address.empty() || event.HasAnyModifiers() || std::abs(moved.x) > tolerance ||
        std::abs(moved.y) > tolerance) {
        return;
    }
    clCommandEvent link{wxEVT_BUILTIN_TERMINAL_TEXT_LINK_CLICKED};
    link.SetEventObject(GetTerminal());
    link.SetString(m_pressed_address);
    m_pressed_address.clear(); // the second click of a double click must not ask again
    EventNotifier::Get()->AddPendingEvent(link);
}

void AgentTerminal::OnAppSelectionChanged(wxTerminalEvent& event)
{
    // An agent may fill the clipboard only as the answer to something that the user just did (for example /copy, or a
    // selection with the mouse). Else it could put a command there that the user pastes into another terminal
    constexpr int kMaxAge = 2000;
    event.Skip(wxGetUTCTimeMillis() - m_last_input <= kMaxAge);
}

void AgentTerminal::OnTerminalThemeChanged(clCommandEvent& event)
{
    event.Skip();
    auto newTheme = clGetManager()->GetTerminalManager()->GetActiveTheme();
    if (GetTerminal())
        GetTerminal()->SetTheme(newTheme);
}

void AgentTerminal::OnTerminalSettingsChanged(clCommandEvent& event)
{
    event.Skip();
    if (GetTerminal()) {
        GetTerminal()->ShowProgressBar(TerminalSettings::Load().m_showProgressBar);
    }
}
