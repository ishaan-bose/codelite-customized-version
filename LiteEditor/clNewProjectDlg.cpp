#include "clNewProjectDlg.hpp"

#include "Python/clPython.hpp"
#include "Rust/clCargo.hpp"
#include "Theme/clTheme.hpp"
#include "cl_config.h"
#include "globals.h"

#include <map>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dirdlg.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/radiobut.h>
#include <wx/sizer.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

namespace
{
const wxString kLastLocation = "NewXmakeProject/Location";
const wxString kLastLanguage = "NewXmakeProject/Language";

wxString GetDefaultLocation()
{
    const wxString last = clConfig::Get().Read(kLastLocation, wxString());
    return !last.empty() && wxFileName::DirExists(last) ? last : wxGetHomeDir() + "/Projects";
}

/// A name that is free in this folder, so that Enter is enough
wxString GetFreeName(const wxString& location, clNewProjectDlg::Type type)
{
    // Rust names look like this. With capital letters, its compiler warns
    const wxString first = type == clNewProjectDlg::Type::kXmake ? "MyProject" : "my_project";
    wxString name = first;
    for (int i = 2; wxFileName::Exists(location + "/" + name); ++i) {
        name = first + wxString::Format("%d", i);
    }
    return name;
}

wxString GetDescription(const wxString& type)
{
    static const std::map<wxString, wxString> descriptions = {
        {"C++", _("CodeLite's own project format, with makefiles")},
        {"File System Workspace", _("Any folder, with your own build commands. For example CMake")},
        {"Docker", _("Containers")},
    };
    const auto iter = descriptions.find(type);
    return iter == descriptions.end() ? wxString() : iter->second;
}
} // namespace

clNewProjectDlg::clNewProjectDlg(wxWindow* parent, const wxArrayString& types, Type selected)
    : wxDialog(parent,
               wxID_ANY,
               _("New Project"),
               wxDefaultPosition,
               wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_types(types)
{
    const wxColour dim = clTheme::Get(clThemeColour::kDimText);
    const auto add_text = [&](wxWindow* window, const wxString& text) {
        auto* label = new wxStaticText(window, wxID_ANY, text);
        label->SetForegroundColour(dim);
        return label;
    };
    auto* sizer = new wxBoxSizer(wxVERTICAL);

    m_xmake = AddRecommended(sizer,
                             _("C++ project with libraries (Xmake)"),
                             _("Ready to run: press F5 to build and start it.\n"
                               "Thousands of libraries: name one, and it is downloaded and set up for you."));
    m_cargo = AddRecommended(sizer,
                             _("Rust project with libraries (Cargo)"),
                             _("Ready to run: press F5 to build and start it.\n"
                               "All the libraries of crates.io, the official place for them."));
    m_python = AddRecommended(
        sizer, _("Python project"), _("Its own environment for libraries. uv adds them and downloads Python"));
    m_fields = CreateFields();
    sizer->AddSpacer(clTheme::Scale(12));
    sizer->Add(m_fields, wxSizerFlags().Expand().Border(wxLEFT, 40));

    sizer->Add(new wxStaticLine(this), wxSizerFlags().Expand().Border(wxALL, 16));
    sizer->Add(add_text(this, _("Other project types")), wxSizerFlags().Border(wxLEFT | wxBOTTOM, 16));
    auto* grid = new wxFlexGridSizer(2, 4, 16);
    grid->AddGrowableCol(1);
    for (const wxString& type : m_types) {
        // The own name of this type is too short here
        auto* button = new wxRadioButton(this, wxID_ANY, type == "C++" ? wxString(_("C++ workspace")) : type);
        button->Bind(wxEVT_RADIOBUTTON, [this](wxCommandEvent&) { UpdateState(); });
        grid->Add(button, wxSizerFlags().CenterVertical());
        grid->Add(add_text(this, GetDescription(type)), wxSizerFlags().CenterVertical());
        m_others.push_back(button);
    }
    sizer->Add(grid, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT, 16));
    sizer->AddStretchSpacer();

    auto* buttons = new wxStdDialogButtonSizer;
    m_ok = new wxButton(this, wxID_OK, _("Create"));
    buttons->AddButton(m_ok);
    buttons->AddButton(new wxButton(this, wxID_CANCEL));
    buttons->Realize();
    sizer->Add(buttons, wxSizerFlags().Expand().Border(wxALL, 16));
    SetSizer(sizer);

    m_ok->SetDefault();
    m_xmake->Bind(wxEVT_RADIOBUTTON, [this](wxCommandEvent&) { UpdateState(); });
    m_cargo->Bind(wxEVT_RADIOBUTTON, [this](wxCommandEvent&) { UpdateState(); });
    m_python->Bind(wxEVT_RADIOBUTTON, [this](wxCommandEvent&) { UpdateState(); });
    m_ok->Bind(wxEVT_BUTTON, &clNewProjectDlg::OnOK, this);
    if (selected == Type::kOther && !m_others.empty()) {
        m_others.front()->SetValue(true);
        m_others.front()->SetFocus();
    } else {
        (selected == Type::kCargo    ? m_cargo
         : selected == Type::kPython ? m_python
                                     : m_xmake)
            ->SetValue(true);
        m_name->SetFocus();
    }
    UpdateState();
    m_name->SelectAll();
    Fit();
    CentreOnParent();
}

wxRadioButton* clNewProjectDlg::AddRecommended(wxSizer* sizer, const wxString& text, const wxString& detail)
{
    auto* title = new wxBoxSizer(wxHORIZONTAL);
    auto* button = new wxRadioButton(this, wxID_ANY, text, wxDefaultPosition, wxDefaultSize, m_xmake ? 0 : wxRB_GROUP);
    button->SetFont(button->GetFont().Bold());
    auto* badge = new wxStaticText(this, wxID_ANY, " " + wxString(_("Recommended")) + " ");
    badge->SetBackgroundColour(clTheme::Get(clThemeColour::kAccent));
    badge->SetForegroundColour(clTheme::Get(clThemeColour::kAccentText));
    title->Add(button, wxSizerFlags().CenterVertical());
    title->Add(badge, wxSizerFlags().CenterVertical().Border(wxLEFT, 8));
    sizer->Add(title, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxTOP, 16));
    sizer->AddSpacer(clTheme::Scale(4));
    auto* label = new wxStaticText(this, wxID_ANY, detail);
    label->SetForegroundColour(clTheme::Get(clThemeColour::kDimText));
    sizer->Add(label, wxSizerFlags().Border(wxLEFT, 40));
    return button;
}

wxPanel* clNewProjectDlg::CreateFields()
{
    auto* panel = new wxPanel(this);
    auto* grid = new wxFlexGridSizer(2, 8, 8);
    grid->AddGrowableCol(1);
    const auto add_label = [&](const wxString& text) {
        auto* label = new wxStaticText(panel, wxID_ANY, text);
        grid->Add(label, wxSizerFlags().CenterVertical());
        return label;
    };
    const wxString location = GetDefaultLocation();
    add_label(_("Name:"));
    m_name = new wxTextCtrl(panel, wxID_ANY, GetFreeName(location, Type::kXmake));
    m_free_name = m_name->GetValue();
    m_name->SetMinSize(wxSize(clTheme::Scale(380), -1));
    grid->Add(m_name, wxSizerFlags().Expand());

    add_label(_("Location:"));
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    m_location = new wxTextCtrl(panel, wxID_ANY, location);
    auto* browse = new wxButton(panel, wxID_ANY, _("Browse..."));
    row->Add(m_location, wxSizerFlags(1).CenterVertical());
    row->Add(browse, wxSizerFlags().CenterVertical().Border(wxLEFT, 8));
    grid->Add(row, wxSizerFlags().Expand());

    m_language_label = add_label(_("Language:"));
    m_language = new wxChoice(panel, wxID_ANY);
    m_language->Append("C++ 20");
    m_language->Append("C 17");
    m_language->SetSelection(clConfig::Get().Read(kLastLanguage, 0) == 1 ? 1 : 0);
    grid->Add(m_language);

    m_kind_label = add_label(_("Type:"));
    m_kind = new wxChoice(panel, wxID_ANY);
    m_kind->Append(_("Program"));
    m_kind->Append(_("Library"));
    m_kind->SetSelection(0);
    grid->Add(m_kind);
    // Only one of the two is visible, see UpdateFields()
    m_kind_label->Hide();
    m_kind->Hide();

    grid->AddSpacer(0);
    m_result = new wxStaticText(
        panel, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_MIDDLE);
    grid->Add(m_result, wxSizerFlags().Expand());

    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(grid, wxSizerFlags().Expand().Border(wxRIGHT, 16));
    panel->SetSizer(sizer);

    m_name->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { UpdateState(); });
    m_location->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { UpdateState(); });
    browse->Bind(wxEVT_BUTTON, &clNewProjectDlg::OnBrowse, this);
    return panel;
}

clNewProjectDlg::Type clNewProjectDlg::GetType() const
{
    return m_xmake->GetValue()    ? Type::kXmake
           : m_cargo->GetValue()  ? Type::kCargo
           : m_python->GetValue() ? Type::kPython
                                  : Type::kOther;
}

wxString clNewProjectDlg::GetOtherType() const
{
    for (size_t i = 0; i < m_others.size(); ++i) {
        if (m_others[i]->GetValue()) {
            return m_types[i];
        }
    }
    return {};
}

wxString clNewProjectDlg::GetFolder() const
{
    wxString location = m_location->GetValue().Trim().Trim(false);
    if (location == "~" || location.StartsWith("~/")) {
        location = wxGetHomeDir() + location.Mid(1);
    }
    return wxFileName(location, m_name->GetValue().Trim().Trim(false)).GetFullPath();
}

wxString clNewProjectDlg::CheckName() const
{
    switch (GetType()) {
    case Type::kCargo:
        return clCargo::CheckProjectName(m_name->GetValue());
    case Type::kPython:
        return clPython::CheckProjectName(m_name->GetValue());
    default:
        return clXmake::CheckProjectName(m_name->GetValue());
    }
}

void clNewProjectDlg::UpdateState()
{
    const Type type = GetType();
    m_fields->Enable(type != Type::kOther);
    const bool is_cargo = type == Type::kCargo;
    const bool is_xmake = type == Type::kXmake;
    if (type != Type::kOther && (m_kind->IsShown() != is_cargo || m_language->IsShown() != is_xmake)) {
        m_kind_label->Show(is_cargo);
        m_kind->Show(is_cargo);
        m_language_label->Show(is_xmake);
        m_language->Show(is_xmake);
        m_fields->Layout();
    }
    if (type != Type::kOther && m_name->GetValue() == m_free_name) {
        // The user did not write a name yet
        m_free_name = GetFreeName(m_location->GetValue(), type);
        if (m_name->GetValue() != m_free_name) {
            m_name->ChangeValue(m_free_name);
        }
    }
    if (type == Type::kOther) {
        m_ok->SetLabel(_("Next..."));
        m_ok->Enable();
        return;
    }
    m_ok->SetLabel(_("Create"));

    wxString problem = CheckName();
    if (problem.empty() && !wxFileName(GetFolder()).IsAbsolute()) {
        problem = _("The location must be the full path of a folder");
    }
    if (problem.empty() && wxFileName::Exists(GetFolder())) {
        problem = _("There is already something with this name in this location");
    }
    m_ok->Enable(problem.empty());
    m_result->SetForegroundColour(clTheme::Get(problem.empty() ? clThemeColour::kDimText : clThemeColour::kError));
    m_result->SetLabel(problem.empty() ? wxString(_("New folder: ")) + GetFolder() : problem);
}

void clNewProjectDlg::OnBrowse(wxCommandEvent& event)
{
    wxUnusedVar(event);
    const wxString path = ::wxDirSelector(
        _("Select the folder for your projects"), m_location->GetValue(), wxDD_DEFAULT_STYLE, wxDefaultPosition, this);
    if (!path.empty()) {
        m_location->SetValue(path);
    }
}

void clNewProjectDlg::OnOK(wxCommandEvent& event)
{
    if (GetType() != Type::kOther) {
        wxString error;
        if (GetType() == Type::kCargo) {
            const auto kind = m_kind->GetSelection() == 1 ? clCargo::Kind::kLibrary : clCargo::Kind::kProgram;
            m_source_file = clCargo::CreateProject(GetFolder(), m_name->GetValue(), kind, error);
        } else if (GetType() == Type::kPython) {
            m_source_file = clPython::CreateProject(GetFolder(), m_name->GetValue(), error);
        } else {
            const auto language = m_language->GetSelection() == 1 ? clXmake::Language::kC : clXmake::Language::kCxx;
            m_source_file = clXmake::CreateProject(GetFolder(), m_name->GetValue(), language, error);
        }
        if (m_source_file.empty()) {
            ::wxMessageBox(error, _("New Project"), wxOK | wxCENTER | wxICON_WARNING, this);
            return;
        }
        clConfig::Get().Write(kLastLocation, wxFileName(GetFolder()).GetPath());
        clConfig::Get().Write(kLastLanguage, m_language->GetSelection());
    }
    event.Skip();
}
