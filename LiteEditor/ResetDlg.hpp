#pragma once

#include <wx/dialog.h>

class wxRadioButton;
class wxStaticText;

/// Help > Reset CodeLite: choose what to reset. The work itself is done at the next start (see clStateReset)
class ResetDlg : public wxDialog
{
public:
    explicit ResetDlg(wxWindow* parent);

    /// The command line option for the new start, for example "--reset-session"
    wxString GetOption() const;

private:
    void OnOk(wxCommandEvent& event);
    wxRadioButton* AddChoice(const wxString& label, const wxString& text, long style = 0);

    wxRadioButton* m_session = nullptr;
    wxRadioButton* m_everything = nullptr;
    wxRadioButton* m_undo = nullptr;
};
