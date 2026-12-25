#pragma once

#include "Xmake/clXmake.hpp"

#include <vector>
#include <wx/dialog.h>

class wxButton;
class wxChoice;
class wxPanel;
class wxRadioButton;
class wxStaticText;
class wxTextCtrl;

/// The first window of a new project. The recommended type is an Xmake project: this window asks for its name and
/// folder. The other types are listed below it, and they have their own windows
class clNewProjectDlg : public wxDialog
{
public:
    /// `types`: the types of workspaces of CodeLite and its plugins
    clNewProjectDlg(wxWindow* parent, const wxArrayString& types, bool select_other_type);

    /// The chosen entry of `types`. Empty: an Xmake project
    wxString GetOtherType() const;

    /// The first source file of the new Xmake project. The project is created when the user presses the button
    const wxString& GetSourceFile() const { return m_source_file; }
    wxString GetFolder() const;

private:
    wxPanel* CreateFields();
    void UpdateState();
    void OnBrowse(wxCommandEvent& event);
    void OnOK(wxCommandEvent& event);

    wxArrayString m_types;
    wxRadioButton* m_xmake = nullptr;
    std::vector<wxRadioButton*> m_others;
    wxPanel* m_fields = nullptr;
    wxTextCtrl* m_name = nullptr;
    wxTextCtrl* m_location = nullptr;
    wxChoice* m_language = nullptr;
    wxStaticText* m_result = nullptr;
    wxButton* m_ok = nullptr;
    wxString m_source_file;
};
