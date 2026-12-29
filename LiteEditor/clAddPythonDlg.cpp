#include "clAddPythonDlg.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "LSP/PythonTools.hpp"
#include "Python/clPython.hpp"
#include "Rust/clCargoProject.hpp"
#include "Theme/clTheme.hpp"
#include "clProjectLibraries.hpp"
#include "clSelectableText.hpp"
#include "clSizeTag.hpp"
#include "clThemedListCtrl.h"
#include "cl_standard_paths.h"
#include "event_notifier.h"
#include "fileextmanager.h"
#include "fileutils.h"
#include "frame.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "mainbook.h"

#include <algorithm>
#include <assistant/common/json.hpp>
#include <fstream>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/srchctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/weakref.h>
#include <wx/wupdlock.h>
#include <wx/xrc/xmlres.h>

namespace
{
constexpr int kSearchDelay = 250;
constexpr size_t kMaxRows = 200;
constexpr time_t kNamesAge = 14 * 24 * 60 * 60; // then the names are downloaded again

wxWeakRef<clAddPythonDlg> the_python_dialog;

wxString ToWx(const std::string& text) { return wxString::FromUTF8(text); }

wxString GetDataFile(const wxString& name) { return clStandardPaths::Get().GetDataDir() + "/python-libraries/" + name; }

wxString GetNamesFile() { return clStandardPaths::Get().GetUserDataDir() + "/pypi-names.json"; }

std::vector<std::string> ReadLines(const wxString& path)
{
    std::vector<std::string> lines;
    std::ifstream file{path.ToStdString(wxConvUTF8)};
    for (std::string line; std::getline(file, line);) {
        if (!line.empty()) {
            lines.push_back(line);
        }
    }
    return lines;
}

/// A text of pypi.org, or empty when it is not one
std::string GetText(const nlohmann::json& object, const char* key)
{
    const auto iter = object.find(key);
    return iter != object.end() && iter->is_string() ? iter->get<std::string>() : std::string();
}

/// "1.2.3" and not "1.2.3rc1"
bool IsRelease(const std::string& version)
{
    return !version.empty() && version.find_first_not_of("0123456789.") == std::string::npos;
}

std::vector<long> Parts(const std::string& version)
{
    std::vector<long> parts;
    for (const wxString& part : wxSplit(ToWx(version), '.', 0)) {
        long number = 0;
        part.ToLong(&number);
        parts.push_back(number);
    }
    return parts;
}

/// "2024.02" of pypi.org is "2024.2" in the environment, and "1.0" can be "1.0.0"
bool IsSameVersion(const std::string& a, const std::string& b)
{
    const auto trim = [](const std::string& version) {
        auto parts = Parts(version.substr(0, version.find_first_not_of("0123456789.")));
        while (!parts.empty() && parts.back() == 0) {
            parts.pop_back();
        }
        return parts;
    };
    return trim(a) == trim(b);
}
} // namespace

wxString clAddPythonDlg::GetProject()
{
    const auto& workspace = clFileSystemWorkspace::Get();
    const wxString top = workspace.IsOpen() ? workspace.GetDir() : wxString();
    IEditor* editor = clGetManager()->GetActiveEditor();
    wxString project;
    if (editor && !editor->IsRemoteFile()) {
        project = clPython::FindProject(editor->GetFileName().GetFullPath(), top);
    }
    return project.empty() && clPython::IsProject(top) ? top : project;
}

bool clAddPythonDlg::IsForPython()
{
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (editor && !editor->IsRemoteFile()) {
        const auto type = FileExtManager::GetType(editor->GetFileName().GetFullName());
        if (type == FileExtManager::TypePython || editor->GetFileName().GetFullName() == clPython::kProjectFile) {
            return true;
        }
        if (type == FileExtManager::TypeSourceC || type == FileExtManager::TypeSourceCpp ||
            type == FileExtManager::TypeHeader || type == FileExtManager::TypeRust) {
            return false;
        }
    }
    const auto& workspace = clFileSystemWorkspace::Get();
    return workspace.IsOpen() && clPython::IsProject(workspace.GetDir());
}

wxString clAddPythonDlg::GetLibraryOfImport(const wxString& module)
{
    static std::string table;
    if (table.empty()) {
        for (const auto& line : ReadLines(GetDataFile("import-names.txt"))) {
            table += line + "\n";
        }
    }
    return ToWx(clPython::GetLibraryOfImport(module.ToStdString(wxConvUTF8), table));
}

bool clAddPythonDlg::IsBusy() { return the_python_dialog && the_python_dialog->m_job == Job::kAdd; }

void clAddPythonDlg::Open(wxWindow* parent, const wxString& name)
{
    if (!the_python_dialog) {
        the_python_dialog = new clAddPythonDlg(parent);
    }
    the_python_dialog->Show();
    the_python_dialog->Raise();
    if (the_python_dialog->m_job != Job::kAdd) {
        the_python_dialog->ReadProject();
        the_python_dialog->ShowName(name);
    }
}

clAddPythonDlg::clAddPythonDlg(wxWindow* parent)
    : wxDialog(parent,
               wxID_ANY,
               _("Add Python Library"),
               wxDefaultPosition,
               wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_search_timer(this)
{
    SetName("AddPythonDlg"); // the AI tools look for an open window by this name
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    const auto flags = wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxTOP, 10);
    m_search = new wxSearchCtrl(this, wxID_ANY);
    m_search->SetDescriptiveText(_("Name of a library, for example requests"));
    sizer->Add(m_search, flags);

    auto* middle = new wxBoxSizer(wxHORIZONTAL);
    m_list = new clThemedListCtrl(this);
    m_list->SetShowHeader(false);
    m_list->AppendTextColumn(_("Name"));
    m_list->SetMinSize(wxSize(clTheme::Scale(240), clTheme::Scale(320)));
    middle->Add(m_list, wxSizerFlags(2).Expand());
    m_details = new wxScrolledWindow(this);
    m_details->SetScrollRate(0, 10);
    m_details->SetMinSize(wxSize(clTheme::Scale(380), clTheme::Scale(320)));
    m_details->SetSizer(new wxBoxSizer(wxVERTICAL));
    middle->Add(m_details, wxSizerFlags(3).Expand().Border(wxLEFT, 10));
    sizer->Add(middle, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxTOP, 10));

    m_status = new wxStaticText(this, wxID_ANY, wxEmptyString);
    sizer->Add(m_status, flags);
    m_log = new wxTextCtrl(this,
                           wxID_ANY,
                           wxEmptyString,
                           wxDefaultPosition,
                           wxSize(-1, clTheme::Scale(80)),
                           wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    sizer->Add(m_log, flags);
    m_log->Hide();

    auto* bottom = new wxBoxSizer(wxHORIZONTAL);
    m_project_label =
        new wxStaticText(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_MIDDLE);
    bottom->Add(m_project_label, wxSizerFlags(1).CenterVertical());
    bottom->Add(new wxStaticText(this, wxID_ANY, _("Version:")), wxSizerFlags().CenterVertical().Border(wxLEFT, 10));
    m_version = new wxChoice(this, wxID_ANY);
    m_version->SetMinSize(wxSize(clTheme::Scale(130), -1));
    bottom->Add(m_version, wxSizerFlags().CenterVertical().Border(wxLEFT, 6));
    m_add = new wxButton(this, wxID_OK, _("Add"));
    bottom->Add(m_add, wxSizerFlags().CenterVertical().Border(wxLEFT, 10));
    bottom->Add(new wxButton(this, wxID_CANCEL, _("Close")), wxSizerFlags().CenterVertical().Border(wxLEFT, 6));
    sizer->Add(bottom, wxSizerFlags().Expand().Border(wxALL, 10));
    SetSizerAndFit(sizer);
    clMakeTextSelectable(this);
    CentreOnParent();

    m_search->Bind(wxEVT_TEXT, &clAddPythonDlg::OnSearch, this);
    m_list->Bind(wxEVT_DATAVIEW_SELECTION_CHANGED, &clAddPythonDlg::OnSelection, this);
    m_add->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Add(); });
    Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Close(); }, wxID_CANCEL);
    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& event) {
        if (m_job == Job::kAdd) {
            // uv goes on; the window comes back with "Add Library"
            Hide();
            event.Veto();
            return;
        }
        Destroy();
    });
    Bind(wxEVT_TIMER, &clAddPythonDlg::OnTimer, this);
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &clAddPythonDlg::OnOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &clAddPythonDlg::OnTerminated, this);
    ReadNames();
}

clAddPythonDlg::~clAddPythonDlg()
{
    if (m_process) {
        m_process->Detach();
        m_process->Terminate();
        wxDELETE(m_process);
    }
}

void clAddPythonDlg::ReadProject()
{
    m_project = GetProject();
    m_project_label->SetLabel(m_project.empty() ? wxString(_("Open a Python project first (File > New Python Project)"))
                                                : wxString::Format(_("Add to: %s"), m_project));
}

void clAddPythonDlg::ReadNames()
{
    if (m_popular.empty()) {
        m_popular = ReadLines(GetDataFile("popular.txt"));
    }
    // All names of pypi.org, as pypi.org sends them: ...{"_last-serial":1,"name":"requests"}...
    m_all.clear();
    std::ifstream file{GetNamesFile().ToStdString(wxConvUTF8), std::ios::binary};
    const std::string text{std::istreambuf_iterator<char>{file}, {}};
    static const std::string key = "\"name\":";
    for (size_t pos = text.find(key); pos != std::string::npos; pos = text.find(key, pos + 1)) {
        const size_t begin = text.find('"', pos + key.size());
        const size_t end = begin == std::string::npos ? begin : text.find('"', begin + 1);
        if (end == std::string::npos) {
            break;
        }
        m_all.push_back(text.substr(begin + 1, end - begin - 1));
    }
    const wxFileName saved{GetNamesFile()};
    m_names_are_old =
        !saved.FileExists() || wxDateTime::Now().GetTicks() - saved.GetModificationTime().GetTicks() > kNamesAge;
}

void clAddPythonDlg::RefreshNames()
{
    if (m_process || !m_names_are_old) {
        return;
    }
    m_names_are_old = false; // try once for each window
    m_job = Job::kNames;
    m_output.clear();
    const std::vector<wxString> command = {"curl",
                                           "-fsSL",
                                           "--compressed",
                                           "-H",
                                           "Accept: application/vnd.pypi.simple.v1+json",
                                           "-o",
                                           GetNamesFile() + ".new",
                                           "https://pypi.org/simple/"};
    m_process = ::CreateAsyncProcess(this, command, IProcessCreateDefault | IProcessNoPty);
    if (!m_process) {
        m_job = Job::kNone;
    }
}

void clAddPythonDlg::ShowName(const wxString& name)
{
    m_search->ChangeValue(name.empty() ? name : GetLibraryOfImport(name));
    m_selected.clear();
    UpdateList();
    if (!name.empty()) {
        Select(GetLibraryOfImport(name));
    } else if (!m_rows.empty()) {
        Select(ToWx(m_rows[0]));
    }
    m_search->SetFocus();
}

void clAddPythonDlg::UpdateList()
{
    const std::string text = clPython::Normalise(m_search->GetValue().Trim().Trim(false).ToStdString(wxConvUTF8));
    m_rows.clear();
    const auto add = [this](const std::string& name) {
        if (m_rows.size() < kMaxRows && std::ranges::find(m_rows, name) == m_rows.end()) {
            m_rows.push_back(name);
        }
    };
    if (text.empty()) {
        std::ranges::for_each(m_popular, add);
    } else {
        // The exact name, then the popular ones, then all others
        if (clPython::IsValidName(text)) {
            add(text);
        }
        for (const auto* names : {&m_popular, &m_all}) {
            for (const bool at_start : {true, false}) {
                for (const auto& name : *names) {
                    if (m_rows.size() >= kMaxRows) {
                        break;
                    }
                    const size_t pos = clPython::Normalise(name).find(text);
                    if (pos != std::string::npos && (pos == 0) == at_start && clPython::Normalise(name) != text) {
                        add(name);
                    }
                }
            }
        }
    }
    wxWindowUpdateLocker locker{m_list};
    m_list->DeleteAllItems();
    for (size_t i = 0; i < m_rows.size(); ++i) {
        wxVector<wxVariant> row;
        row.push_back(ToWx(m_rows[i]));
        m_list->AppendItem(row, i);
    }
}

void clAddPythonDlg::Select(const wxString& name)
{
    m_selected = clPython::Normalise(name.ToStdString(wxConvUTF8));
    for (size_t i = 0; i < m_rows.size(); ++i) {
        if (clPython::Normalise(m_rows[i]) == m_selected) {
            const auto item = m_list->RowToItem(i);
            m_list->Select(item);
            m_list->EnsureVisible(item);
            break;
        }
    }
    AskPyPI(ToWx(m_selected));
}

void clAddPythonDlg::AskPyPI(const wxString& name)
{
    const std::string wanted = name.ToStdString(wxConvUTF8);
    // This is the newest choice: an older one that still waits must not replace it
    m_waiting.clear();
    if (!clPython::IsValidName(wanted) || m_info_of == wanted) {
        UpdateDetails();
        return;
    }
    if (m_process) {
        m_waiting = wanted;
        if (m_job == Job::kNames) {
            // What the user looks at is more important
            m_process->Detach();
            m_process->Terminate();
            wxDELETE(m_process);
            m_job = Job::kNone;
        } else {
            UpdateDetails();
            return;
        }
    }
    m_job = Job::kInfo;
    m_output.clear();
    m_info_of = wanted;
    m_versions.clear();
    m_summary.clear();
    m_size_mb = -1;
    m_is_known = true;
    const std::vector<wxString> command = {
        "curl", "-sSL", "--max-time", "30", "https://pypi.org/pypi/" + name + "/json"};
    m_process = ::CreateAsyncProcess(this, command, IProcessCreateDefault | IProcessNoPty);
    if (!m_process) {
        m_job = Job::kNone;
        m_is_known = false;
    }
    UpdateDetails();
}

void clAddPythonDlg::OnSearch(wxCommandEvent& event)
{
    wxUnusedVar(event);
    m_search_timer.StartOnce(kSearchDelay);
}

void clAddPythonDlg::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_job == Job::kAdd) {
        // The selection is the library that is added: the search waits until that is done
        m_search_timer.StartOnce(kSearchDelay);
        return;
    }
    UpdateList();
    if (!m_rows.empty()) {
        Select(ToWx(m_rows[0]));
    }
}

void clAddPythonDlg::OnSelection(wxDataViewEvent& event)
{
    const auto item = event.GetItem();
    if (item.IsOk() && m_job != Job::kAdd) {
        const size_t row = m_list->ItemToRow(item);
        if (row < m_rows.size() && clPython::Normalise(m_rows[row]) != m_selected) {
            m_selected = clPython::Normalise(m_rows[row]);
            AskPyPI(ToWx(m_selected));
        }
    }
}

void clAddPythonDlg::UpdateDetails()
{
    wxWindowUpdateLocker locker{this};
    auto* sizer = m_details->GetSizer();
    sizer->Clear(true);
    const int width = m_details->GetClientSize().x > 100 ? m_details->GetClientSize().x - 20 : clTheme::Scale(360);
    const auto add = [&](const wxString& text, bool is_bold = false, bool is_dim = false) {
        auto* label = new wxStaticText(m_details, wxID_ANY, wxEmptyString);
        if (is_bold) {
            label->SetFont(label->GetFont().Bold());
        }
        if (is_dim) {
            label->SetForegroundColour(clTheme::Get(clThemeColour::kDimText));
        }
        label->SetLabelText(text);
        label->Wrap(width);
        sizer->Add(label, wxSizerFlags().Border(wxBOTTOM, 6));
    };
    const bool is_loaded = m_info_of == m_selected && !m_versions.empty();
    std::string installed;
    if (!m_project.empty()) {
        const auto all = clPython::ReadInstalled(m_project);
        if (const auto iter = all.find(m_selected); iter != all.end()) {
            installed = iter->second;
        }
    }
    if (!m_selected.empty()) {
        add(ToWx(m_selected), true);
    }
    if (!installed.empty()) {
        add(wxString::Format(_("Already in this project: version %s"), installed), false, true);
    }
    if (is_loaded) {
        add(ToWx(m_summary));
        sizer->Add(
            clSizeTag::Create(m_details, std::max(m_size_mb, 0.0), m_size_mb < 0), wxSizerFlags().Border(wxBOTTOM, 6));
        add(wxString::Format(_("Newest version: %s"), m_versions[0]), false, true);
        if (!m_python.empty()) {
            add(wxString::Format(_("Needs Python %s"), ToWx(m_python)), false, true);
        }
        if (!m_license.empty()) {
            add(wxString::Format(_("License: %s"), ToWx(m_license)), false, true);
        }
        const wxString address = "https://pypi.org/project/" + ToWx(m_selected) + "/";
        add(_("From pypi.org, the official list of Python libraries. Anyone can publish there: check the name."),
            false,
            true);
        for (const wxString& url : {address, ToWx(m_home)}) {
            if (url.StartsWith("https://") || url.StartsWith("http://")) {
                auto* link = new wxStaticText(
                    m_details, wxID_ANY, url, wxDefaultPosition, wxSize(width, -1), wxST_ELLIPSIZE_END);
                link->SetForegroundColour(clTheme::Get(clThemeColour::kLink));
                link->SetCursor(wxCURSOR_HAND);
                link->Bind(wxEVT_LEFT_UP, [link, url](wxMouseEvent&) {
                    if (!clHasSelectedText(link)) {
                        ::wxLaunchDefaultBrowser(url);
                    }
                });
                sizer->Add(link, wxSizerFlags().Border(wxBOTTOM, 6));
            }
        }
    } else if (!m_selected.empty()) {
        add(!m_is_known && m_info_of == m_selected
                ? _("pypi.org has no library with this name, or it could not be asked.")
                : _("Asking pypi.org..."),
            false,
            true);
    }
    clMakeTextSelectable(m_details);
    m_details->FitInside();
    m_details->Layout();

    const wxString chosen = m_version->GetStringSelection();
    wxArrayString versions;
    for (const auto& version : m_versions) {
        versions.Add(ToWx(version));
    }
    if (m_version->GetStrings() != versions) {
        m_version->Set(versions);
        m_version->SetSelection(versions.empty() ? wxNOT_FOUND : 0);
    } else if (!chosen.empty()) {
        m_version->SetStringSelection(chosen);
    }
    m_add->Enable(is_loaded && !m_project.empty() && m_job != Job::kAdd);
}

void clAddPythonDlg::Log(const wxString& text)
{
    if (!m_log->IsShown()) {
        m_log->Show();
        GetSizer()->Layout();
        SetSize(GetSize().x, GetSize().y + m_log->GetSize().y);
    }
    m_log->AppendText(text);
}

void clAddPythonDlg::Add()
{
    ReadProject(); // the user can be in another project now
    if (m_project.empty() || m_info_of != m_selected || m_versions.empty() || m_job == Job::kAdd) {
        return;
    }
    const wxString uv = clPython::FindUv();
    if (uv.empty()) {
        wxCommandEvent setup{wxEVT_MENU, XRCID("setup_python")};
        clMainFrame::Get()->GetEventHandler()->AddPendingEvent(setup);
        return;
    }
    if (!clCargoProject::IsTrusted(m_project)) {
        // uv reads the settings of the project, and it can run its code to build it
        wxMessageDialog dialog(this,
                               _("Adding a library can run code of this project and of the library.") + "\n\n" +
                                   _("Do you trust this project?"),
                               _("Trust this project?"),
                               wxOK | wxCANCEL | wxCENTER | wxICON_QUESTION);
        dialog.SetOKCancelLabels(_("Trust It"), _("Cancel"));
        if (dialog.ShowModal() != wxID_OK) {
            return;
        }
        clCargoProject::Trust(m_project);
    }
    if (m_process) {
        // Only a question to pypi.org
        m_process->Detach();
        m_process->Terminate();
        wxDELETE(m_process);
    }

    const wxString version = m_version->GetStringSelection();
    const wxString name = ToWx(m_selected);
    const bool is_newest = m_version->GetSelection() == 0;
    m_steps.clear();
    m_wanted = version.ToStdString(wxConvUTF8);
    if (wxFileName::FileExists(m_project + "/" + clPython::kProjectFile)) {
        // uv writes it into pyproject.toml, makes the environment and installs it. For a library that is there
        // already, uv keeps the old version unless the new one is named
        wxString wanted = name;
        if (!is_newest) {
            wanted << "==" << version;
        } else if (IsListed()) {
            wanted << ">=" << version;
        } else {
            m_wanted.clear(); // uv takes the newest one that fits the Python of the project
        }
        m_steps.push_back({uv, "add", "--no-progress", wanted});
    } else {
        const wxString python = clPython::GetEnvironmentPython(m_project);
        if (!wxFileName::FileExists(python)) {
            m_steps.push_back({uv, "venv", "--no-progress", clPython::kEnvironment});
        }
        m_steps.push_back({uv, "pip", "install", "--no-progress", "--python", python, name + "==" + version});
    }
    m_job = Job::kAdd;
    m_status->SetLabel(wxString::Format(_("Adding %s %s..."), name, version));
    m_add->Disable();
    m_log->Clear();
    RunNextStep();
}

void clAddPythonDlg::RunNextStep()
{
    const auto command = m_steps.front();
    m_steps.erase(m_steps.begin());
    wxString line;
    for (const wxString& word : command) {
        line << word << " ";
    }
    Log(line + "\n");
    m_output.clear();
    m_process = ::CreateAsyncProcess(this, command, IProcessCreateDefault, m_project);
    if (!m_process) {
        Log(_("Could not start uv") + "\n");
        m_steps.clear();
        Finish();
    }
}

void clAddPythonDlg::OnOutput(clProcessEvent& event)
{
    if (m_job == Job::kAdd) {
        Log(event.GetOutput());
    } else {
        m_output += event.GetOutputRaw();
    }
}

void clAddPythonDlg::OnTerminated(clProcessEvent& event)
{
    if (event.GetProcess() != m_process) {
        delete event.GetProcess(); // one that was stopped
        return;
    }
    if (!event.GetOutput().empty()) {
        OnOutput(event);
    }
    wxDELETE(m_process);
    const Job job = m_job;
    switch (job) {
    case Job::kAdd:
        if (!m_steps.empty()) {
            RunNextStep();
            return;
        }
        Finish();
        return;
    case Job::kNames: {
        const wxString fresh = GetNamesFile() + ".new";
        // Half of a download does not end like this
        const wxFileName file{fresh};
        if (file.FileExists() && file.GetSize() > 1000000) {
            wxRenameFile(fresh, GetNamesFile(), true);
            m_job = Job::kNone;
            ReadNames();
        } else {
            wxLogNull no_log;
            wxRemoveFile(fresh);
        }
    } break;
    case Job::kInfo: {
        const auto json = nlohmann::json::parse(m_output, nullptr, false);
        m_is_known = json.is_object() && json.contains("info") && json["info"].is_object();
        if (m_is_known) {
            const auto& info = json["info"];
            m_summary = GetText(info, "summary");
            m_python = GetText(info, "requires_python");
            m_license = GetText(info, "license_expression");
            if (m_license.empty()) {
                m_license = GetText(info, "license");
                if (m_license.size() > 60) {
                    m_license.clear(); // the whole text of a license
                }
            }
            m_home = GetText(info, "home_page");
            if (m_home.empty() && info.contains("project_urls") && info["project_urls"].is_object()) {
                for (const char* key : {"Homepage", "homepage", "Documentation", "Source", "Repository"}) {
                    if (m_home = GetText(info["project_urls"], key); !m_home.empty()) {
                        break;
                    }
                }
            }
            m_versions.clear();
            if (json.contains("releases") && json["releases"].is_object()) {
                for (const auto& [version, files] : json["releases"].items()) {
                    const bool is_yanked =
                        !files.is_array() || files.empty() ||
                        std::ranges::all_of(files, [](const auto& f) { return f.value("yanked", false); });
                    if (IsRelease(version) && !is_yanked) {
                        m_versions.push_back(version);
                    }
                }
            }
            std::ranges::sort(m_versions, [](const auto& a, const auto& b) { return Parts(a) > Parts(b); });
            const std::string newest = GetText(info, "version");
            if (m_versions.empty() && !newest.empty()) {
                m_versions.push_back(newest);
            }
            // The size of the file that this computer gets (the libraries that it needs come on top)
            m_size_mb = -1;
            if (!m_versions.empty() && json.contains("releases") && json["releases"].contains(m_versions[0])) {
                for (const auto& file : json["releases"][m_versions[0]]) {
                    const std::string filename = file.value("filename", "");
#ifdef __WXMSW__
                    const bool is_ours = filename.ends_with("win_amd64.whl");
#else
                    const bool is_ours = filename.ends_with(".whl") && filename.find("x86_64") != std::string::npos &&
                                         filename.find("linux") != std::string::npos;
#endif
                    if (filename.ends_with("none-any.whl") || is_ours) {
                        m_size_mb = file.value("size", 0.0) / 1000000;
                        break;
                    }
                }
            }
        }
    } break;
    case Job::kNone:
        break;
    }
    m_job = Job::kNone;
    if (!m_waiting.empty()) {
        std::string name;
        name.swap(m_waiting);
        m_selected = name;
        AskPyPI(ToWx(name));
        return;
    }
    UpdateDetails();
    RefreshNames(); // nothing waits now
}

bool clAddPythonDlg::IsListed() const
{
    wxString text;
    const wxFileName file{m_project + "/" + clPython::kProjectFile};
    if (!file.FileExists() || !FileUtils::ReadFileContent(file, text)) {
        return false;
    }
    const auto listed = clPython::ParsePyproject(text.ToStdString(wxConvUTF8));
    return std::ranges::any_of(listed, [this](const auto& r) { return clPython::Normalise(r.name) == m_selected; });
}

void clAddPythonDlg::Finish()
{
    m_job = Job::kNone;
    // There is no exit code of uv, so look at the result: a library can be here from before
    const auto installed = clPython::ReadInstalled(m_project);
    const auto found = installed.find(m_selected);
    const bool is_ok = found != installed.end() && (m_wanted.empty() || IsSameVersion(found->second, m_wanted)) &&
                       (!wxFileName::FileExists(m_project + "/" + clPython::kProjectFile) || IsListed());
    m_status->SetLabel(is_ok ? wxString::Format(_("%s is in your project now."), ToWx(m_selected))
                             : wxString(_("It was not added. The lines below say why.")));
    if (is_ok) {
        const wxString requirements = m_project + "/" + clPython::kRequirementsFile;
        wxString text;
        if (!wxFileName::FileExists(m_project + "/" + clPython::kProjectFile) && wxFileName::FileExists(requirements) &&
            FileUtils::ReadFileContent(wxFileName(requirements), text)) {
            const auto listed = clPython::ParseRequirements(text.ToStdString(wxConvUTF8));
            if (std::ranges::none_of(
                    listed, [this](const auto& r) { return clPython::Normalise(r.name) == m_selected; })) {
                text << (text.empty() || text.EndsWith("\n") ? "" : "\n") << ToWx(m_selected) << "\n";
                FileUtils::WriteFileContent(wxFileName(requirements), text);
            }
        }
        // The server reads the environment only when it starts: without this, the import stays marked
        clLanguageServerEvent restart(wxEVT_LSP_RESTART);
        restart.SetLspName(PythonTools::BASEDPYRIGHT);
        EventNotifier::Get()->AddPendingEvent(restart);
    }
    clCommandEvent changed{wxEVT_LIBRARIES_CHANGED};
    EventNotifier::Get()->AddPendingEvent(changed);
    // uv wrote pyproject.toml
    clMainFrame::Get()->GetMainBook()->ReloadExternallyModified();
    UpdateDetails();
    if (!IsShown()) {
        Show();
    }
}
