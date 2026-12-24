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
/// Stop AI is also possible in the window. False: No
bool AskAgentQuestion(const AgentQuestion& question);

/// "Run normally" or "Run in the lock". kAsk: the user cancelled
AgentProject::StartMode AskHowToStart(const AgentProject& project);

/// The changes since a safe point, with Undo. `must_check`: the user stopped the AI, so nothing starts before this.
/// False: the user closed the window without a decision
bool ShowAgentChanges(bool must_check);

/// What the AI may do in this project. `first_time`: before the first agent starts here. False: cancelled
bool ShowAgentProject(bool first_time);

/// Open a web page that an agent wrote, after a question that shows the real address
void OpenAgentLink(const wxString& address);
