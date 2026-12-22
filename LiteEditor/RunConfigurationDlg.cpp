#include "RunConfigurationDlg.h"

#include <wx/button.h>
#include <wx/dirdlg.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>

RunConfigurationDlg::RunConfigurationDlg(wxWindow* parent, const Data& data)
    : wxDialog(parent,
               wxID_ANY,
               _("Run Configurations"),
               wxDefaultPosition,
               wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_data(data)
{
    const int gap = FromDIP(5);
    auto main_sizer = new wxBoxSizer(wxVERTICAL);
    SetSizer(main_sizer);

    auto grid = new wxFlexGridSizer(2, gap, gap);
    grid->AddGrowableCol(1);
    grid->AddGrowableRow(3);
    auto add_label = [&](const wxString& label) {
        grid->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL | wxALL, gap);
    };

    wxString current_file = _("Current file");
    if (!data.filename.empty()) {
        current_file << " (" << wxFileName(data.filename).GetFullName() << ")";
    }
    wxArrayString targets;
    targets.Add(_("Active project"));
    targets.Add(current_file);
    add_label(_("Run and debug:"));
    m_target = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, targets);
    m_target->SetSelection(data.use_current_file || !data.has_workspace ? 1 : 0);
    m_target->Enable(data.has_workspace);
    grid->Add(m_target, 0, wxEXPAND | wxALL, gap);

    add_label(_("Arguments:"));
    m_args = new wxTextCtrl(this, wxID_ANY, data.config.args);
    grid->Add(m_args, 0, wxEXPAND | wxALL, gap);

    add_label(_("Working directory:"));
    auto dir_sizer = new wxBoxSizer(wxHORIZONTAL);
    m_working_dir = new wxTextCtrl(this, wxID_ANY, data.config.working_dir);
    m_working_dir->SetHint(_("The folder of the file"));
    auto browse = new wxButton(this, wxID_ANY, "...", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    browse->Bind(wxEVT_BUTTON, &RunConfigurationDlg::OnBrowse, this);
    dir_sizer->Add(m_working_dir, 1, wxALIGN_CENTER_VERTICAL);
    dir_sizer->Add(browse, 0, wxLEFT | wxALIGN_CENTER_VERTICAL, gap);
    grid->Add(dir_sizer, 0, wxEXPAND | wxALL, gap);

    add_label(_("Environment:"));
    m_environment = new wxTextCtrl(
        this, wxID_ANY, data.config.environment, wxDefaultPosition, FromDIP(wxSize(400, 80)), wxTE_MULTILINE);
    m_environment->SetToolTip(_("One variable on each line: NAME=value"));
    grid->Add(m_environment, 1, wxEXPAND | wxALL, gap);

    add_label(_("Compiler options:"));
    m_compiler_options = new wxTextCtrl(this, wxID_ANY, data.config.compiler_options);
    m_compiler_options->SetHint(data.default_options);
    m_compiler_options->SetToolTip(_("Replaces the default options. Libraries (-l) can be added here too"));
    m_compiler_options->Enable(!data.default_options.empty());
    grid->Add(m_compiler_options, 0, wxEXPAND | wxALL, gap);
    main_sizer->Add(grid, 1, wxEXPAND | wxALL, gap);

    // these belong to the file, and not to the project
    for (wxWindow* control : std::initializer_list<wxWindow*>{m_args, m_working_dir, browse, m_environment}) {
        control->Enable(!data.filename.empty());
    }

    auto debugger_sizer = new wxStaticBoxSizer(wxVERTICAL, this, _("Debugger"));
    m_step_my_code =
        new wxCheckBox(debugger_sizer->GetStaticBox(), wxID_ANY, _("Step into my code only (skip the C++ library)"));
    m_step_my_code->SetValue(data.step_my_code_only);
    m_inline_values =
        new wxCheckBox(debugger_sizer->GetStaticBox(), wxID_ANY, _("Show the values of variables in the editor"));
    m_inline_values->SetValue(data.inline_values);
    debugger_sizer->Add(m_step_my_code, 0, wxALL, gap);
    debugger_sizer->Add(m_inline_values, 0, wxALL, gap);
    main_sizer->Add(debugger_sizer, 0, wxEXPAND | wxALL, gap * 2);

    main_sizer->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, gap * 2);
    GetSizer()->SetSizeHints(this);
    CentreOnParent();
    m_args->SetFocus();
}

void RunConfigurationDlg::OnBrowse(wxCommandEvent& event)
{
    wxUnusedVar(event);
    wxString dir = m_working_dir->GetValue();
    if (dir.empty()) {
        dir = wxFileName(m_data.filename).GetPath();
    }
    dir = ::wxDirSelector(_("Select the working directory"), dir, wxDD_DEFAULT_STYLE, wxDefaultPosition, this);
    if (!dir.empty()) {
        m_working_dir->SetValue(dir);
    }
}

RunConfigurationDlg::Data RunConfigurationDlg::GetData() const
{
    auto trimmed = [](const wxTextCtrl* control) { return control->GetValue().Trim().Trim(false); };
    Data data = m_data;
    if (data.has_workspace) {
        data.use_current_file = m_target->GetSelection() == 1;
    }
    data.config.args = trimmed(m_args);
    data.config.working_dir = trimmed(m_working_dir);
    data.config.environment = trimmed(m_environment);
    data.config.compiler_options = trimmed(m_compiler_options);
    data.step_my_code_only = m_step_my_code->GetValue();
    data.inline_values = m_inline_values->GetValue();
    return data;
}
