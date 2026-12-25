#pragma once

#include "cl_command_event.h"

#include <wx/panel.h>

class clThemedListCtrl;

/// The tab "AI Activity": which programs the agents start, which addresses they reach, and what they ask CodeLite for.
/// The tab exists only after an agent was started
class AgentActivity : public wxPanel
{
public:
    explicit AgentActivity(wxWindow* parent);
    ~AgentActivity() override;

    static wxString GetTabLabel() { return _("AI Activity"); }
    void AddRow(const wxString& kind, const wxString& text);

private:
    clThemedListCtrl* m_list = nullptr;
};
