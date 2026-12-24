#include "AgentTerminal.hpp"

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
