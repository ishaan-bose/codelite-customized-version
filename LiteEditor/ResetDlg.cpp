#include "ResetDlg.hpp"

#include "Theme/clTheme.hpp"
#include "clStateReset.hpp"
#include "cl_standard_paths.h"

#include <wx/button.h>
#include <wx/msgdlg.h>
#include <wx/radiobut.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace
{
wxStaticText* NewText(wxWindow* parent, const wxString& text)
{
    auto* control = new wxStaticText(parent, wxID_ANY, text);
    control->Wrap(clTheme::Scale(520));
    return control;
}
} // namespace

ResetDlg::ResetDlg(wxWindow* parent)
    : wxDialog(parent, wxID_ANY, _("Reset CodeLite"))
{
    SetName("ResetDlg");
    SetSizer(new wxBoxSizer(wxVERTICAL));
    GetSizer()->Add(NewText(this,
                            _("If something in CodeLite is broken and stays broken after a restart, start again with a "
                              "clean state. Your code and your project files are never touched. CodeLite asks you to "
                              "save your open files first, then it restarts.")),
                    wxSizerFlags().Expand().Border(wxALL, 10));

    m_session = AddChoice(_("Reset session (try this first)"),
                          _("The window layout, the open tabs, the breakpoints and the last workspace start fresh. "
                            "Settings, themes and keyboard shortcuts stay."),
                          wxRB_GROUP);
    m_everything = AddChoice(_("Reset everything"),
                             _("Also all settings, themes, keyboard shortcuts, compilers and plugins, like a fresh "
                               "installation. Local history, run configurations, AI project settings and saved "
                               "server accounts stay."));

    const auto backups = clStateReset(clStandardPaths::Get().GetUserDataDir().ToStdString(wxConvUTF8)).GetBackups();
    for (const auto& backup : backups) {
        if (!backup.used) {
            m_undo = AddChoice(_("Undo the last reset"),
                               wxString::Format(_("Bring back what was there before %s."), wxString(backup.time)));
            break;
        }
    }
    m_session->SetValue(true);

    GetSizer()->Add(NewText(this,
                            _("Nothing is deleted: what is reset goes to a backup folder. If CodeLite does not start "
                              "any more, use a terminal: codelite --reset-session")),
                    wxSizerFlags().Expand().Border(wxALL, 10));

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->Add(new wxButton(this, wxID_CANCEL, _("Cancel")));
    buttons->Add(new wxButton(this, wxID_OK, _("Reset and Restart")));
    GetSizer()->Add(buttons, wxSizerFlags().Expand().Border(wxALL, 10));
    Bind(wxEVT_BUTTON, &ResetDlg::OnOk, this, wxID_OK);
    Fit();
    CentreOnParent();
}

wxRadioButton* ResetDlg::AddChoice(const wxString& label, const wxString& text, long style)
{
    auto* button = new wxRadioButton(this, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, style);
    button->SetFont(button->GetFont().Bold());
    GetSizer()->Add(button, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxTOP, 10));
    // Below the text of the button, not below its circle
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->AddSpacer(clTheme::Scale(32));
    row->Add(NewText(this, text), wxSizerFlags(1));
    GetSizer()->Add(row, wxSizerFlags().Expand().Border(wxRIGHT, 10));
    return button;
}

wxString ResetDlg::GetOption() const
{
    if (m_undo && m_undo->GetValue()) {
        return "--reset-undo";
    }
    return m_everything->GetValue() ? "--reset-everything" : "--reset-session";
}

void ResetDlg::OnOk(wxCommandEvent& event)
{
    if (m_everything->GetValue()) {
        wxMessageDialog dialog(
            this,
            _("Really reset all settings?\n\nDo this only when \"Reset session\" did not help, or when CodeLite "
              "behaves wrongly because of a setting that you cannot find.\n\nYou have to set up CodeLite again: theme, "
              "zoom, "
              "keyboard shortcuts, compilers and plugins. Your code and projects stay as they are. With Help > Reset "
              "CodeLite > Undo the last reset you get the old settings back."),
            _("Reset everything"),
            wxYES_NO | wxNO_DEFAULT | wxICON_WARNING);
        dialog.SetYesNoLabels(_("Reset Everything"), _("Cancel"));
        if (dialog.ShowModal() != wxID_YES) {
            return;
        }
    }
    event.Skip();
}
