#include "clAddCrateDlg.hpp"

#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "Rust/clCargo.hpp"
#include "Rust/clCargoProject.hpp"
#include "Theme/clTheme.hpp"
#include "Xmake/clXmakeProject.hpp"
#include "clProjectLibraries.hpp"
#include "clSelectableText.hpp"
#include "clSizeTag.hpp"
#include "clSystemPackages.hpp"
#include "clThemedListCtrl.h"
#include "drawingutils.h"
#include "event_notifier.h"
#include "fileutils.h"
#include "frame.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "mainbook.h"
#include "terminal_view.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <algorithm>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/checklst.h>
#include <wx/choice.h>
#include <wx/display.h>
#include <wx/filename.h>
#include <wx/gauge.h>
#include <wx/panel.h>
#include <wx/scrolwin.h>
#include <wx/simplebook.h>
#include <wx/sizer.h>
#include <wx/srchctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/weakref.h>
#include <wx/wupdlock.h>
#include <wx/xrc/xmlres.h>

namespace
{
/// crates.io allows one request in a second, so wait until the user stops typing
constexpr int kSizeDelay = 500; // milliseconds
constexpr int kSearchDelay = 450;
constexpr int kSystemCheckInterval = 2000;
/// The width of the texts on the right side
constexpr int kDetailsWidth = 400;
/// Longer lists are hard to use, and older versions are rarely wanted
constexpr size_t kMaxVersions = 60;
/// A library that is used less than this can be a wrong name, or a bad copy of a known library
constexpr long long kFewDownloads = 5000;

wxWeakRef<clAddCrateDlg> the_dialog;

/// The zoom of CodeLite and the text size of the desktop: the texts need the room
int Scale(int pixels)
{
    static constexpr int kNormalTextHeight = 17;
    const wxWindow* frame = EventNotifier::Get()->TopFrame();
    return std::max(clTheme::Scale(pixels), pixels * frame->GetCharHeight() / kNormalTextHeight);
}

wxSize ScaleSize(int width, int height) { return {Scale(width), height == wxDefaultCoord ? height : Scale(height)}; }

wxString ToWx(const std::string& text) { return wxString::FromUTF8(text); }
std::string ToStd(const wxString& text) { return text.ToStdString(wxConvUTF8); }

/// "actix_web" in the code is "actix-web" on crates.io. There is never a library for each of the two names
bool IsSameCrate(std::string a, std::string b)
{
    std::ranges::replace(a, '-', '_');
    std::ranges::replace(b, '-', '_');
    return wxString::FromUTF8(a).CmpNoCase(wxString::FromUTF8(b)) == 0;
}

wxString Join(const std::vector<std::string>& items)
{
    wxString text;
    for (const auto& item : items) {
        text << (text.empty() ? "" : ", ") << ToWx(item);
    }
    return text;
}

/// The local file of the active editor, or an empty text
wxString GetActiveFile()
{
    IEditor* editor = clGetManager()->GetActiveEditor();
    return editor && !editor->IsRemoteFile() ? editor->GetFileName().GetFullPath() : wxString();
}

/// How the packages of this computer are named, see system-packages.json
std::string GetSystem() { return clSystemPackages::GetFamily().ToStdString(); }
} // namespace

bool clAddCrateDlg::IsForRust()
{
    const wxFileName file{GetActiveFile()};
    if (file.GetExt() == "rs" || file.GetFullName() == clCargo::kProjectFile) {
        return true;
    }
    return clCargoProject::Get().IsOpen() && !clXmakeProject::Get().IsOpen();
}

void clAddCrateDlg::Open(wxWindow* parent, const wxString& name, Mode mode)
{
    if (!the_dialog) {
        the_dialog = new clAddCrateDlg(parent);
    }
    // While a library is installed, the window shows that
    if (the_dialog->m_state == State::kChoose || the_dialog->m_state == State::kDone) {
        the_dialog->ShowCrate(name, mode);
    }
    the_dialog->Show();
    the_dialog->Raise();
}

bool clAddCrateDlg::IsBusy()
{
    return the_dialog && (the_dialog->m_state == State::kDownload || the_dialog->m_state == State::kSystemPackages ||
                          the_dialog->m_state == State::kAdd);
}

clAddCrateDlg::clAddCrateDlg(wxWindow* parent)
    : wxDialog(parent,
               wxID_ANY,
               _("Add Library"),
               wxDefaultPosition,
               wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_crates_io(this)
    , m_installer(this)
    , m_system(this)
    , m_search_timer(this)
    , m_system_timer(this)
    , m_size_timer(this)
{
    // The same name as the window for C and C++: the AI plugin looks for it
    SetName("AddLibraryDlg");
    SetSizer(new wxBoxSizer(wxVERTICAL));
    m_book = new wxSimplebook(this);
    m_book->AddPage(CreateChoosePage(m_book), "");
    m_book->AddPage(CreateInstallPage(m_book), "");
    GetSizer()->Add(m_book, wxSizerFlags(1).Expand().Border(wxALL, 10));

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    m_target_label = new wxStaticText(this, wxID_ANY, _("Add to:"));
    m_target = new wxChoice(this, wxID_ANY);
    m_target->SetToolTip(_("The part of your project that uses the new library"));
    m_back = new wxButton(this, wxID_ANY, _("Back"));
    m_close = new wxButton(this, wxID_CANCEL, _("Close"));
    m_main = new wxButton(this, wxID_OK, _("Download and Add"));
    buttons->Add(m_target_label, wxSizerFlags().CenterVertical().Border(wxRIGHT, 5));
    buttons->Add(m_target, wxSizerFlags().CenterVertical());
    buttons->AddStretchSpacer();
    buttons->Add(m_back, wxSizerFlags().Border(wxRIGHT, 5));
    buttons->Add(m_close, wxSizerFlags().Border(wxRIGHT, 5));
    buttons->Add(m_main);
    GetSizer()->Add(buttons, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 10));

    m_target->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
        UpdateList();
        SelectCrate(m_selected);
    });
    m_search->Bind(wxEVT_TEXT, [this](wxCommandEvent& event) {
        event.Skip();
        m_search_timer.StartOnce(kSearchDelay);
    });
    m_search->Bind(wxEVT_CHAR_HOOK, &clAddCrateDlg::OnSearchKey, this);
    m_list->Bind(wxEVT_DATAVIEW_SELECTION_CHANGED, &clAddCrateDlg::OnSelection, this);
    m_main->Bind(wxEVT_BUTTON, &clAddCrateDlg::OnMainButton, this);
    m_back->Bind(wxEVT_BUTTON, &clAddCrateDlg::OnBack, this);
    m_close->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Close(); });
    Bind(wxEVT_CLOSE_WINDOW, &clAddCrateDlg::OnClose, this);
    Bind(wxEVT_ACTIVATE, &clAddCrateDlg::OnActivate, this);
    Bind(wxEVT_TIMER, &clAddCrateDlg::OnSearchTimer, this, m_search_timer.GetId());
    Bind(wxEVT_TIMER, &clAddCrateDlg::OnSystemTimer, this, m_system_timer.GetId());
    Bind(wxEVT_CRATES_IO_SEARCH, &clAddCrateDlg::OnSearchAnswer, this);
    Bind(wxEVT_CRATES_IO_CRATE, &clAddCrateDlg::OnCrateAnswer, this);
    Bind(wxEVT_CRATES_CHECKED, &clAddCrateDlg::OnChecked, this);
    Bind(wxEVT_CRATES_MEASURED, &clAddCrateDlg::OnMeasured, this);
    Bind(wxEVT_TIMER, &clAddCrateDlg::OnSizeTimer, this, m_size_timer.GetId());
    Bind(wxEVT_CRATES_OUTPUT, &clAddCrateDlg::OnOutput, this);
    Bind(wxEVT_CRATES_DONE, &clAddCrateDlg::OnDone, this);
    Bind(wxEVT_LIBRARY_SYSTEM_CHECKED, &clAddCrateDlg::OnSystemChecked, this);
    EventNotifier::Get()->Bind(wxEVT_CARGO_SETUP_DONE, &clAddCrateDlg::OnCargoReady, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &clAddCrateDlg::OnThemeChanged, this);

    wxSize size{Scale(1040), Scale(660)};
    size.DecTo(wxDisplay{parent}.GetClientArea().GetSize() * 0.95);
    SetSize(size);
    clMakeTextSelectable(this);
    CentreOnParent();
}

clAddCrateDlg::~clAddCrateDlg()
{
    EventNotifier::Get()->Unbind(wxEVT_CARGO_SETUP_DONE, &clAddCrateDlg::OnCargoReady, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &clAddCrateDlg::OnThemeChanged, this);
}

wxWindow* clAddCrateDlg::CreateChoosePage(wxWindow* parent)
{
    auto* page = new wxPanel(parent);
    page->SetSizer(new wxBoxSizer(wxVERTICAL));

    m_search = new wxSearchCtrl(page, wxID_ANY);
    m_search->SetHint(_("Search crates.io, the official list, by name or by what a library does, for example json"));
    m_search->ShowCancelButton(true);
    page->GetSizer()->Add(m_search, wxSizerFlags().Expand());

    auto* project = new wxBoxSizer(wxHORIZONTAL);
    m_project_label = new wxStaticText(page, wxID_ANY, "");
    m_setup_button = new wxButton(page, wxID_ANY, _("Set Up Rust..."));
    m_setup_button->Bind(wxEVT_BUTTON, [](wxCommandEvent&) {
        wxCommandEvent event{wxEVT_MENU, XRCID("setup_rust")};
        EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
    });
    project->Add(m_project_label, wxSizerFlags(1).CenterVertical());
    page->Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        // After the sizer gave the text its new width
        CallAfter(&clAddCrateDlg::WrapProjectText);
    });
    project->Add(m_setup_button, wxSizerFlags().CenterVertical());
    page->GetSizer()->Add(project, wxSizerFlags().Expand().Border(wxTOP | wxBOTTOM, 8));

    auto* parts = new wxBoxSizer(wxHORIZONTAL);
    auto* left = new wxBoxSizer(wxVERTICAL);
    m_list = new clThemedListCtrl(page);
    m_list->AppendTextColumn(_("Name"));
    m_list->AppendTextColumn(_("Newest"));
    m_list->AppendTextColumn(_("Downloads"));
    m_list->AppendTextColumn(_("What it does"));
    m_list->SetMinSize(ScaleSize(300, 300));
    m_list_text = new wxStaticText(page, wxID_ANY, "");
    left->Add(m_list, wxSizerFlags(1).Expand());
    left->Add(m_list_text, wxSizerFlags().Expand().Border(wxTOP, 5));
    parts->Add(left, wxSizerFlags(1).Expand().Border(wxRIGHT, 10));

    m_details = new wxScrolledWindow(page, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL);
    m_details->SetScrollRate(0, Scale(10));
    m_details->SetSizer(new wxBoxSizer(wxVERTICAL));
    m_details->SetMinSize(ScaleSize(kDetailsWidth + 25, 300));
    parts->Add(m_details, wxSizerFlags().Expand());
    page->GetSizer()->Add(parts, wxSizerFlags(1).Expand());
    return page;
}

wxWindow* clAddCrateDlg::CreateInstallPage(wxWindow* parent)
{
    m_install_page = new wxPanel(parent);
    m_install_page->SetSizer(new wxBoxSizer(wxVERTICAL));
    m_install_title = new wxStaticText(m_install_page, wxID_ANY, "");
    m_install_title->SetFont(m_install_title->GetFont().Bold().Larger());
    m_install_text = new wxStaticText(m_install_page, wxID_ANY, "");
    m_log = new wxTextCtrl(
        m_install_page, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    m_log->SetFont(wxFontInfo(m_log->GetFont().GetPointSize()).Family(wxFONTFAMILY_TELETYPE));
    m_log->SetMinSize(ScaleSize(300, 100)); // the default one grows with the text
    m_progress = new wxGauge(m_install_page, wxID_ANY, 100, wxDefaultPosition, ScaleSize(200, 6));
    m_result = new wxPanel(m_install_page);
    m_result->SetSizer(new wxBoxSizer(wxVERTICAL));
    m_result_text = new wxStaticText(m_result, wxID_ANY, "X");
    m_result_text->SetFont(m_result_text->GetFont().Bold().Larger());
    m_result->GetSizer()->Add(m_result_text, wxSizerFlags().Expand().Border(wxALL, 8));
    // Both use the same space
    auto* status = new wxBoxSizer(wxVERTICAL);
    status->SetMinSize(-1, m_result->GetBestSize().y);
    status->AddStretchSpacer();
    status->Add(m_progress, wxSizerFlags().Expand());
    status->AddStretchSpacer();
    status->Add(m_result, wxSizerFlags().Expand());

    m_install_page->GetSizer()->Add(m_install_title, wxSizerFlags().Expand());
    m_install_page->GetSizer()->Add(m_install_text, wxSizerFlags().Expand().Border(wxTOP | wxBOTTOM, 8));
    m_install_page->GetSizer()->Add(status, wxSizerFlags().Expand().Border(wxBOTTOM, 8));
    m_install_page->GetSizer()->Add(m_log, wxSizerFlags(1).Expand());
    return m_install_page;
}

void clAddCrateDlg::ShowCrate(const wxString& name, Mode mode)
{
    SetState(State::kChoose, "");
    m_start_now = mode == Mode::kStart;
    m_missing = mode == Mode::kSuggestion || mode == Mode::kDetails ? wxString() : name;
    SetTitle(mode == Mode::kSuggestion ? _("Add Library (suggested by the AI)") : _("Add Library"));
    m_selected.clear();
    m_found.clear();
    m_search->ChangeValue(name);
    ReadProject();
    Search();
    UpdateList();
    UpdateDetails();
    m_search->SetFocus();
    m_search->SelectAll();
}

bool clAddCrateDlg::IsOnComputer() const
{
    const auto* version = GetVersion();
    if (!version) {
        return false;
    }
    const auto installed = clCrates::GetInstalled(clCargo::GetCargoHome());
    const auto iter = installed.find(m_selected);
    return iter != installed.end() && iter->second.contains(version->number);
}

void clAddCrateDlg::StartNow()
{
    if (!m_start_now || m_state != State::kChoose || !IsSameCrate(m_selected, ToStd(m_missing)) ||
        m_installer.IsChecking() || !GetVersion()) {
        return; // the answers are not complete
    }
    m_start_now = false;
    // A download is only started after the user saw what it is
    if (GetProblem().empty() && m_target->GetCount() == 1 && !FindInProject(m_selected) && IsOnComputer()) {
        wxCommandEvent event;
        OnMainButton(event);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The project

void clAddCrateDlg::ReadProject()
{
    const wxString file = GetActiveFile();
    wxString folder;
    if (clFileSystemWorkspace::Get().IsOpen()) {
        const wxString top = clFileSystemWorkspace::Get().GetDir();
        folder = file.empty() ? wxString() : clCargo::FindProject(file, top);
        if (folder.empty() && clCargo::IsProject(top)) {
            folder = top;
        }
    } else if (!file.empty()) {
        folder = clCargo::FindProject(file);
    }

    const wxFileName manifest{folder, clCargo::kProjectFile};
    const time_t time = folder.empty() ? 0 : FileUtils::GetFileModificationTime(manifest);
    if (folder != m_project || time != m_project_time) {
        m_project = folder;
        m_project_time = time;
        m_target->Clear();
        if (!folder.empty() && !clCargo::FindProgram().empty()) {
            m_installer.Check(folder);
        }
    }
    UpdateProjectText();
}

void clAddCrateDlg::OnChecked(clCommandEvent& event)
{
    wxUnusedVar(event);
    m_target->Clear();
    if (const auto& project = m_installer.GetProject()) {
        const std::string manifest = ToStd(m_project + "/" + clCargo::kProjectFile);
        int selection = 0;
        for (const auto& package : project->packages) {
            const int index = m_target->Append(ToWx(package.name));
            if (package.manifest == manifest) {
                selection = index;
            }
        }
        if (!m_target->IsEmpty()) {
            m_target->SetSelection(selection);
        }
    }
    if (m_state == State::kChoose) {
        UpdateProjectText();
        UpdateList();
        SelectCrate(m_selected);
        StartNow();
    }
}

void clAddCrateDlg::WrapProjectText()
{
    // The whole text is also the tip. At a large zoom it needs more than one line
    m_project_label->SetLabel(m_project_label->GetToolTipText());
    if (const int width = m_project_label->GetSize().GetWidth(); width > 0) {
        m_project_label->Wrap(width);
    }
    m_project_label->GetParent()->Layout();
}

void clAddCrateDlg::UpdateProjectText()
{
    const bool has_cargo = !clCargo::FindProgram().empty();
    wxString text;
    if (!has_cargo) {
        text = _("Rust is not installed yet. You can only look around here.");
    } else if (m_project.empty()) {
        text = _("No Rust project is open, so you can only look around here. Make one with File > New > New Project.");
    } else {
        text << _("Project: ") << m_project;
        if (m_installer.IsChecking()) {
            text << "   " << _("(reading it...)");
        }
    }
    m_project_label->SetToolTip(text);
    WrapProjectText();
    m_setup_button->Show(!has_cargo);
    m_setup_button->GetParent()->Layout();
}

const clCrates::Package* clAddCrateDlg::GetPackage() const
{
    const auto& project = m_installer.GetProject();
    const int index = m_target->GetSelection();
    return m_project.empty() || !project || index == wxNOT_FOUND || index >= static_cast<int>(project->packages.size())
               ? nullptr
               : &project->packages[index];
}

const clCrates::Dependency* clAddCrateDlg::FindInProject(const std::string& name) const
{
    const auto* package = GetPackage();
    if (!package) {
        return nullptr;
    }
    const auto iter = std::ranges::find(package->dependencies, name, &clCrates::Dependency::name);
    return iter == package->dependencies.end() ? nullptr : &*iter;
}

// ---------------------------------------------------------------------------------------------------------------------
// The list

void clAddCrateDlg::Search()
{
    m_search_timer.Stop();
    m_is_searching = true;
    m_search_error.clear();
    m_crates_io.Search(m_search->GetValue().Trim().Trim(false).Lower());
    m_list_text->SetLabel(_("Searching on crates.io..."));
}

void clAddCrateDlg::OnSearchTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    Search();
}

void clAddCrateDlg::OnSearchAnswer(clCommandEvent& event)
{
    const wxString text = m_search->GetValue().Trim().Trim(false).Lower();
    if (event.GetOldName() != text) {
        return; // the user went on typing, so there is a newer question
    }
    m_is_searching = false;
    m_found.clear();
    const auto found = event.GetInt() == 1 ? clCrates::ParseSearch(ToStd(event.GetString())) : std::nullopt;
    if (found) {
        m_found = *found;
    } else {
        m_search_error = event.GetInt() == 1 ? wxString() : event.GetString();
    }
    // Only a library with exactly this name is selected. Another one with a similar name can be a trap
    const auto same = std::ranges::find_if(
        m_found, [&](const clCrates::Crate& crate) { return IsSameCrate(crate.name, ToStd(text)); });
    const bool is_there =
        std::ranges::any_of(m_found, [this](const clCrates::Crate& crate) { return crate.name == m_selected; });
    if (same != m_found.end()) {
        m_selected = same->name;
    } else if (!is_there) {
        m_selected.clear();
    }
    UpdateList();
    const std::string selected = m_selected;
    m_selected.clear();
    SelectCrate(selected);

    if (!found) {
        m_list_text->SetLabel(_("crates.io does not answer. Is this computer online?"));
    } else if (text.empty()) {
        m_list_text->SetLabel(_("The libraries that are used most, from crates.io"));
    } else if (m_found.empty()) {
        m_list_text->SetLabel(_("Nothing found on crates.io. Try another word."));
    } else {
        m_list_text->SetLabel(_("From crates.io, the official list of Rust libraries"));
    }
    m_list_text->SetToolTip(m_search_error);
}

void clAddCrateDlg::UpdateList()
{
    wxWindowUpdateLocker locker{m_list};
    m_list->DeleteAllItems();
    for (size_t i = 0; i < m_found.size(); ++i) {
        const auto& crate = m_found[i];
        wxVector<wxVariant> row;
        row.push_back(FindInProject(crate.name) ? ToWx(crate.name) + " (" + _("added") + ")" : ToWx(crate.name));
        row.push_back(ToWx(crate.version));
        row.push_back(clCrates::FormatCount(crate.downloads));
        row.push_back(ToWx(crate.description));
        const wxDataViewItem item = m_list->AppendItem(row, i);
        if (crate.name == m_selected) {
            m_list->Select(item);
        }
    }
}

void clAddCrateDlg::SelectCrate(const std::string& name)
{
    if (name != m_selected) {
        m_selected = name;
        m_crate_error.clear();
        m_details->Scroll(0, 0);
    }
    m_use_default_features = true;
    m_features.clear();
    m_version.clear();
    if (const auto* crate = GetCrate()) {
        if (!FindInProject(name)) {
            m_version = crate->version;
        }
    } else if (!name.empty()) {
        m_crates_io.GetCrate(ToWx(name));
    }
    UpdateDetails();
}

void clAddCrateDlg::OnCrateAnswer(clCommandEvent& event)
{
    const std::string name = ToStd(event.GetOldName());
    if (event.GetInt() == 1) {
        if (auto crate = clCrates::ParseCrate(ToStd(event.GetString()))) {
            m_known[name] = std::move(*crate);
        }
    }
    if (name == m_selected && m_state == State::kChoose) {
        if (GetCrate()) {
            SelectCrate(name);
            StartNow();
        } else {
            m_crate_error = _("crates.io does not answer. Choose the library again to try once more.");
            UpdateDetails();
        }
    }
}

void clAddCrateDlg::OnSearchKey(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    const int row = m_list->GetSelectedRow();
    if (key == WXK_DOWN || key == WXK_UP) {
        // Move in the list, the text field keeps the keyboard
        const int next = row == wxNOT_FOUND ? 0 : row + (key == WXK_DOWN ? 1 : -1);
        if (next >= 0 && next < static_cast<int>(m_found.size())) {
            const wxDataViewItem item = m_list->RowToItem(next);
            m_list->Select(item);
            m_list->EnsureVisible(item);
            if (m_found[next].name != m_selected) {
                SelectCrate(m_found[next].name);
            }
        }
    } else if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
        // Enter only searches: installing something needs a click, or the keyboard on the button
        Search();
    } else {
        event.Skip();
    }
}

void clAddCrateDlg::OnSelection(wxDataViewEvent& event)
{
    event.Skip();
    const wxDataViewItem item = m_list->GetSelection();
    if (item.IsOk()) {
        const size_t index = m_list->GetItemData(item);
        if (index < m_found.size() && m_found[index].name != m_selected) {
            SelectCrate(m_found[index].name);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The details

const clCrates::Crate* clAddCrateDlg::GetCrate() const
{
    const auto iter = m_known.find(m_selected);
    return iter == m_known.end() ? nullptr : &iter->second;
}

const clCrates::Version* clAddCrateDlg::GetVersion() const
{
    const auto* crate = GetCrate();
    if (!crate) {
        return nullptr;
    }
    std::string number = m_version;
    if (number.empty()) {
        // The one of the project: Cargo.lock has the exact number
        for (const auto& locked : m_installer.GetLocked()) {
            if (locked.name == crate->name) {
                number = locked.version;
            }
        }
    }
    auto iter = std::ranges::find(crate->versions, number, &clCrates::Version::number);
    if (iter == crate->versions.end()) {
        iter = std::ranges::find(crate->versions, crate->version, &clCrates::Version::number);
    }
    return iter == crate->versions.end() ? nullptr : &*iter;
}

clCrateInstaller::Change clAddCrateDlg::GetChange() const
{
    clCrateInstaller::Change change;
    change.name = m_selected;
    // A part like "+5.4.0" is only a note of the author
    change.version = m_version.substr(0, m_version.find('+'));
    const auto* crate = GetCrate();
    change.is_exact = crate && !m_version.empty() && m_version != crate->version;
    change.features = m_features;
    change.use_default_features = m_use_default_features;
    return change;
}

void clAddCrateDlg::AddTitle(wxBoxSizer* sizer, const wxString& text)
{
    auto* control = new wxStaticText(m_details, wxID_ANY, text);
    control->SetFont(control->GetFont().Bold());
    sizer->Add(control, wxSizerFlags().Border(wxTOP, Scale(12)));
}

void clAddCrateDlg::AddText(wxBoxSizer* sizer, const wxString& text, bool is_dim)
{
    auto* control = new wxStaticText(m_details, wxID_ANY, "");
    control->SetLabelText(text);
    if (is_dim) {
        control->SetForegroundColour(clTheme::Get(clThemeColour::kDimText));
    }
    control->Wrap(Scale(kDetailsWidth));
    sizer->Add(control, wxSizerFlags().Border(wxTOP, Scale(4)));
}

void clAddCrateDlg::AddWarning(wxBoxSizer* sizer, const wxString& text)
{
    auto* control = new wxStaticText(m_details, wxID_ANY, "");
    control->SetLabelText(text);
    control->SetForegroundColour(clTheme::Get(clThemeColour::kWarning));
    control->Wrap(Scale(kDetailsWidth));
    sizer->Add(control, wxSizerFlags().Border(wxTOP, Scale(10)));
}

void clAddCrateDlg::AddLinks(wxBoxSizer* sizer, const clCrates::Crate& crate)
{
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    const auto add = [&](const wxString& title, const std::string& address) {
        if (address.empty()) {
            return;
        }
        auto* link = new wxStaticText(m_details, wxID_ANY, title);
        link->SetForegroundColour(clTheme::Get(clThemeColour::kLink));
        link->SetCursor(wxCURSOR_HAND);
        link->SetToolTip(ToWx(address));
        link->Bind(wxEVT_LEFT_UP, [link, address = ToWx(address)](wxMouseEvent&) {
            if (!clHasSelectedText(link)) {
                ::wxLaunchDefaultBrowser(address);
            }
        });
        row->Add(link, wxSizerFlags().Border(wxRIGHT, Scale(16)));
    };
    add(_("Documentation"), crate.documentation);
    add(_("Website"), crate.homepage == crate.repository ? std::string() : crate.homepage);
    add(_("Source code"), crate.repository);
    add("crates.io", "https://crates.io/crates/" + crate.name);
    sizer->Add(row, wxSizerFlags().Border(wxTOP, Scale(6)));
}

wxString clAddCrateDlg::GetProblem() const
{
    const auto* version = GetVersion();
    if (!version) {
        return " "; // the details say it already
    }
    if (clCargo::FindProgram().empty()) {
        return _("Set up Rust first, with the button above.");
    }
    if (m_project.empty()) {
        return _("Open a Rust project to add it.");
    }
    if (!version->has_library) {
        return _("This is a program, not a library. Your code cannot use it.");
    }
    if (m_installer.IsChecking()) {
        return " ";
    }
    if (!GetPackage()) {
        return _("Cargo does not understand your Cargo.toml: ") + m_installer.GetError();
    }
    return wxEmptyString;
}

void clAddCrateDlg::AddChoices(wxBoxSizer* sizer, const clCrates::Crate& crate)
{
    auto* line = new wxBoxSizer(wxHORIZONTAL);
    auto* label = new wxStaticText(m_details, wxID_ANY, _("Version:"));
    label->SetFont(label->GetFont().Bold());
    auto* versions = new wxChoice(m_details, wxID_ANY, wxDefaultPosition, ScaleSize(260, -1));
    std::vector<std::string> numbers;
    const auto add = [&](const std::string& number, const wxString& text) {
        numbers.push_back(number);
        versions->Append(text);
        if (number == m_version) {
            versions->SetSelection(static_cast<int>(numbers.size()) - 1);
        }
    };
    if (const auto* dependency = FindInProject(crate.name)) {
        add("", wxString::Format(_("Keep the one of the project (%s)"), ToWx(dependency->requirement)));
    }
    for (const auto& version : crate.versions) {
        const bool is_newest = version.number == crate.version;
        if (!version.is_yanked && (numbers.size() < kMaxVersions || is_newest)) {
            wxString text = ToWx(version.number) + "   " + ToWx(version.date);
            add(version.number, is_newest ? text + "   " + _("newest") : text);
        }
    }
    versions->Bind(wxEVT_CHOICE, [this, numbers](wxCommandEvent& event) {
        m_version = numbers[event.GetSelection()];
        m_features.clear(); // another version can have others
        CallAfter(&clAddCrateDlg::UpdateDetails);
    });
    line->Add(label, wxSizerFlags().CenterVertical().Border(wxRIGHT, Scale(8)));
    line->Add(versions);
    sizer->Add(line, wxSizerFlags().Border(wxTOP, Scale(12)));

    const auto* version = GetVersion();
    if (!version || version->GetOtherFeatures(false).empty()) {
        return;
    }
    AddTitle(sizer, _("Features"));
    AddText(sizer, _("Extra parts of the library. When you are not sure, leave them as they are."), true);
    const auto defaults = version->GetDefaultFeatures();
    if (!defaults.empty()) {
        m_default_features = new wxCheckBox(m_details, wxID_ANY, _("The usual ones: ") + Join(defaults));
        m_default_features->SetToolTip(Join(defaults));
        m_default_features->SetValue(m_use_default_features);
        m_default_features->SetMaxSize(ScaleSize(kDetailsWidth, -1));
        m_default_features->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& event) {
            m_use_default_features = event.IsChecked();
            FillFeatures();
            UpdateNewLine();
        });
        sizer->Add(m_default_features, wxSizerFlags().Border(wxTOP, Scale(6)));
    }
    m_feature_list = new wxCheckListBox(m_details, wxID_ANY, wxDefaultPosition, ScaleSize(kDetailsWidth, 130));
    m_feature_list->Bind(wxEVT_CHECKLISTBOX, [this](wxCommandEvent&) {
        ReadFeatures();
        UpdateNewLine();
    });
    FillFeatures();
    sizer->Add(m_feature_list, wxSizerFlags().Border(wxTOP, Scale(6)));
}

void clAddCrateDlg::FillFeatures()
{
    const auto* version = GetVersion();
    if (!m_feature_list || !version) {
        return;
    }
    m_feature_list->Clear();
    for (const auto& name : version->GetOtherFeatures(m_use_default_features)) {
        const int index = m_feature_list->Append(ToWx(name));
        m_feature_list->Check(index, std::ranges::find(m_features, name) != m_features.end());
    }
    m_feature_list->Show(!m_feature_list->IsEmpty());
    ReadFeatures();
    clMakeTextSelectable(m_details);
    m_details->FitInside();
}

void clAddCrateDlg::ReadFeatures()
{
    m_features.clear();
    for (unsigned int i = 0; i < m_feature_list->GetCount(); ++i) {
        if (m_feature_list->IsChecked(i)) {
            m_features.push_back(ToStd(m_feature_list->GetString(i)));
        }
    }
}

void clAddCrateDlg::UpdateNewLine()
{
    if (!m_new_line) {
        return;
    }
    const auto change = GetChange();
    wxString text = ToWx(change.name) + " = ";
    std::string number = (change.is_exact ? "=" : "") + change.version;
    if (const auto* dependency = FindInProject(change.name); dependency && number.empty()) {
        number = dependency->requirement;
        if (number.starts_with('^')) {
            number.erase(0, 1); // the usual meaning, and nobody writes it
        }
    }
    if (change.features.empty() && change.use_default_features) {
        text << "\"" << ToWx(number) << "\"";
    } else {
        text << "{ version = \"" << ToWx(number) << "\"";
        if (!change.use_default_features) {
            text << ", default-features = false";
        }
        if (!change.features.empty()) {
            text << ", features = [";
            for (size_t i = 0; i < change.features.size(); ++i) {
                text << (i == 0 ? "\"" : ", \"") << ToWx(change.features[i]) << "\"";
            }
            text << "]";
        }
        text << " }";
    }
    m_new_line->SetLabelText(text);
    // wxWidgets 3.3.2 does nothing for a width that it had before, also when the text is new
    m_new_line->Wrap(-1);
    m_new_line->Wrap(Scale(kDetailsWidth));
    if (text != m_size_line) {
        // Ask when the user stops clicking
        m_size_line = text;
        m_installer.StopMeasuring();
        const bool can_ask = !m_installer.IsChecking() && !clCargo::FindProgram().empty();
        m_size = can_ask ? Size::kAsking : Size::kUnknown;
        if (can_ask) {
            m_size_timer.StartOnce(kSizeDelay);
        }
        UpdateSize();
    }
    clMakeTextSelectable(m_details);
    m_details->FitInside();
    m_details->Layout();
}

void clAddCrateDlg::OnSizeTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_new_line && m_state == State::kChoose) {
        m_installer.Measure(GetChange());
    }
}

void clAddCrateDlg::OnMeasured(clCommandEvent& event)
{
    m_size = event.GetInt() == 1 ? Size::kKnown : Size::kUnknown;
    UpdateSize();
}

void clAddCrateDlg::UpdateSize()
{
    const auto* version = GetVersion();
    if (!m_size_text || !m_tag || !version) {
        return;
    }
    const auto format = [](long long bytes) {
        return bytes < 100 * 1000 ? wxString::Format(_("%lld KB"), std::max(bytes / 1000, 1LL))
                                  : wxString::Format(_("%.1f MB"), bytes / 1e6);
    };
    m_tag->Clear(true);
    wxString text;
    if (m_size == Size::kKnown && m_installer.GetSize() == 0) {
        text = _("Nothing. It is on this computer already.");
    } else {
        text = m_size == Size::kKnown
                   ? wxString::Format(_("%s, with the other libraries that it needs."), format(m_installer.GetSize()))
                   : wxString::Format(_("%s, and the other libraries that it needs."), format(version->size));
        text << " " << _("They go into the hidden folder .cargo in your home folder: one copy for all your projects.");
    }
    if (m_size != Size::kAsking) {
        // The size of the library alone says little: often the others are much bigger
        const long long bytes = m_size == Size::kKnown ? m_installer.GetSize() : version->size;
        m_tag->Add(clSizeTag::Create(m_details, bytes / 1e6, m_size == Size::kUnknown),
                   wxSizerFlags().Border(wxTOP, Scale(6)));
    }
    m_size_text->SetLabelText(text);
    m_size_text->Wrap(-1);
    m_size_text->Wrap(Scale(kDetailsWidth));
    clMakeTextSelectable(m_details);
    m_details->FitInside();
    m_details->Layout();
}

void clAddCrateDlg::UpdateDetails()
{
    wxWindowUpdateLocker locker{m_details};
    auto* sizer = static_cast<wxBoxSizer*>(m_details->GetSizer());
    sizer->Clear(true);
    m_new_line = nullptr;
    m_tag = nullptr;
    m_size_text = nullptr;
    m_default_features = nullptr;
    m_feature_list = nullptr;

    const auto short_one = std::ranges::find(m_found, m_selected, &clCrates::Crate::name);
    const auto* crate = GetCrate() ? GetCrate() : (short_one == m_found.end() ? nullptr : &*short_one);
    if (!crate) {
        wxString text = _("Choose a library on the left. Nothing is downloaded before you press the button.");
        if (!m_missing.empty() && !m_is_searching) {
            text = wxString::Format(_("There is no library with exactly the name \"%s\". Is it a typing mistake, or a "
                                      "part of your own project?"),
                                    m_missing);
        }
        AddText(sizer, text, true);
    } else {
        auto* name = new wxStaticText(m_details, wxID_ANY, "");
        name->SetLabelText(ToWx(crate->name));
        name->SetFont(name->GetFont().Bold().Larger());
        sizer->Add(name);
        m_tag = new wxBoxSizer(wxVERTICAL);
        sizer->Add(m_tag);
        AddText(sizer, ToWx(crate->description));
        AddLinks(sizer, *crate);

        const auto* version = GetVersion();
        if (!version) {
            AddText(sizer, m_crate_error.empty() ? _("Loading...") : m_crate_error, true);
        } else {
            wxString facts;
            facts << _("Downloads: ") << clCrates::FormatCount(crate->downloads);
            if (!version->license.empty()) {
                facts << "\n" << _("Licence: ") << ToWx(version->license);
            }
            const std::string& rust = m_installer.GetRustVersion();
            if (!version->rust.empty()) {
                facts << "\n" << wxString::Format(_("Needs Rust %s or newer"), ToWx(version->rust));
                if (!rust.empty()) {
                    facts << " " << wxString::Format(_("(you have %s)"), ToWx(rust));
                }
            }
            AddText(sizer, facts);
            if (const wxString problem = GetProblem(); !problem.Strip(wxString::both).empty()) {
                AddWarning(sizer, problem);
            }
            if (!rust.empty() && !version->rust.empty() && clCrates::CompareVersions(rust, version->rust) < 0) {
                AddWarning(sizer,
                           _("Your Rust is too old for this version. Choose an older version below, or update Rust: "
                             "run \"rustup update\" in a terminal."));
            }
            if (crate->downloads < kFewDownloads) {
                AddWarning(sizer, _("Only few people use this library. Check that the name is really the right one."));
            }
            if (FindInProject(crate->name)) {
                AddWarning(sizer, _("It is in your project already. You can add features or choose another version."));
            }
            AddChoices(sizer, *crate);
            AddTitle(sizer, _("New line in Cargo.toml"));
            m_new_line = new wxStaticText(m_details, wxID_ANY, "");
            m_new_line->SetFont(wxFontInfo(m_new_line->GetFont().GetPointSize()).Family(wxFONTFAMILY_TELETYPE));
            sizer->Add(m_new_line, wxSizerFlags().Border(wxTOP, Scale(4)));
            AddTitle(sizer, _("What is downloaded"));
            m_size_text = new wxStaticText(m_details, wxID_ANY, "");
            m_size_text->SetForegroundColour(clTheme::Get(clThemeColour::kDimText));
            sizer->Add(m_size_text, wxSizerFlags().Border(wxTOP, Scale(4)));
            m_size_line.clear();
            UpdateNewLine();
        }
    }
    clMakeTextSelectable(m_details);
    m_details->FitInside();
    m_details->Layout();
    UpdateButtons();
}

void clAddCrateDlg::UpdateButtons()
{
    const bool is_choose = m_state == State::kChoose;
    const bool is_running = m_state == State::kDownload || m_state == State::kSystemPackages || m_state == State::kAdd;
    m_target_label->Show(is_choose && m_target->GetCount() > 1);
    m_target->Show(is_choose && m_target->GetCount() > 1);
    // Changing Cargo.toml takes a second, and must not end in the middle
    m_back->Show(!is_choose && m_state != State::kAdd);
    m_back->SetLabel(is_running ? _("Stop") : (m_state == State::kDone ? _("Add Another") : _("Back")));
    m_close->SetLabel(is_running ? _("Hide") : _("Close"));
    const bool is_there = IsOnComputer();
    m_main->SetLabel(FindInProject(m_selected) ? (is_there ? _("Change") : _("Download and Change"))
                                               : (is_there ? _("Add") : _("Download and Add")));
    m_main->Show(is_choose);
    m_main->Enable(is_choose && GetProblem().empty());
    Layout();
}

// ---------------------------------------------------------------------------------------------------------------------
// Install

void clAddCrateDlg::OnMainButton(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (m_state != State::kChoose || !GetProblem().empty()) {
        return;
    }
    // Cargo changes the file on the disk
    if (IEditor* editor = clGetManager()->FindEditor(ToWx(GetPackage()->manifest));
        editor && editor->IsEditorModified() && !editor->Save()) {
        return;
    }
    Start();
}

void clAddCrateDlg::Start()
{
    m_job = GetChange();
    m_job_manifest = ToWx(GetPackage()->manifest);
    m_is_stopped = false;
    m_log->Clear();
    m_install_title->SetLabel(wxString::Format(_("Adding %s"), ToWx(m_job.name)));
    SetState(State::kDownload, _("Cargo downloads what is missing. You can go on with your work in the meantime."));
    m_installer.Download(&m_job);
}

void clAddCrateDlg::OnOutput(clCommandEvent& event)
{
    m_log->AppendText(event.GetString());
    m_progress->Pulse();
}

void clAddCrateDlg::OnDone(clCommandEvent& event)
{
    const bool is_ok = event.GetInt() == 1 && !m_is_stopped;
    if (is_ok && m_state == State::kDownload) {
        CheckSystemPackages();
        return;
    }

    wxString message;
    const wxString name = ToWx(m_job.name);
    if (is_ok) {
        wxString code_name = name;
        code_name.Replace("-", "_");
        m_install_title->SetLabel(name);
        message << wxString::Format(_("%s is in your project now."), name) << " ";
        message << (m_missing.empty() ? wxString::Format(_("Use it in your code with: use %s::..."), code_name)
                                      : _("The line in your code works in a moment."));
        message << "\n" << _("It is built together with your program, so the next build takes a little longer.");
    } else {
        message << (m_is_stopped ? _("Stopped.")
                                 : wxString::Format(_("%s could not be added. The reason is in the text below."), name))
                << " " << _("Your project was not changed.");
    }
    SetState(is_ok ? State::kDone : State::kFailed, message);
    // Take the new text now. It also keeps what the user typed in the meantime and did not save
    if (is_ok) {
        clMainFrame::Get()->GetMainBook()->ReloadExternallyModified();
    }
    if (is_ok) {
        clCargoProject::Get().Update();
    }
    if (!IsShown()) {
        clGetManager()->DisplayMessage(message, is_ok ? wxICON_INFORMATION : wxICON_WARNING);
        if (is_ok) {
            Destroy();
        }
    }
}

void clAddCrateDlg::CheckSystemPackages()
{
    wxString table;
    FileUtils::ReadFileContent(wxFileName(clCrateInstaller::GetFolder(), "system-packages.json"), table);
    m_job_system = clCrates::GetSystemPackages(m_installer.GetDownloaded(), ToStd(table), GetSystem());
    if (m_job_system.empty() || GetSystem().empty()) {
        AddToProject(); // for another system, nobody knows the names. The build then tells what is missing
    } else {
        m_system.CheckSystemPackages(m_job_system, true);
    }
}

void clAddCrateDlg::OnSystemChecked(clCommandEvent& event)
{
    wxUnusedVar(event);
    const auto& system = m_system.GetSystemPackages();
    if (m_state != State::kDownload && m_state != State::kSystemPackages) {
        return;
    }
    if (system.missing.empty() || !system.error.empty()) {
        AddToProject();
        return;
    }
    if (m_state == State::kSystemPackages) {
        return; // the user is still busy in the terminal
    }
    std::vector<std::string> missing;
    for (const auto& name : system.missing) {
        missing.push_back(name.ToStdString());
    }
    m_terminal = clGetManager()->GetTerminalManager()->NewTerminalHost(
        m_install_page, clLibraryInstaller::GetSystemInstallCommand(missing), wxEmptyString);
    if (!m_terminal) {
        SetState(State::kFailed, _("The terminal could not be opened. Your project was not changed."));
        return;
    }
    m_terminal->SetMinSize(ScaleSize(300, 100)); // or else it takes the room of the text
    m_install_page->GetSizer()->Add(m_terminal, wxSizerFlags(1).Expand());
    m_log->Hide();
    SetState(
        State::kSystemPackages,
        clSystemPackages::GetManager() == clSystemPackages::Manager::kMsys2
            ? _("It also needs some packages from MSYS2. The command is ready in the terminal below: press Enter "
                "there. CodeLite goes on by itself.")
            : _("It also needs some packages of your system. The command is ready in the terminal below: press Enter "
                "there, type your password, and press Enter once more if it asks. CodeLite goes on by itself."));
    m_system_timer.Start(kSystemCheckInterval);
    m_terminal->CallAfter(&TerminalHost::SetFocus);
}

void clAddCrateDlg::OnSystemTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_state == State::kSystemPackages) {
        m_system.CheckSystemPackages(m_job_system, true);
    }
}

void clAddCrateDlg::AddToProject()
{
    m_system_timer.Stop();
    CloseTerminal();
    SetState(State::kAdd, _("Cargo writes the library into your project."));
    m_installer.Add(m_job_manifest, m_job);
}

void clAddCrateDlg::UpdateResult()
{
    const bool is_ok = m_state == State::kDone;
    m_progress->Show(m_state == State::kDownload || m_state == State::kAdd);
    m_result->Show(is_ok || m_state == State::kFailed);
    if (!m_result->IsShown()) {
        return;
    }
    const wxColour background = clTheme::Get(is_ok ? clThemeColour::kSuccess : clThemeColour::kError);
    m_result->SetBackgroundColour(background);
    m_result_text->SetForegroundColour(DrawingUtils::IsDark(background) ? *wxWHITE : *wxBLACK);
    const wxString name = ToWx(m_job.name);
    wxString text;
    if (is_ok) {
        text << wxString::FromUTF8("\u2714  ") << wxString::Format(_("Installed: %s"), name);
    } else if (m_is_stopped) {
        text << wxString::FromUTF8("\u2716  ") << wxString::Format(_("Stopped: %s is not installed"), name);
    } else {
        text << wxString::FromUTF8("\u2716  ") << wxString::Format(_("Failed: %s is not installed"), name);
    }
    m_result_text->SetLabelText(text);
    m_result->Refresh();
}

void clAddCrateDlg::SetState(State state, const wxString& message)
{
    m_state = state;
    m_book->ChangeSelection(state == State::kChoose ? 0 : 1);
    m_install_text->SetLabel(message);
    m_install_text->Wrap(-1);
    m_install_text->Wrap(std::max(m_install_page->GetClientSize().GetWidth(), Scale(500)));
    UpdateResult();
    m_install_page->Layout();
    UpdateButtons();
    clCommandEvent event{wxEVT_LIBRARIES_CHANGED};
    EventNotifier::Get()->AddPendingEvent(event);
}

void clAddCrateDlg::CloseTerminal()
{
    if (m_terminal) {
        m_terminal->Destroy();
        m_terminal = nullptr;
    }
    m_log->Show();
    m_install_page->Layout();
}

void clAddCrateDlg::OnBack(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (m_state == State::kDownload) {
        m_is_stopped = true;
        if (m_installer.IsRunning()) {
            m_installer.Stop(); // the end of the process brings the rest, see OnDone()
        } else {
            SetState(State::kFailed, _("Stopped. Your project was not changed."));
        }
        return;
    }
    if (m_state == State::kSystemPackages) {
        m_system_timer.Stop();
        CloseTerminal();
    }
    const bool is_done = m_state == State::kDone;
    SetState(State::kChoose, "");
    if (is_done) {
        m_missing.clear();
        m_search->ChangeValue("");
        m_selected.clear();
        Search();
    }
    ReadProject();
    UpdateList();
    UpdateDetails();
    m_search->SetFocus();
}

void clAddCrateDlg::OnClose(wxCloseEvent& event)
{
    wxUnusedVar(event);
    if (m_state == State::kDownload || m_state == State::kSystemPackages || m_state == State::kAdd) {
        // It goes on. The menu entry shows the window again
        Hide();
        return;
    }
    Destroy();
}

void clAddCrateDlg::OnActivate(wxActivateEvent& event)
{
    event.Skip();
    if (event.GetActive() && m_state == State::kChoose) {
        // The user was in the editor or in another project
        ReadProject();
    }
}

void clAddCrateDlg::OnCargoReady(clCommandEvent& event)
{
    event.Skip();
    if (m_state == State::kChoose) {
        m_project.clear();
        ReadProject();
        UpdateDetails();
    }
}

void clAddCrateDlg::OnThemeChanged(wxCommandEvent& event)
{
    event.Skip();
    CallAfter(m_state == State::kChoose ? &clAddCrateDlg::UpdateDetails : &clAddCrateDlg::UpdateResult);
}
