#pragma once

#include "AgentDescription.hpp"
#include "AgentHostUI.hpp"
#include "AgentManager.hpp"
#include "cl_command_event.h"
#include "macros.h"
#include "terminal_event.h"

#include <memory>
#include <wx/infobar.h>
#include <wx/splitter.h>
#include <wx/timer.h>

class AgentTerminal;
class ReviewBuddy;
class TabStatusIcon;
class wxTerminalViewCtrl;

struct AgentInfo {
    const AgentDescription* agent = nullptr;
    wxString workingDirectory;
};

class AgentHostPage : public AgentHostPageBase
{
public:
    AgentHostPage(wxBookCtrlBase* parent);
    ~AgentHostPage() override;

    /// The main agent's terminal
    wxTerminalViewCtrl* GetTerminal() const;
    void StartAgentHost(const AgentInfo& info);

    /// Pass the focus to the main agent's terminal (if it was created)
    void SetFocus() override;
    const AgentInfo& GetInfo() const { return m_agentInfo; }

protected:
    void OnFocus(wxFocusEvent& event) override;
    void OnBookPageChanged(wxBookCtrlEvent& event);
    void OnThemeChanged(clCommandEvent& event);
    void OnTerminalLink(clCommandEvent& event);
    void OnTerminalBell(clCommandEvent& event);
    void OnTerminalTerminated(clCommandEvent& event);
    void OnTerminalTitleChanged(clCommandEvent& event);
    /// The main agent reported its status. Tell the user when the agent needs them (a tab icon, and the taskbar or Dock
    /// icon) when they are not looking at this page. Nothing is done during a review: the main agent stops on purpose,
    /// to hand the control to the reviewer. The status of the reviewer is used for the spinner only.
    void OnTerminalProgramStatus(clCommandEvent& event);
    /// Show `state` on our tab (see TabStatusIcon), but a spinner while the reviewer works.
    /// @param notify Show the icons that ask for the user (Blocked and Done)
    void UpdateTabIcon(wxTerminalProgramState state, bool notify);
    /// Put the icon of the agent (for example Claude Code) on our tab. The status icons (see UpdateTabIcon) are
    /// shown over it, and it comes back when they go
    void UpdateAgentIcon();
    void OnContextMenu(wxContextMenuEvent& event);
    void OnFindInFilesShowing(clFindInFilesEvent& event);
    void OnOpenResourceShowing(clOpenResourceEvent& event);
    /// Open `text` as a URL, folder, file or symbol (same as clicking a link in the terminal)
    void OpenText(const wxString& text);
    /// Start the agent in a new lock
    void RestartAgentHost(AgentManager::Conversation conversation);
    /// The agent is not running: say why, and offer what can be done now
    void ShowEndPanel(const wxString& text);
    void OnAgentStopped(clCommandEvent& event);
    void OnEndTimer(wxTimerEvent& event);
    void OnActivity(clCommandEvent& event);
    void OnToolStop(wxCommandEvent& event);
    void OnToolChanges(wxCommandEvent& event);
    void OnShowTerminal(wxCommandEvent& event);
    void OnGrepWorkspace(wxCommandEvent& event);
    void OnGrepWorkspaceUI(wxUpdateUIEvent& event);
    /// First line of the terminal selection (empty if nothing is selected)
    wxString GetSelectedLine(wxTerminalViewCtrl* terminal) const;
    /// The terminal of the reviewer, or nullptr
    wxTerminalViewCtrl* GetReviewTerminal() const;
    /// The agent terminal (main or reviewer) that has the keyboard focus, or nullptr
    wxTerminalViewCtrl* GetFocusedTerminal() const;
    /// The agent terminal (main or reviewer) that has a selection (the focused one first), or nullptr. The selection
    /// is the mouse selection of the terminal or, if there is none, the text the application copied (OSC 52).
    wxTerminalViewCtrl* GetSelectionTerminal() const;

    // The toolbar
    /// (Re)create the tools. Called again when the theme changes, to load the icons of the new theme.
    void BuildToolbar();
    void OnBitmapsUpdated(clCommandEvent& event);
    void OnToolRestart(wxCommandEvent& event);
    /// The button and its drop-down arrow: a menu to pick the agent of the review (or to manage the running review)
    void OnToolReviewBuddy(wxAuiToolBarEvent& event);
    void OnToolCopy(wxCommandEvent& event);
    void OnToolPaste(wxCommandEvent& event);
    void OnToolCopyUI(wxUpdateUIEvent& event);
    /// The agent terminal (main or reviewer) that has something to copy (the focused one first), or nullptr: a mouse
    /// selection, or the text the application copied (OSC 52)
    wxTerminalViewCtrl* GetCopyTerminal() const;
    void OnToolFindInFiles(wxCommandEvent& event);
    void OnToolOpenResource(wxCommandEvent& event);
    void OnToolHasTerminalUI(wxUpdateUIEvent& event);
    void OnToolSelectionUI(wxUpdateUIEvent& event);
    /// Run the main frame command `name` (a menu item), with the dialog filled from our selection
    void RunFrameCommand(const char* name);
    void SearchInWorkspace(const wxString& text);

    // Review Buddy: a second agent that reviews the unpushed work of the main one, in a pane next to it
    /// Can a review buddy be launched from this page? If not, `whyNot` says why.
    bool CanHaveReviewBuddy(wxString& whyNot);
    bool HasGitRepo();
    void LaunchReviewBuddy(const AgentDescription* reviewer, bool risks);
    /// Starts the reviewer with `prompt` as its first message in `folder`, relative to the working directory.
    wxTerminalViewCtrl* StartReviewer(const AgentDescription& reviewer, const wxString& prompt, const wxString& folder);
    /// Destroys the reviewer's pane and terminal without changing focus or splitter state.
    void DestroyReviewPane();
    void CloseReviewBuddy();
    void OpenLatestReview();
    void DismissNotice();
    void FocusTerminal(wxTerminalViewCtrl* terminal);
    /// Append the items to manage the current review (resend, stop, open the latest review, close) to `menu`
    void AppendReviewControls(wxMenu& menu);

private:
    wxBookCtrlBase* m_book{nullptr};
    wxSplitterWindow* m_splitter{nullptr};
    wxInfoBar* m_infoBar{nullptr};
    // The panes of the splitter: each holds a terminal
    AgentTerminal* m_agentTerminal{nullptr};
    AgentTerminal* m_reviewAgentTerminal{nullptr};
    wxPanel* m_endPanel{nullptr};
    wxString m_lockId;       ///< of the main agent
    wxString m_reviewLockId; ///< of the reviewer
    long long m_startTime{0};
    wxTimer m_endTimer;    ///< until the last words of the agent are here
    bool m_stopped{false}; ///< by Force Stop
    std::unique_ptr<ReviewBuddy> m_review;
    // The icon on our tab: a spinner while the agent (or the reviewer) works, a pulse while the agent waits for the
    // user, a check mark when it is done. Created when the first status arrives, as the page must be in the book.
    std::unique_ptr<TabStatusIcon> m_tabIcon;
    // True while a toolbar button runs a main frame command: the toolbar click does not need the terminal to have the
    // focus, so the dialog is filled from the terminal that has a selection
    bool m_fillFromSelection{false};
    AgentInfo m_agentInfo;
    // The last state that the main agent reported: the user is told only when the state changes
    wxTerminalProgramState m_lastAgentState{wxTerminalProgramState::Clear};
    // The same for the reviewer (Clear when there is no reviewer)
    wxTerminalProgramState m_lastReviewState{wxTerminalProgramState::Clear};
};
