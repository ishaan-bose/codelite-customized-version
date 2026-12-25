#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "cl_command_event.h"
#include "terminal_view.h"

#include <wx/dialog.h>
#include <wx/timer.h>
#include <wx/weakref.h>

class wxButton;
class wxGauge;
class wxStaticText;
class wxTextCtrl;

/// Installs Xmake in the home folder, after the user agreed. It never uses "sudo": when programs of the system are
/// missing, it writes the command in a terminal and the user presses Enter there. That is why this window does not
/// block the others
class clXmakeSetupDlg : public wxDialog
{
public:
    /// Show the window. There is only one
    static void Open(wxWindow* parent);

private:
    enum class State { kReady, kRunning, kDone, kFailed };

    explicit clXmakeSetupDlg(wxWindow* parent);
    ~clXmakeSetupDlg() override;

    void CheckPrograms();
    void SetState(State state);
    void UpdateLayout();
    void OnInstall(wxCommandEvent& event);
    void OnTerminal(wxCommandEvent& event);
    void OnCopyCommand(wxCommandEvent& event);
    void OnCancel(wxCommandEvent& event);
    void OnClose(wxCloseEvent& event);
    void OnOutput(clProcessEvent& event);
    void OnTerminated(clProcessEvent& event);
    void OnTimer(wxTimerEvent& event);
    void TypeCommand();

    State m_state = State::kReady;
    wxString m_command; // installs the missing programs of the system
    bool m_can_install = false;
    bool m_is_stopped = false;
    wxStaticText* m_text = nullptr;
    wxStaticText* m_missing = nullptr;
    wxTextCtrl* m_commandText = nullptr;
    wxButton* m_terminal = nullptr;
    wxButton* m_copy = nullptr;
    wxStaticText* m_status = nullptr;
    wxGauge* m_gauge = nullptr;
    wxTextCtrl* m_log = nullptr;
    wxButton* m_install = nullptr;
    wxButton* m_cancel = nullptr;
    IProcess* m_process = nullptr;
    wxTimer m_timer;
    wxWeakRef<wxTerminalViewCtrl> m_new_terminal; // m_command is not written in it yet
    int m_ticks_to_type = 0;
};
