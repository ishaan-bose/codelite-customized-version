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

/// The first window of a new project. The recommended types are the ones with a package manager, one for each language:
/// this window asks for their name and folder. The other types are listed below, and they have their own windows
class clNewProjectDlg : public wxDialog
{
public:
    enum class Type { kXmake, kCargo, kPython, kOther };

    /// `types`: the types of workspaces of CodeLite and its plugins. `selected`: the first choice
    clNewProjectDlg(wxWindow* parent, const wxArrayString& types, Type selected);

    Type GetType() const;
    /// The chosen entry of `types`. Empty: one of the recommended types
    wxString GetOtherType() const;

    /// The first source file of a project of a recommended type. It is created when the user presses the button
    const wxString& GetSourceFile() const { return m_source_file; }
    wxString GetFolder() const;

private:
    /// A recommended type: a radio button and what is good about it
    wxRadioButton* AddRecommended(wxSizer* sizer, const wxString& text, const wxString& detail);
    wxPanel* CreateFields();
    wxString CheckName() const;
    void UpdateState();
    void OnBrowse(wxCommandEvent& event);
    void OnOK(wxCommandEvent& event);

    wxArrayString m_types;
    wxRadioButton* m_xmake = nullptr;
    wxRadioButton* m_cargo = nullptr;
    wxRadioButton* m_python = nullptr;
    std::vector<wxRadioButton*> m_others;
    wxPanel* m_fields = nullptr;
    wxTextCtrl* m_name = nullptr;
    wxTextCtrl* m_location = nullptr;
    wxString m_free_name; // the name that this window filled in
    wxStaticText* m_language_label = nullptr;
    wxChoice* m_language = nullptr; // of an Xmake project
    wxStaticText* m_kind_label = nullptr;
    wxChoice* m_kind = nullptr; // of a Cargo project
    wxStaticText* m_result = nullptr;
    wxButton* m_ok = nullptr;
    wxString m_source_file;
};
