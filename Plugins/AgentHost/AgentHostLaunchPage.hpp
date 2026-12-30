#pragma once

#include "AgentDescription.hpp"
#include "AgentHostUI.hpp"

class wxButton;
class wxChoice;

/// The settings of one agent: its program, who is paid for it, the model, and more arguments
class AgentHostLaunchPage : public AgentHostLaunchPageBase
{
public:
    AgentHostLaunchPage(wxWindow* parent, const AgentDescription& agent);
    ~AgentHostLaunchPage() override = default;

    void Save();

private:
    const AgentProvider& GetProvider() const;
    void ShowProvider();
    void RemoveKey();

    const AgentDescription& m_agent;
    wxChoice* m_choiceProvider = nullptr;
    wxTextCtrl* m_textCtrlKey = nullptr;
    wxTextCtrl* m_textCtrlModel = nullptr;
    wxButton* m_buttonRemoveKey = nullptr;
};
