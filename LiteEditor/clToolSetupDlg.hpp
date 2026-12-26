#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "cl_command_event.h"
#include "terminal_view.h"

#include <vector>
#include <wx/dialog.h>
#include <wx/timer.h>
#include <wx/weakref.h>

class wxButton;
class wxGauge;
class wxStaticText;
class wxTextCtrl;

/// Installs the build tool of a language in the home folder, after the user agreed. It never uses "sudo": when programs
/// of the system are missing, it writes the command in a terminal and the user presses Enter there. That is why this
/// window does not block the others
class clToolSetupDlg : public wxDialog
{
public:
    /// Show the window. There is only one for each tool
    static void OpenXmake(wxWindow* parent);
    static void OpenRust(wxWindow* parent);

protected:
    clToolSetupDlg(wxWindow* parent, const wxString& tool);
    ~clToolSetupDlg() override;
    /// Call this after the constructor
    void Start();

    /// Is it installed? Then this window has nothing to do
    virtual bool IsInstalled() const = 0;
    /// What the window installs, from where, to which folder, and how large it is
    virtual wxString GetDescription() const = 0;
    virtual wxString GetDoneText() const = 0;
    /// A shell script and its arguments. It writes its steps as lines that start with "@"
    virtual const char* GetScript() const = 0;
    virtual std::vector<wxString> GetScriptArguments() const = 0;
    virtual wxEventType GetDoneEvent() const = 0;
    /// Programs of the system. Without `needed` it can not be installed, and the others are for its projects
    virtual wxArrayString GetMissingPrograms(bool needed) const = 0;

private:
    enum class State { kReady, kRunning, kDone, kFailed };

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

    wxString m_tool;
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
