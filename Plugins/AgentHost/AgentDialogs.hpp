#pragma once

#include "AgentProject.hpp"

#include <wx/string.h>

class wxWindow;

/// A question for the user about something that the AI wants, or that the AI may have changed. No is the default
struct AgentQuestion {
    wxString title;
    wxString text;
    wxString reason; ///< what the AI says (optional). It is shown as its words
    wxString code;   ///< the exact command or address, never shortened. Strange characters are made visible
    wxString yes;
};
/// Force Stop is also possible in the window. False: No
bool AskAgentQuestion(const AgentQuestion& question);

/// "Run normally" or "Run in the lock". kAsk: the user cancelled
AgentProject::StartMode AskHowToStart(const AgentProject& project);

/// The changes since a safe point, with Undo. `must_check`: the user stopped the AI, so nothing starts before this.
/// False: the user closed the window without a decision
bool ShowAgentChanges(bool must_check);

/// What the AI may do in this project. `first_time`: before the first agent starts here. False: cancelled
/// `switch_on`: the check box "AI is on for this project" is already ticked
bool ShowAgentProject(bool first_time, bool switch_on = false);

/// AI will be switched off: ask first when an agent is running. False: the user does not want to end it
bool AskEndAgents(wxWindow* parent);

/// Fill the question about a web page. False: this is not a normal web address
bool MakeLinkQuestion(const wxString& address, AgentQuestion& question);
/// Open a page after the user said yes. When there is no browser, the address goes to the clipboard
void OpenBrowser(const wxString& address);
/// Open a web page that an agent wrote, after a question that shows the real address
void OpenAgentLink(const wxString& address);
/// Is the user looking at the question about this address, or was it answered a moment ago? A click can reach both
/// CodeLite and the agent, and the agent then asks for the same page
bool WasAgentLinkAsked(const wxString& address);

/// The warning about the risk, before the AI starts in a project for the first time. False: the user does not accept
bool AskAgentRisk();
