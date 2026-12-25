#pragma once

#include "cl_command_event.h"

#include <wx/panel.h>

class TerminalHost;
class wxTerminalEvent;
class wxTerminalViewCtrl;

/// A terminal that runs an agent. The terminal lives in this panel, so its progress bar can be shown above it:
///
///   AgentTerminal (wxPanel)
///     | wxBoxSizer (vertical)
///         | TerminalHost
///
/// Destroy the panel to destroy the terminal (this also ends the process that runs in it).
class AgentTerminal : public wxPanel
{
public:
    /// Open a new terminal that runs `shellCommand`.
    /// `GetTerminal()` returns nullptr if the terminal could not be opened.
    AgentTerminal(wxWindow* parent, const wxString& shellCommand);
    ~AgentTerminal() override;

    wxTerminalViewCtrl* GetTerminal() const;

    /// The whole web address where the user pressed the mouse button the last time, or an empty text
    const wxString& GetPressedAddress() const { return m_pressed_address; }

private:
    void OnTerminalThemeChanged(clCommandEvent& event);
    void OnTerminalSettingsChanged(clCommandEvent& event);
    void OnUserInput(wxEvent& event);
    void OnAppSelectionChanged(wxTerminalEvent& event);
    void OnLeftDown(wxMouseEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    wxString FindAddress(const wxPoint& pt) const;

    TerminalHost* m_terminal{nullptr};
    wxLongLong m_last_input{0}; ///< when the user last pressed a key or clicked in the terminal
    wxPoint m_pressed_pt{wxDefaultPosition};
    wxString m_pressed_address;
};
