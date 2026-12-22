#pragma once

#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/textctrl.h>

/// How to build, run and debug one source file
struct RunConfiguration {
    wxString args;
    wxString working_dir;      // empty: the folder of the file
    wxString environment;      // NAME=value lines
    wxString compiler_options; // empty: the default options
};

/// The "Run Configurations" dialog: what to run, and how
class RunConfigurationDlg : public wxDialog
{
public:
    struct Data {
        wxString filename;          // empty: the current file can not be run
        wxString default_options;   // the compiler options that are used when the field is empty. Empty for Python
        bool has_workspace = false; // when there is no workspace, only the current file can be run
        bool use_current_file = false;
        bool step_my_code_only = true;
        bool inline_values = true;
        RunConfiguration config;
    };

    RunConfigurationDlg(wxWindow* parent, const Data& data);
    ~RunConfigurationDlg() override = default;

    Data GetData() const;

private:
    void OnBrowse(wxCommandEvent& event);

    Data m_data;
    wxChoice* m_target = nullptr;
    wxTextCtrl* m_args = nullptr;
    wxTextCtrl* m_working_dir = nullptr;
    wxTextCtrl* m_environment = nullptr;
    wxTextCtrl* m_compiler_options = nullptr;
    wxCheckBox* m_step_my_code = nullptr;
    wxCheckBox* m_inline_values = nullptr;
};
