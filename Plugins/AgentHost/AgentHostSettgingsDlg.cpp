#include "AgentHostSettgingsDlg.hpp"

#include "AgentHostLaunchPage.hpp"

AgentHostSettgingsDlg::AgentHostSettgingsDlg(wxWindow* parent)
    : AgentHostSettgingsBaseDlg(parent)
{
    SetTitle(_("AI Settings"));
    for (const AgentDescription& agent : AgentDescription::GetAll()) {
        m_notebook->AddPage(new AgentHostLaunchPage(m_notebook, agent), agent.name, m_notebook->GetPageCount() == 0);
    }
    GetSizer()->Fit(this);
    CentreOnParent();
    // An empty field hides its hint while it has the focus, and the hint says which program CodeLite found
    if (wxWindow* ok = FindWindow(wxID_OK)) {
        ok->SetFocus();
    }
}

void AgentHostSettgingsDlg::OnOK(wxCommandEvent& event)
{
    event.Skip();
    for (size_t i = 0; i < m_notebook->GetPageCount(); ++i) {
        static_cast<AgentHostLaunchPage*>(m_notebook->GetPage(i))->Save();
    }
}
