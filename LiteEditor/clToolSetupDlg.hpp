#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "Python/clPython.hpp"
#include "clWindowsSetup.hpp"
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

class wxBoxSizer;

/// Installs the build tool of a language in the home folder, after the user agreed. It never uses "sudo": when programs
/// of the system are missing, it writes the command in a terminal and the user presses Enter there. That is why this
/// window does not block the others
class clToolSetupDlg : public wxDialog
{
public:
    /// Show the window. There is only one for each tool
    static void OpenXmake(wxWindow* parent);
    static void OpenRust(wxWindow* parent);
    static void OpenPython(wxWindow* parent);
    /// "Set Up This Computer": the user ticks C++, Rust, Python and AI agents, and the window installs all that is
    /// missing
    static void OpenComputer(wxWindow* parent);

protected:
    clToolSetupDlg(wxWindow* parent, const wxString& tool, const wxString& title);
    ~clToolSetupDlg() override;
    /// Call this after the constructor
    void Start();

    /// Is it installed? Then this window has nothing to do
    virtual bool IsInstalled() const = 0;
    /// What the window installs, from where, to which folder, and how large it is
    virtual wxString GetDescription() const = 0;
    virtual wxString GetDoneText() const = 0;
    /// A shell script and its arguments. It writes its steps as lines that start with "@". Empty: there is no script
    virtual wxString GetScript() const { return {}; }
    virtual std::vector<wxString> GetScriptArguments() const { return {}; }
    /// Programs that start after the script, without a shell
    virtual std::vector<clPython::Step> GetSteps() const { return {}; }
    /// The script ended, and something is new. Tell the others about it
    virtual void SendDone() const = 0;
    using Programs = std::vector<wxString>;
    /// Programs of the system, with the names of clSystemPackages. Without `needed` it can not be installed, and the
    /// others are for its projects
    virtual Programs GetMissingPrograms(bool needed) const = 0;
    /// One more command for the terminal, and what it installs. Empty when it is not needed
    virtual wxString GetExtraCommand(wxString& name) const
    {
        wxUnusedVar(name);
        return {};
    }
    /// The programs of the system were checked again
    virtual void OnChecked() {}
    /// Something else must be installed now
    void Restart();
    bool IsRunning() const { return m_state == State::kRunning; }
    wxBoxSizer* GetTopSizer() const { return m_top; }

private:
    enum class State { kReady, kRunning, kDone, kFailed };

    void CheckPrograms();
    bool IsReady() const { return IsInstalled() && m_missing_text.empty(); }
    void SetState(State state);
    void UpdateLayout();
    void OnThemeChanged(clCommandEvent& event);
    void OnInstall(wxCommandEvent& event);
    void OnTerminal(wxCommandEvent& event);
    void OnCopyCommand(wxCommandEvent& event);
    void OnCancel(wxCommandEvent& event);
    void OnClose(wxCloseEvent& event);
    void OnOutput(clProcessEvent& event);
    void OnTerminated(clProcessEvent& event);
    void OnTimer(wxTimerEvent& event);
    void TypeCommand();
    bool StartStep();
    void RememberWhatWasInstalled();
    bool StartNextStep();
    void AppendToLog(const wxString& text);

    wxString m_tool;
    State m_state = State::kReady;
    wxString m_command; // installs the missing programs of the system
    wxString m_missing_text;
    bool m_can_install = false;
    std::optional<int> m_exit_code; ///< of the step that ended last
    bool m_is_stopped = false;
    bool m_is_cleaning = false;                ///< Windows: the partly installed files are removed now
    std::vector<clWindowsSetup::Part> m_parts; ///< Windows: what this setup installs
    wxBoxSizer* m_top = nullptr;               // for the controls of a subclass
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
    std::vector<clPython::Step> m_steps; // that did not end yet, the first one runs
    wxString m_step_output;
    wxTimer m_timer;
    wxWeakRef<wxTerminalViewCtrl> m_new_terminal; // m_command is not written in it yet
    int m_ticks_to_type = 0;
};
