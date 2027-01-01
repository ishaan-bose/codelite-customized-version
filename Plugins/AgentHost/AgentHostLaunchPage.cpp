#include "AgentHostLaunchPage.hpp"

#include "AgentProject.hpp"
#include "cl_config.h"

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/msgdlg.h>
#include <wx/stattext.h>

AgentHostLaunchPage::AgentHostLaunchPage(wxWindow* parent, const AgentDescription& agent)
    : AgentHostLaunchPageBase(parent)
    , m_agent(agent)
{
    const auto read = [&agent](const wxString& name) { return clConfig::Get().Read(agent.Key(name), wxString()); };
    m_filePickerExecutable->SetPath(read("executable"));
    const wxString found = agent.FindInstalledProgram();
    m_filePickerExecutable->SetToolTip(
        found.empty()
            ? wxString::Format(_("%s was not found. Install it, or choose its program here"), agent.name)
            : wxString::Format(_("Leave it empty: CodeLite finds %s by itself. Now it uses %s"), agent.name, found));
    if (auto* text = dynamic_cast<wxTextCtrl*>(m_filePickerExecutable->GetTextCtrl())) {
        text->SetHint(found.empty() ? _("Not found. Install it, or choose the program") : _("Found: ") + found);
    }
    m_textCtrlArguments->SetValue(read("args"));
    m_textCtrlReviewBuddyArguments->SetValue(read("review-args"));

    auto* rows = m_textCtrlArguments->GetContainingSizer();
    const auto add = [&](const wxString& label, wxWindow* control, const wxString& tooltip) {
        rows->Add(new wxStaticText(this, wxID_ANY, label),
                  wxSizerFlags().Border(wxALL, 5).Align(wxALIGN_RIGHT | wxALIGN_CENTER_VERTICAL));
        control->SetToolTip(tooltip);
        rows->Add(control, wxSizerFlags().Border(wxALL, 5).Expand());
    };
    m_choiceProvider = new wxChoice(this, wxID_ANY);
    for (const AgentProvider& provider : agent.providers) {
        m_choiceProvider->Append(provider.name);
    }
    m_choiceProvider->SetSelection(static_cast<int>(&agent.GetChosenProvider() - agent.providers.data()));
    add(_("AI account:"),
        m_choiceProvider,
        _("The login of the agent itself, or a key of another company. The agent can reach only this company"));
    m_textCtrlKey = new wxTextCtrl(this, wxID_ANY, {}, wxDefaultPosition, wxDefaultSize, wxTE_PASSWORD);
    add(_("Key:"), m_textCtrlKey, _("It is kept in the password store of your desktop"));
    m_buttonRemoveKey = new wxButton(this, wxID_ANY, _("Remove Saved Key"));
    m_buttonRemoveKey->SetToolTip(_("Deletes the key that is saved for this account. It is removed at once"));
    rows->AddSpacer(0);
    rows->Add(m_buttonRemoveKey, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxBOTTOM, 5));
    m_buttonRemoveKey->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { RemoveKey(); });
    m_textCtrlModel = new wxTextCtrl(this, wxID_ANY, read("model"));
    add(_("Model:"), m_textCtrlModel, _("Empty: the agent chooses. Otherwise the exact name of the model"));
    m_choiceProvider->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { ShowProvider(); });
    ShowProvider();
}

const AgentProvider& AgentHostLaunchPage::GetProvider() const
{
    return m_agent.providers[m_choiceProvider->GetSelection()];
}

void AgentHostLaunchPage::ShowProvider()
{
    const bool needs_key = !GetProvider().id.empty();
    m_textCtrlKey->ChangeValue(wxEmptyString);
    m_textCtrlKey->Enable(needs_key);
    // The key itself is never shown again
    const bool has_key = needs_key && !AgentSecrets::Load("agents", m_agent.id + "-" + GetProvider().id).empty();
    m_buttonRemoveKey->Enable(has_key);
    m_textCtrlKey->SetHint(!needs_key ? _("Not needed: the agent asks you to log in")
                           : has_key  ? _("Saved. Type a new one to replace it")
                                      : _("Paste your key here"));
}

void AgentHostLaunchPage::RemoveKey()
{
    const wxString question = wxString::Format(_("Remove the saved key for %s?"), GetProvider().name);
    if (wxMessageBox(question, "CodeLite", wxICON_QUESTION | wxYES_NO | wxNO_DEFAULT, this) != wxYES) {
        return;
    }
    AgentSecrets::Forget("agents", m_agent.id + "-" + GetProvider().id);
    ShowProvider();
    if (!AgentSecrets::Load("agents", m_agent.id + "-" + GetProvider().id).empty()) {
        wxMessageBox(
            _("The key could not be removed from the password store."), "CodeLite", wxICON_WARNING | wxOK, this);
    }
}

void AgentHostLaunchPage::Save()
{
    const auto write = [this](const wxString& name, wxString value) {
        clConfig::Get().Write(m_agent.Key(name), value.Trim().Trim(false));
    };
    write("executable", m_filePickerExecutable->GetPath());
    write("args", m_textCtrlArguments->GetValue());
    write("review-args", m_textCtrlReviewBuddyArguments->GetValue());
    write("provider", GetProvider().id);
    write("model", m_textCtrlModel->GetValue());
    const wxString key = m_textCtrlKey->GetValue().Trim().Trim(false);
    if (!key.empty() && !GetProvider().id.empty() &&
        !AgentSecrets::Store("agents", m_agent.id + "-" + GetProvider().id, key)) {
        wxMessageBox(_("The password store of the desktop is not available. CodeLite remembers this key only until you "
                       "close it."),
                     "CodeLite",
                     wxICON_INFORMATION | wxOK,
                     this);
    }
}
