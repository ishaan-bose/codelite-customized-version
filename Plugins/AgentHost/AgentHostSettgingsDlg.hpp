#pragma once

#include "AgentHostUI.hpp"

class AgentHostSettgingsDlg : public AgentHostSettgingsBaseDlg
{
public:
    AgentHostSettgingsDlg(wxWindow* parent);
    ~AgentHostSettgingsDlg() override = default;

protected:
    void OnOK(wxCommandEvent& event) override;
};
