#include "AgentHostPage.hpp"

#include "AgentDialogs.hpp"
#include "AgentTerminal.hpp"
#include "ColoursAndFontsManager.h"
#include "Keyboard/clKeyboardManager.h"
#include "ReviewBuddy.hpp"
#include "StringUtils.h"
#include "TabStatusIcon.hpp"
#include "aui/clAuiToolBarArt.h"
#include "aui/cl_aui_tool_stickness.h"
#include "bitmap_loader.h"
#include "clFileSystemEvent.h"
#include "clProcessLock.hpp"
#include "clStrings.h"
#include "clThemedSplitterWindow.h"
#include "cl_config.h"
#include "codelite_events.h"
#include "environmentconfig.h"
#include "globals.h"
#include "open_resource_dialog.h"
#include "search_thread.h"
#include "terminal_view.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <functional>
#include <utility>
#include <wx/app.h>
#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/tokenzr.h>
#include <wx/toplevel.h>
#include <wx/xrc/xmlres.h>

namespace
{
// The toolbar buttons (the names are turned into IDs with XRCID)
constexpr const char* kToolStop = "agent_host_stop";
constexpr const char* kToolChanges = "agent_host_changes";
constexpr const char* kToolRestart = "agent_host_restart";
constexpr const char* kToolReviewBuddy = "agent_host_review_buddy";
constexpr const char* kToolFindInFiles = "agent_host_find_in_files";
constexpr const char* kToolOpenResource = "agent_host_open_resource";
constexpr const char* kToolCopy = "agent_host_copy";
constexpr const char* kToolPaste = "agent_host_paste";

/// `text` followed by the keyboard shortcut that is assigned to the command `command` in CodeLite, on its own row.
/// No shortcut is added when `command` is nullptr (the button has no command) or no shortcut is assigned to it.
wxString WithShortcut(const wxString& text, const char* command)
{
    if (command == nullptr) {
        return text;
    }
    const auto shortcut = clKeyboardManager::Get()->GetShortcutForCommand(wxString(command));
    return shortcut.IsOk() ? text + "\n" + shortcut.DisplayString() : text;
}

/// The icon of an agent, for the current theme
wxBitmap LoadAgentIcon(const AgentDescription& agent) { return clGetManager()->GetStdIcons()->LoadBitmap(agent.icon); }

wxString ToShellCommand(const wxArrayString& args)
{
    wxString command;
    for (const wxString& arg : args) {
        command << (command.empty() ? "" : " ") << clProcessLock::Quote(arg);
    }
    return command;
}

/// An agent that ends so early did not start: do not close the page, or the user would not see why
constexpr long long kStartMs = 10 * 1000;
} // namespace

#define CHECK_CAN_HANDLE_EVENT(event)              \
    if (event.GetEventObject() != GetTerminal()) { \
        event.Skip();                              \
        return;                                    \
    }

AgentHostPage::AgentHostPage(wxBookCtrlBase* parent)
    : AgentHostPageBase(parent)
    , m_book(parent)
{
#ifndef __WXMSW__
    // Clicking on the tab label with the mouse does not move the focus to the page (GTK keeps it on the tab),
    // so we set the focus on the terminal when our page becomes the selected one.
    m_book->Bind(wxEVT_BOOK_PAGE_CHANGED, &AgentHostPage::OnBookPageChanged, this);
#endif

    // The toolbar. The tools are created by BuildToolbar() (again on a theme change), the events are bound once.
    m_auibar->Bind(wxEVT_MENU, &AgentHostPage::OnToolStop, this, XRCID(kToolStop));
    m_auibar->Bind(wxEVT_MENU, &AgentHostPage::OnToolChanges, this, XRCID(kToolChanges));
    m_auibar->Bind(wxEVT_UPDATE_UI, &AgentHostPage::OnToolHasTerminalUI, this, XRCID(kToolStop));
    m_auibar->Bind(wxEVT_MENU, &AgentHostPage::OnToolRestart, this, XRCID(kToolRestart));
    m_auibar->Bind(wxEVT_AUITOOLBAR_TOOL_DROPDOWN, &AgentHostPage::OnToolReviewBuddy, this, XRCID(kToolReviewBuddy));
    m_auibar->Bind(wxEVT_MENU, &AgentHostPage::OnToolCopy, this, XRCID(kToolCopy));
    m_auibar->Bind(wxEVT_MENU, &AgentHostPage::OnToolPaste, this, XRCID(kToolPaste));
    m_auibar->Bind(wxEVT_UPDATE_UI, &AgentHostPage::OnToolCopyUI, this, XRCID(kToolCopy));
    m_auibar->Bind(wxEVT_UPDATE_UI, &AgentHostPage::OnToolHasTerminalUI, this, XRCID(kToolPaste));
    m_auibar->Bind(wxEVT_MENU, &AgentHostPage::OnToolFindInFiles, this, XRCID(kToolFindInFiles));
    m_auibar->Bind(wxEVT_MENU, &AgentHostPage::OnToolOpenResource, this, XRCID(kToolOpenResource));
    m_auibar->Bind(wxEVT_UPDATE_UI, &AgentHostPage::OnToolHasTerminalUI, this, XRCID(kToolReviewBuddy));
    m_auibar->Bind(wxEVT_UPDATE_UI, &AgentHostPage::OnToolSelectionUI, this, XRCID(kToolFindInFiles));
    m_auibar->Bind(wxEVT_UPDATE_UI, &AgentHostPage::OnToolSelectionUI, this, XRCID(kToolOpenResource));

    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &AgentHostPage::OnBitmapsUpdated, this);
    BuildToolbar();

    // A notice from the review buddy (hidden until there is something to say)
    m_infoBar = new wxInfoBar(this);
    GetSizer()->Add(m_infoBar, wxSizerFlags().Expand());

    // The main agent fills the page. The reviewer, when there is one, opens in a pane next to it.
    m_splitter = new clThemedSplitterWindow(this);
    m_splitter->SetMinimumPaneSize(FromDIP(150));
    m_splitter->SetSashGravity(0.5);
    GetSizer()->Add(m_splitter, wxSizerFlags(1).Expand());

    EventNotifier::Get()->Bind(wxEVT_BUILTIN_TERMINAL_TEXT_LINK_CLICKED, &AgentHostPage::OnTerminalLink, this);
    EventNotifier::Get()->Bind(wxEVT_BUILTIN_TERMINAL_TERMINATED, &AgentHostPage::OnTerminalTerminated, this);
    EventNotifier::Get()->Bind(wxEVT_BUILTIN_TERMINAL_TITLE_CHANGED, &AgentHostPage::OnTerminalTitleChanged, this);
    EventNotifier::Get()->Bind(wxEVT_BUILTIN_TERMINAL_BELL, &AgentHostPage::OnTerminalBell, this);
    EventNotifier::Get()->Bind(wxEVT_BUILTIN_TERMINAL_PROGRAM_STATUS, &AgentHostPage::OnTerminalProgramStatus, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &AgentHostPage::OnThemeChanged, this);
    EventNotifier::Get()->Bind(wxEVT_FINDINFILES_DLG_SHOWING, &AgentHostPage::OnFindInFilesShowing, this);
    EventNotifier::Get()->Bind(wxEVT_OPEN_RESOURCE_SHOWING, &AgentHostPage::OnOpenResourceShowing, this);
    m_endTimer.SetOwner(this);
    Bind(wxEVT_TIMER, &AgentHostPage::OnEndTimer, this, m_endTimer.GetId());
    EventNotifier::Get()->Bind(wxEVT_AGENT_STOPPED, &AgentHostPage::OnAgentStopped, this);
    EventNotifier::Get()->Bind(wxEVT_AGENT_ACTIVITY, &AgentHostPage::OnActivity, this);
    if (auto frame = EventNotifier::Get()->TopFrame()) {
        frame->Bind(wxEVT_MENU, &AgentHostPage::OnShowTerminal, this, XRCID("show_terminal_pane"));
    }
}

AgentHostPage::~AgentHostPage()
{
    // The review folder is deleted with ReviewBuddy only after its terminal is asked to close. On Windows the
    // process may still hold the directory briefly; ReviewBuddy logs and leaves it if removal then fails.
    DestroyReviewPane();
    m_review.reset();
    // The user closed the tab: nothing of the agent stays behind
    if (!m_lockId.empty() && AgentManager::Get() != nullptr) {
        AgentLocks::Get().Stop(m_lockId);
    }
#ifndef __WXMSW__
    m_book->Unbind(wxEVT_BOOK_PAGE_CHANGED, &AgentHostPage::OnBookPageChanged, this);
#endif
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &AgentHostPage::OnBitmapsUpdated, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &AgentHostPage::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILTIN_TERMINAL_TEXT_LINK_CLICKED, &AgentHostPage::OnTerminalLink, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILTIN_TERMINAL_TERMINATED, &AgentHostPage::OnTerminalTerminated, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILTIN_TERMINAL_TITLE_CHANGED, &AgentHostPage::OnTerminalTitleChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILTIN_TERMINAL_BELL, &AgentHostPage::OnTerminalBell, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILTIN_TERMINAL_PROGRAM_STATUS, &AgentHostPage::OnTerminalProgramStatus, this);
    EventNotifier::Get()->Unbind(wxEVT_FINDINFILES_DLG_SHOWING, &AgentHostPage::OnFindInFilesShowing, this);
    EventNotifier::Get()->Unbind(wxEVT_OPEN_RESOURCE_SHOWING, &AgentHostPage::OnOpenResourceShowing, this);
    EventNotifier::Get()->Unbind(wxEVT_AGENT_STOPPED, &AgentHostPage::OnAgentStopped, this);
    EventNotifier::Get()->Unbind(wxEVT_AGENT_ACTIVITY, &AgentHostPage::OnActivity, this);

    if (auto frame = EventNotifier::Get()->TopFrame()) {
        frame->Unbind(wxEVT_MENU, &AgentHostPage::OnShowTerminal, this, XRCID("show_terminal_pane"));
    }
}

void AgentHostPage::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    CHECK_PTR_RET(GetTerminal());

    auto lexer = ColoursAndFontsManager::Get().GetLexer("text");
    CHECK_COND_RET(lexer);
    auto font = lexer->GetFontForStyle(0, this);
    for (auto* terminal : {GetTerminal(), GetReviewTerminal()}) {
        if (terminal == nullptr) {
            continue;
        }
        auto theme = terminal->GetTheme();
        theme.font = font;
        terminal->SetTheme(theme);
    }
}

void AgentHostPage::OnTerminalTitleChanged(clCommandEvent& event)
{
    CHECK_CAN_HANDLE_EVENT(event);
    CHECK_PTR_RET(GetTerminal());
    wxString new_title = event.GetString();
    new_title.Trim().Trim(false);
    if (new_title.empty()) {
        new_title = m_agentInfo.agent->name;
    }

    auto book = clGetManager()->GetMainNotebook();
    int where = book->FindPage(this);
    if (where != wxNOT_FOUND) {
        book->SetPageText(where, new_title);
    }
}

void AgentHostPage::UpdateTabIcon(wxTerminalProgramState state, bool notify)
{
    // The spinner is on our tab while the main agent or the reviewer works
    if (m_lastReviewState == wxTerminalProgramState::Working) {
        state = wxTerminalProgramState::Working;
    }

    if (!m_tabIcon) {
        // Nothing to show, and nothing to remove
        if (state != wxTerminalProgramState::Working && state != wxTerminalProgramState::Blocked &&
            state != wxTerminalProgramState::Done) {
            return;
        }
        m_tabIcon = std::make_unique<TabStatusIcon>(clTabIconBook::From(clGetManager()->GetMainNotebook()), this);
    }
    // The icon of the agent is put back as it is when a status icon is removed (the tab gives it smaller on a screen
    // with a scale)
    m_tabIcon->SetBaseIcon(LoadAgentIcon(*m_agentInfo.agent));
    m_tabIcon->SetAttentionEnabled(notify);
    m_tabIcon->SetState(state);
}

void AgentHostPage::OnTerminalProgramStatus(clCommandEvent& event)
{
    // The reviewer: only its spinner is used (its other states are for the reviewer's pane)
    if (GetReviewTerminal() != nullptr && event.GetEventObject() == GetReviewTerminal()) {
        event.Skip();
        const auto reviewState = static_cast<wxTerminalProgramState>(event.GetInt());
        if (std::exchange(m_lastReviewState, reviewState) != reviewState) {
            // Only the spinner depends on the reviewer: a change of the reviewer never asks for the user
            UpdateTabIcon(m_lastAgentState == wxTerminalProgramState::Working ? wxTerminalProgramState::Working
                                                                              : wxTerminalProgramState::Idle,
                          false);
        }
        return;
    }

    CHECK_CAN_HANDLE_EVENT(event);
    CHECK_PTR_RET(GetTerminal());

    const auto state = static_cast<wxTerminalProgramState>(event.GetInt());
    const auto previous = std::exchange(m_lastAgentState, state);

    // Only a change is reported (a working agent reports its progress again and again).
    if (state == previous) {
        return;
    }

    // The user gave the agent something to do: Undo goes back to now
    if (state == wxTerminalProgramState::Working) {
        AgentManager::Get()->OnTaskStarted();
    }

    // The agent is done and may have changed files: let the others (the git view, for example) refresh.
    // This does not depend on the notification settings.
    if (state == wxTerminalProgramState::Done) {
        clFileSystemEvent modifiedEvent{wxEVT_FILE_MODIFIED_EXTERNALLY};
        EventNotifier::Get()->AddPendingEvent(modifiedEvent);
    }

    // The icon on the tab: a spinner while the agent works (also when the tab is selected: it only shows the state, so
    // it does not depend on the notification settings). A pulse while the agent waits for the user, and a check mark
    // when it is done, until the user comes back to the page (not when the tab is selected, and no icon for an error).
    //
    // During a review the main agent stops on purpose, to hand the control to the reviewer: do not bother the user.
    // And not if the user turned the notifications off (Terminal settings).
    const bool notify = !m_review && TerminalSettings::Load().m_notifyWhenDone;
    UpdateTabIcon(state, notify);
    if (!notify) {
        return;
    }

    // The agent is waiting for the user and CodeLite is in the background: the Dock icon bounces on macOS, the
    // taskbar button flashes on Windows. A finished task can wait.
    if (state == wxTerminalProgramState::Blocked && !wxTheApp->IsActive()) {
        if (auto* frame = dynamic_cast<wxTopLevelWindow*>(wxTheApp->GetTopWindow())) {
            frame->RequestUserAttention(wxUSER_ATTENTION_INFO);
        }
    }
}

void AgentHostPage::OnTerminalTerminated(clCommandEvent& event)
{
    if (GetReviewTerminal() != nullptr && event.GetEventObject() == GetReviewTerminal()) {
        // The reviewer quit: close its pane, as the page closes when the main agent exits.
        event.Skip();
        CallAfter(&AgentHostPage::CloseReviewBuddy);
        return;
    }
    CHECK_CAN_HANDLE_EVENT(event);
    CHECK_PTR_RET(GetTerminal());
    if (m_stopped) {
        return; // Force Stop: OnAgentStopped() shows what the user can do now
    }

    if (wxGetUTCTimeMillis().GetValue() - m_startTime < kStartMs) {
        // The last output of the program arrives a moment after this event
        m_endTimer.StartOnce(150);
        return;
    }
    CallAfter([this]() {
        if (m_stopped) {
            return;
        }
        auto book = clGetManager()->GetMainNotebook();
        int where = book->FindPage(this);
        if (where != wxNOT_FOUND) {
            book->DeletePage(where);
        }
    });
}

void AgentHostPage::OnEndTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (GetTerminal() == nullptr || m_stopped) {
        return;
    }
    // The unused rows of the screen are lines too, so count the lines of the text
    wxArrayString lines = ::wxStringTokenize(GetTerminal()->GetText().Trim(), "\n", wxTOKEN_RET_EMPTY);
    if (lines.size() > 30) {
        lines.RemoveAt(0, lines.size() - 30);
    }
    const wxString output = wxJoin(lines, '\n', 0).Trim(false);
    ShowEndPanel(_("The agent ended by itself. Its last words were:") + "\n\n" + output);
}

void AgentHostPage::OnActivity(clCommandEvent& event)
{
    event.Skip();
    if (event.GetFileName() == "warning") {
        m_infoBar->ShowMessage(_("The AI says: ") + event.GetString(), wxICON_WARNING);
    }
}

void AgentHostPage::OnToolStop(wxCommandEvent& event)
{
    wxUnusedVar(event);
    AgentManager::Get()->StopAll();
}

void AgentHostPage::OnToolChanges(wxCommandEvent& event)
{
    wxUnusedVar(event);
    CallAfter([]() { ShowAgentChanges(false); });
}

void AgentHostPage::OnAgentStopped(clCommandEvent& event)
{
    event.Skip();
    if (GetTerminal() == nullptr) {
        return;
    }
    m_stopped = true;
    // Later: this event can come from the toolbar or from a menu of the terminal
    CallAfter(&AgentHostPage::ShowEndPanel,
              event.GetInt() == 1
                  ? _("Stopped. The agent and everything that it started have ended. Your files are as they are now.")
                  : _("CodeLite could not end everything. Restart the computer if a program of the AI still runs."));
}

void AgentHostPage::ShowEndPanel(const wxString& text)
{
    if (m_agentTerminal == nullptr) {
        return;
    }
    wxWindowUpdateLocker locker{this};
    CloseReviewBuddy();
    UpdateTabIcon(wxTerminalProgramState::Idle, false);
    m_lastAgentState = wxTerminalProgramState::Clear;

    m_endPanel = new wxPanel(m_splitter);
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    m_endPanel->SetSizer(sizer);
    wxString label = text;
    label.Replace("&", "&&");
    auto* message = new wxStaticText(m_endPanel, wxID_ANY, label);
    message->Wrap(FromDIP(600));
    sizer->AddStretchSpacer();
    sizer->Add(message, wxSizerFlags().Center().Border(wxALL, 20));
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    const auto add = [&](const wxString& name, std::function<void()> action) {
        auto* button = new wxButton(m_endPanel, wxID_ANY, name);
        button->Bind(wxEVT_BUTTON, [this, action = std::move(action)](wxCommandEvent&) { CallAfter(action); });
        buttons->Add(button, wxSizerFlags().Border(wxALL, 5));
    };
    add(_("Continue"), [this]() { RestartAgentHost(AgentManager::Conversation::kAfterStop); });
    add(_("New Conversation"), [this]() { RestartAgentHost(AgentManager::Conversation::kNew); });
    add(_("Show or Undo Changes..."), []() { ShowAgentChanges(false); });
    sizer->Add(buttons, wxSizerFlags().Center());
    sizer->AddStretchSpacer();

    m_splitter->ReplaceWindow(m_agentTerminal, m_endPanel);
    wxDELETE(m_agentTerminal);
    m_lockId.clear();
    m_splitter->UpdateSize();
    m_endPanel->Layout();
}

namespace
{
/// The first line of `text`, trimmed.
wxString FirstLine(const wxString& text) { return text.BeforeFirst('\n').BeforeFirst('\r').Trim().Trim(false); }

/// The text to search for, taken from the selection of `terminal`: first line of the terminal selection. If it is
/// empty, the first line of the text the application copied (e.g. tmux, TUI apps like claude). Empty if there is none.
wxString GetFindWhat(const wxTerminalViewCtrl* terminal)
{
    if (terminal == nullptr) {
        return wxEmptyString;
    }

    wxString text;
    if (auto selection = terminal->GetMouseSelection()) {
        text = FirstLine(*selection);
    }
    if (text.empty()) {
        if (auto selection = terminal->GetAppSelection()) {
            text = FirstLine(*selection);
        }
    }
    return text;
}

template <typename Event>
void UpdateFindWhat(Event& event, const wxTerminalViewCtrl* terminal)
{
    event.Skip();
    const wxString text = GetFindWhat(terminal);
    if (!text.empty()) {
        event.SetFindWhat(text);
    }
}
} // namespace

// Normally, only a terminal that has the focus is used (the focus tells where the user is working). When a toolbar
// button runs the command, use the terminal that has a selection instead.
void AgentHostPage::OnOpenResourceShowing(clOpenResourceEvent& event)
{
    UpdateFindWhat(event, m_fillFromSelection ? GetSelectionTerminal() : GetFocusedTerminal());
}

void AgentHostPage::OnFindInFilesShowing(clFindInFilesEvent& event)
{
    UpdateFindWhat(event, m_fillFromSelection ? GetSelectionTerminal() : GetFocusedTerminal());
}

void AgentHostPage::OnTerminalBell(clCommandEvent& event)
{
    CHECK_CAN_HANDLE_EVENT(event);
    CHECK_PTR_RET(GetTerminal());
    clDEBUG() << "Got a bell!" << endl;
}

void AgentHostPage::OnTerminalLink(clCommandEvent& event)
{
    if (event.GetEventObject() != GetTerminal() && event.GetEventObject() != GetReviewTerminal()) {
        event.Skip();
        return;
    }
    // An address can be longer than a row, and the terminal knows only the part in the row
    const auto* terminal = event.GetEventObject() == GetTerminal() ? m_agentTerminal : m_reviewAgentTerminal;
    const wxString& address = terminal->GetPressedAddress();
    OpenText(address.empty() ? event.GetString() : address);
}

void AgentHostPage::OpenText(const wxString& text)
{
    wxString trimmed_text = text;
    while (trimmed_text.EndsWith(".") || trimmed_text.EndsWith(":"))
        trimmed_text.RemoveLast();

    // The text comes from an agent: nothing is started from here, and a web page opens only after a question
    if (trimmed_text.Contains("://")) {
        CallAfter([trimmed_text]() { OpenAgentLink(trimmed_text); });
        return;
    }
    if (trimmed_text.StartsWith("~/"))
        trimmed_text = wxGetHomeDir() + trimmed_text.Mid(1);

    if (wxFileName::DirExists(trimmed_text)) {
        CallAfter([trimmed_text]() { FileUtils::OpenFileExplorer(trimmed_text); });
        return;
    }

    if (FileUtils::IsBinaryExecutable(trimmed_text)) {
        CallAfter([trimmed_text]() { FileUtils::OpenFileExplorerAndSelect(wxFileName(trimmed_text)); });
        return;
    }

    if (auto editor = clGetManager()->OpenFile(trimmed_text); editor != nullptr) {
        editor->SetActive();
        return;
    }

    // Could not resolve it, try the "open resource dialog"
    OpenResourceDialog dlg(EventNotifier::Get()->TopFrame(), clGetManager(), trimmed_text);

    if (dlg.ShowModal() == wxID_OK && !dlg.GetSelections().empty()) {
        std::vector<OpenResourceDialogItemData*> items = dlg.GetSelections();
        for (const auto item : items) {

            // try the plugins first
            clCommandEvent open_resource_event(wxEVT_OPEN_RESOURCE_FILE_SELECTED);
            open_resource_event.SetFileName(item->m_file);
            open_resource_event.SetLineNumber(item->m_line);
            open_resource_event.SetInt(item->m_column); // use the int field for the column

            if (EventNotifier::Get()->ProcessEvent(open_resource_event)) {
                continue;
            }

            // default behaviour
            OpenResourceDialog::OpenSelection(*item, clGetManager());
        }
    }
}

void AgentHostPage::StartAgentHost(const AgentInfo& info)
{
    m_agentInfo = info;
    UpdateAgentIcon();
    RestartAgentHost(AgentManager::Conversation::kContinue);
}

void AgentHostPage::UpdateAgentIcon()
{
    // A book that cannot show an icon that is made at run time gives an object that is not ok: no icon then
    clTabIconBook book = clTabIconBook::From(clGetManager()->GetMainNotebook());
    if (!book.IsOk()) {
        return;
    }

    const wxBitmap bmp = LoadAgentIcon(*m_agentInfo.agent);

    // A status icon (the spinner, ...) is on the tab now, and it puts back the icon that was there when it was shown.
    // Do not replace it: the new icon is used the next time that a status icon is shown
    if (m_tabIcon) {
        m_tabIcon->SetBaseIcon(bmp);
        switch (m_tabIcon->GetState()) {
        case wxTerminalProgramState::Working:
        case wxTerminalProgramState::Blocked:
        case wxTerminalProgramState::Done:
            return;
        default:
            break;
        }
    }

    const int where = book.findPage(this);
    if (where == wxNOT_FOUND) {
        return;
    }
    if (bmp.IsOk()) {
        book.setBitmap(where, bmp);
    }
}

void AgentHostPage::SetFocus()
{
    // wxPanel::SetFocus() gives the focus to the last focused child, which is not always the terminal. This is called,
    // for example, when the output pane is hidden and the focus returns to the current page of the main book.
    if (GetTerminal() != nullptr) {
        GetTerminal()->SetFocus();
    } else {
        AgentHostPageBase::SetFocus();
    }
}

void AgentHostPage::OnFocus(wxFocusEvent& event)
{
    event.Skip();
    CHECK_PTR_RET(GetTerminal());
    GetTerminal()->SetFocus();
}

void AgentHostPage::OnBookPageChanged(wxBookCtrlEvent& event)
{
    event.Skip();
    CHECK_PTR_RET(GetTerminal());
    if (m_book->GetCurrentPage() != this) {
        return;
    }

    // The focus is moved to the tab label after the page is changed, so set it once we are done handling the event
    CallAfter([this]() {
        if (GetTerminal()) {
            GetTerminal()->SetFocus();
        }
    });
}

void AgentHostPage::OnContextMenu(wxContextMenuEvent& event)
{
    // There is no context menu: all the actions are in the toolbar. The event is not skipped, to also hide the default
    // menu of the terminal (this handler is bound after the terminal's own handler, so it runs first).
    wxUnusedVar(event);
}

void AgentHostPage::RestartAgentHost(AgentManager::Conversation conversation)
{
    // After Force Stop: first the user looks at the changes
    if (AgentManager::Get()->IsOn() && AgentManager::Get()->GetProject().unchecked && !ShowAgentChanges(true)) {
        return;
    }
    wxString why;
    wxString lock_id;
    const auto command = AgentManager::Get()->PrepareAgent(
        *m_agentInfo.agent, conversation, m_agentInfo.workingDirectory, wxEmptyString, lock_id, why);
    if (!command) {
        wxMessageBox(why, "CodeLite", wxICON_WARNING | wxOK, EventNotifier::Get()->TopFrame());
        if (m_agentTerminal == nullptr && m_endPanel == nullptr) {
            CallAfter([this]() {
                auto book = clGetManager()->GetMainNotebook();
                if (const int where = book->FindPage(this); where != wxNOT_FOUND) {
                    book->DeletePage(where);
                }
            });
        }
        return;
    }

    wxWindowUpdateLocker locker{this};
    CloseReviewBuddy();
    if (m_agentTerminal) {
        AgentLocks::Get().Stop(m_lockId);
        wxDELETE(m_agentTerminal);
    }
    m_lockId = lock_id;
    m_stopped = false;
    m_endTimer.Stop();
    m_startTime = wxGetUTCTimeMillis().GetValue();
    m_agentTerminal = new AgentTerminal(m_splitter, ToShellCommand(*command));
    if (GetTerminal() == nullptr) {
        wxDELETE(m_agentTerminal);
        AgentLocks::Get().Stop(m_lockId);
        return;
    }

    m_splitter->Initialize(m_agentTerminal);
    if (m_endPanel != nullptr) {
        wxDELETE(m_endPanel);
    }

    GetSizer()->Layout();
    // Hook a custom context menu
    GetTerminal()->Bind(wxEVT_CONTEXT_MENU, &AgentHostPage::OnContextMenu, this);
    GetTerminal()->CallAfter(&wxWindow::SetFocus);
}

wxTerminalViewCtrl* AgentHostPage::GetTerminal() const
{
    return m_agentTerminal != nullptr ? m_agentTerminal->GetTerminal() : nullptr;
}

wxTerminalViewCtrl* AgentHostPage::GetReviewTerminal() const
{
    return m_reviewAgentTerminal != nullptr ? m_reviewAgentTerminal->GetTerminal() : nullptr;
}

wxString AgentHostPage::GetSelectedLine(wxTerminalViewCtrl* terminal) const
{
    if (terminal == nullptr || !terminal->CanCopy()) {
        return wxEmptyString;
    }
    // Use the first line of the selection only
    return FirstLine(terminal->GetMouseSelection().value_or(wxEmptyString));
}

void AgentHostPage::SearchInWorkspace(const wxString& text)
{
    auto workspace = clWorkspaceManager::Get().GetWorkspace();
    auto owner = clGetManager()->BookGetPage(PaneId::BOTTOM_BAR, FIND_IN_FILES_WIN);
    if (workspace == nullptr || owner == nullptr || text.empty()) {
        return;
    }

    wxArrayString files;
    workspace->GetWorkspaceFiles(files);
    SearchThreadST::Get()->GrepWord(owner, files, text);

    if (GetTerminal())
        GetTerminal()->CallAfter(&wxWindow::SetFocus);
}

void AgentHostPage::OnShowTerminal(wxCommandEvent& event) { event.Skip(); }

void AgentHostPage::OnGrepWorkspace(wxCommandEvent& event)
{
    // Handle it only when the focus is in our terminal and we have a selection, otherwise let the frame handle it
    const wxString selection = GetSelectedLine(GetFocusedTerminal());
    if (selection.empty()) {
        event.Skip();
        return;
    }
    SearchInWorkspace(selection);
}

void AgentHostPage::OnGrepWorkspaceUI(wxUpdateUIEvent& event)
{
    // Enable the item when our terminal has the focus and a selection, otherwise let the frame decide
    if (!GetSelectedLine(GetFocusedTerminal()).empty() && clWorkspaceManager::Get().GetWorkspace() != nullptr) {
        event.Enable(true);
        return;
    }
    event.Skip();
}

wxTerminalViewCtrl* AgentHostPage::GetFocusedTerminal() const
{
    auto* focus = wxWindow::FindFocus();
    if (focus == nullptr) {
        return nullptr;
    }
    if (focus == GetTerminal() || focus == GetReviewTerminal()) {
        return static_cast<wxTerminalViewCtrl*>(focus);
    }
    return nullptr;
}

wxTerminalViewCtrl* AgentHostPage::GetSelectionTerminal() const
{
    for (auto* terminal : {GetFocusedTerminal(), GetTerminal(), GetReviewTerminal()}) {
        if (terminal != nullptr && !GetFindWhat(terminal).empty()) {
            return terminal;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The toolbar
// ---------------------------------------------------------------------------

void AgentHostPage::BuildToolbar()
{
    auto* icons = clGetManager()->GetStdIcons();
    m_auibar->Clear();
    // The tooltip of a button shows its keyboard shortcut. Restart and Review Buddy have no command in CodeLite, so
    // they have no shortcut.
    clAuiToolBarArt::AddTool(m_auibar,
                             XRCID(kToolStop),
                             _("Force Stop"),
                             icons->LoadBitmap("stop"),
                             WithShortcut(_("End all AI agents and everything that they started"), "agent_stop_ai"));
    clAuiToolBarArt::AddTool(
        m_auibar, XRCID(kToolRestart), _("Restart"), icons->LoadBitmap("file_reload"), _("Restart the agent"));
    clAuiToolBarArt::AddTool(m_auibar,
                             XRCID(kToolChanges),
                             _("Show Changes"),
                             icons->LoadBitmap("diff"),
                             WithShortcut(_("What changed since a safe point, and undo it"), "agent_show_changes"));
    // A drop-down button: both the button and its arrow open the menu to pick the agent of the review
    clAuiToolBarArt::AddTool(m_auibar,
                             XRCID(kToolReviewBuddy),
                             _("Review Buddy"),
                             icons->LoadBitmap("agent-host-code-review"),
                             _("Run Review Buddy"),
                             wxITEM_DROPDOWN);
    m_auibar->AddSeparator();
    clAuiToolBarArt::AddTool(m_auibar,
                             XRCID(kToolCopy),
                             _("Copy"),
                             icons->LoadBitmap("copy"),
                             WithShortcut(_("Copy the selected text"), "wxID_COPY"));
    clAuiToolBarArt::AddTool(m_auibar,
                             XRCID(kToolPaste),
                             _("Paste"),
                             icons->LoadBitmap("paste"),
                             WithShortcut(_("Paste the clipboard text"), "wxID_PASTE"));
    m_auibar->AddSeparator();
    clAuiToolBarArt::AddTool(m_auibar,
                             XRCID(kToolFindInFiles),
                             _("Find In Files"),
                             icons->LoadBitmap("agent-host-find-in-files"),
                             WithShortcut(_("Find In Files: search for the selected text"), "find_in_files"));
    clAuiToolBarArt::AddTool(
        m_auibar,
        XRCID(kToolOpenResource),
        _("Open Resource"),
        icons->LoadBitmap("agent-host-open-resource"),
        WithShortcut(_("Open Resource: find a file or a symbol with the selected text"), "find_resource"));
    clAuiToolBarArt::Finalise(m_auibar);
    m_auibar->Realize();
    // The new tools can have another size (a new theme has other icons): tell the sizer, or the toolbar keeps its old
    // size until the window is resized
    m_auibar->InvalidateBestSize();
    Layout();
    m_auibar->Refresh();
}

void AgentHostPage::OnBitmapsUpdated(clCommandEvent& event)
{
    event.Skip();
    BuildToolbar();
    // The icons of the new theme
    UpdateAgentIcon();
}

void AgentHostPage::OnToolRestart(wxCommandEvent& event)
{
    wxUnusedVar(event);
    // Deferred: leave the toolbar's callback first, the restart destroys the terminal
    CallAfter(&AgentHostPage::RestartAgentHost, AgentManager::Conversation::kContinue);
}

void AgentHostPage::OnToolReviewBuddy(wxAuiToolBarEvent& event)
{
    // Not skipped: the button and its arrow both open the menu (and no wxEVT_MENU is sent)
    wxUnusedVar(event);
    wxMenu menu;
    if (m_review) {
        // There is a review: the menu to manage it
        AppendReviewControls(menu);
    } else if (wxString whyNot; !CanHaveReviewBuddy(whyNot)) {
        menu.Append(wxID_ANY, _("Review Buddy is not available") + " (" + whyNot + ")")->Enable(false);
    } else {
        // Pick the agent of the review, and what it looks for
        for (const bool risks : {false, true}) {
            for (const AgentDescription& agent : AgentDescription::GetAll()) {
                const int id = wxWindow::NewControlId();
                menu.Append(
                    id, wxString::Format(risks ? _("Check for Risks with %s") : _("Review with %s"), agent.name));
                // Deferred: leave the menu's callback first
                menu.Bind(
                    wxEVT_MENU,
                    [this, &agent, risks](wxCommandEvent&) {
                        CallAfter(&AgentHostPage::LaunchReviewBuddy, &agent, risks);
                    },
                    id);
            }
            if (!risks) {
                menu.AppendSeparator();
            }
        }
    }

    const int tool_id = XRCID(kToolReviewBuddy);
    // Keep the button pressed while the menu is shown
    clAuiToolStickness stickness{m_auibar, tool_id};
    // Line up the menu with the button
    const wxRect tool_rect = m_auibar->GetToolRect(tool_id);
    m_auibar->PopupMenu(&menu, tool_rect.GetBottomLeft());
}

void AgentHostPage::OnToolCopy(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (auto* terminal = GetCopyTerminal()) {
        if (terminal->CanCopy()) {
            // The text the user selected comes first
            terminal->Copy();
        } else if (auto selection = terminal->GetAppSelection()) {
            // Otherwise, the text the application copied (e.g. tmux, TUI apps like claude): all of it, not only the
            // first line
            ::CopyToClipboard(*selection);
        }
        // The toolbar click may have moved the focus
        terminal->CallAfter(&wxWindow::SetFocus);
    }
}

void AgentHostPage::OnToolPaste(wxCommandEvent& event)
{
    wxUnusedVar(event);
    // Paste into the terminal that has the focus (the agent's or the reviewer's), the agent's by default
    auto* terminal = GetFocusedTerminal();
    if (terminal == nullptr) {
        terminal = GetTerminal();
    }
    if (terminal != nullptr) {
        terminal->Paste();
        terminal->CallAfter(&wxWindow::SetFocus);
    }
}

void AgentHostPage::OnToolCopyUI(wxUpdateUIEvent& event) { event.Enable(GetCopyTerminal() != nullptr); }

wxTerminalViewCtrl* AgentHostPage::GetCopyTerminal() const
{
    for (auto* terminal : {GetFocusedTerminal(), GetTerminal(), GetReviewTerminal()}) {
        if (terminal == nullptr) {
            continue;
        }
        const auto app_selection = terminal->GetAppSelection();
        if (terminal->CanCopy() || (app_selection.has_value() && !app_selection->empty())) {
            return terminal;
        }
    }
    return nullptr;
}

void AgentHostPage::OnToolFindInFiles(wxCommandEvent& event)
{
    wxUnusedVar(event);
    CallAfter(&AgentHostPage::RunFrameCommand, "find_in_files");
}

void AgentHostPage::OnToolOpenResource(wxCommandEvent& event)
{
    wxUnusedVar(event);
    CallAfter(&AgentHostPage::RunFrameCommand, "find_resource");
}

void AgentHostPage::OnToolHasTerminalUI(wxUpdateUIEvent& event) { event.Enable(GetTerminal() != nullptr); }

void AgentHostPage::OnToolSelectionUI(wxUpdateUIEvent& event) { event.Enable(GetSelectionTerminal() != nullptr); }

void AgentHostPage::RunFrameCommand(const char* name)
{
    auto* frame = EventNotifier::Get()->TopFrame();
    CHECK_PTR_RET(frame);

    // The command sends the "dialog is showing" event, our handlers fill the dialog from the selection
    m_fillFromSelection = true;
    wxCommandEvent event(wxEVT_MENU, XRCID(name));
    event.SetEventObject(frame);
    frame->GetEventHandler()->ProcessEvent(event);
    m_fillFromSelection = false;
}

// ---------------------------------------------------------------------------
// Review Buddy
// ---------------------------------------------------------------------------

void AgentHostPage::AppendReviewControls(wxMenu& menu)
{
    CHECK_PTR_RET(m_review);

    menu.Append(wxID_ANY, _("Review Buddy: ") + m_review->Describe())->Enable(false);
    if (m_review->IsRunning() || m_review->HasStalled()) {
        const int resend_id = wxWindow::NewControlId();
        const int stop_id = wxWindow::NewControlId();
        menu.Append(resend_id, _("Send the Request Again"));
        menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { m_review->Resend(); }, resend_id);
        menu.Append(stop_id, _("Stop the Review"));
        menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { m_review->Stop(); }, stop_id);
    }
    const int open_id = wxWindow::NewControlId();
    const int close_id = wxWindow::NewControlId();
    menu.Append(open_id, _("Open the Latest Review"))->Enable(!m_review->CommentsPath().empty());
    menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { OpenLatestReview(); }, open_id);
    menu.Append(close_id, _("Close Review Buddy"));
    menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { CallAfter(&AgentHostPage::CloseReviewBuddy); }, close_id);
}

bool AgentHostPage::CanHaveReviewBuddy(wxString& whyNot)
{
    if (m_agentInfo.workingDirectory.empty()) {
        whyNot = _("no working directory");
        return false;
    }
    if (!HasGitRepo()) {
        whyNot = _("not a git repository");
        return false;
    }
    return true;
}

bool AgentHostPage::HasGitRepo()
{
    // Ask git: it also knows a sub-folder of a repository, and a worktree
    return ReviewBuddy::IsInsideGitRepo(m_agentInfo.workingDirectory);
}

void AgentHostPage::LaunchReviewBuddy(const AgentDescription* reviewer, bool risks)
{
    if (m_review || GetReviewTerminal() != nullptr || GetTerminal() == nullptr) {
        return;
    }
    if (m_agentInfo.workingDirectory.empty()) {
        m_infoBar->ShowMessage(_("Cannot find the working directory of the agent"), wxICON_WARNING);
        return;
    }
    clDEBUG() << "Launching review buddy for" << m_agentInfo.workingDirectory << endl;

    // The name of the page, for the notifications
    wxString pageName;
    auto book = clGetManager()->GetMainNotebook();
    if (int where = book->FindPage(this); where != wxNOT_FOUND) {
        pageName = book->GetPageText(where);
    }

    // The reviewer's pane opens when the first request is ready (it is written first, possibly over SSH): the agent
    // reads it as soon as it starts.
    DismissNotice(); // The message about an earlier review
    m_review = std::make_unique<ReviewBuddy>(
        ReviewBuddy::Target{m_agentInfo.workingDirectory, pageName, risks},
        GetTerminal(),
        [this, reviewer](
            const wxString& prompt, const wxString& folder) { return StartReviewer(*reviewer, prompt, folder); },
        // Whether the user is looking at this page right now.
        [this]() { return IsShownOnScreen() && m_book->GetCurrentPage() == this; },
        [this](const wxString& message, bool problem) {
            m_infoBar->ShowMessage(message, problem ? wxICON_WARNING : wxICON_INFORMATION);
        },
        [this](wxTerminalViewCtrl* terminal) { FocusTerminal(terminal); });
    m_review->Bind(wxEVT_REVIEW_BUDDY_CLOSE, [this](wxCommandEvent&) { CallAfter(&AgentHostPage::CloseReviewBuddy); });
    m_review->Begin();
}

wxTerminalViewCtrl*
AgentHostPage::StartReviewer(const AgentDescription& reviewer, const wxString& prompt, const wxString& folder)
{
    if (GetReviewTerminal() != nullptr || GetTerminal() == nullptr) {
        return GetReviewTerminal();
    }

    // The reviewer runs in its review folder: agent resume history is keyed by working directory. It has a lock of its
    // own, and a new conversation that is started with the request as its first message.
    wxString why;
    const auto command = AgentManager::Get()->PrepareAgent(reviewer,
                                                           AgentManager::Conversation::kNew,
                                                           ReviewBuddy::JoinPath(m_agentInfo.workingDirectory, folder),
                                                           prompt,
                                                           m_reviewLockId,
                                                           why);
    if (!command) {
        m_infoBar->ShowMessage(why, wxICON_WARNING);
        return nullptr;
    }

    m_reviewAgentTerminal = new AgentTerminal(m_splitter, ToShellCommand(*command));
    if (GetReviewTerminal() == nullptr) {
        wxDELETE(m_reviewAgentTerminal);
        AgentLocks::Get().Stop(m_reviewLockId);
        return nullptr;
    }
    GetReviewTerminal()->Bind(wxEVT_CONTEXT_MENU, &AgentHostPage::OnContextMenu, this);

    m_splitter->SplitVertically(m_agentTerminal, m_reviewAgentTerminal);
    // The reviewer is the active agent now; it may ask for a permission.
    FocusTerminal(GetReviewTerminal());
    return GetReviewTerminal();
}

void AgentHostPage::DismissNotice()
{
    if (m_infoBar != nullptr && m_infoBar->IsShown()) {
        m_infoBar->Dismiss();
    }
}

void AgentHostPage::DestroyReviewPane()
{
    if (m_reviewAgentTerminal != nullptr) {
        AgentLocks::Get().Stop(m_reviewLockId);
        m_reviewLockId.clear();
        m_reviewAgentTerminal->Destroy();
    }
    m_reviewAgentTerminal = nullptr;

    // The reviewer is gone: it does not work any more
    m_lastReviewState = wxTerminalProgramState::Clear;
    UpdateTabIcon(m_lastAgentState == wxTerminalProgramState::Working ? wxTerminalProgramState::Working
                                                                      : wxTerminalProgramState::Idle,
                  false);
}

void AgentHostPage::CloseReviewBuddy()
{
    if (m_review && m_review->IsBusy()) {
        // Never destroy the loop while one of its functions is running
        CallAfter(&AgentHostPage::CloseReviewBuddy);
        return;
    }
    DismissNotice();
    if (m_reviewAgentTerminal != nullptr) {
        wxWindowUpdateLocker locker{this};
        if (m_splitter->IsSplit()) {
            m_splitter->Unsplit(m_reviewAgentTerminal);
        }
        DestroyReviewPane();
    }
    // Destroy after the reviewer terminal: cleanup may remove its working directory.
    m_review.reset();
    if (GetTerminal() != nullptr) {
        GetTerminal()->SetFocus();
    }
}

void AgentHostPage::OpenLatestReview()
{
    CHECK_PTR_RET(m_review);
    const wxString relative = m_review->CommentsPath();
    CHECK_COND_RET(!relative.empty());

    const wxString path = ReviewBuddy::JoinPath(m_agentInfo.workingDirectory, relative);
    wxString real;
    const bool opened = AgentManager::Get()->ResolveInside(path, {}, real) && wxFileName::FileExists(real) &&
                        clGetManager()->OpenFile(real) != nullptr;
    if (!opened) {
        m_infoBar->ShowMessage(_("The review is not ready yet"), wxICON_INFORMATION);
    }
}

void AgentHostPage::FocusTerminal(wxTerminalViewCtrl* terminal)
{
    // Only if the user is working in this page: do not take the focus away from another one.
    if (terminal != nullptr && wxTheApp->IsActive() && IsShownOnScreen()) {
        terminal->SetFocus();
    }
}
