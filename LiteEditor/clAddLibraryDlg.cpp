#include "clAddLibraryDlg.hpp"

#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "Platform/Platform.hpp"
#include "Theme/clTheme.hpp"
#include "Xmake/clLibraryState.hpp"
#include "Xmake/clXmake.hpp"
#include "Xmake/clXmakeProject.hpp"
#include "clProjectLibraries.hpp"
#include "clSelectableText.hpp"
#include "clSizeTag.hpp"
#include "clSystemPackages.hpp"
#include "clThemedListCtrl.h"
#include "cl_standard_paths.h"
#include "drawingutils.h"
#include "event_notifier.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "terminal_view.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/display.h>
#include <wx/filename.h>
#include <wx/gauge.h>
#include <wx/msgdlg.h>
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
constexpr int kSearchDelay = 150;
constexpr int kSystemCheckInterval = 2000;
constexpr int kPulseInterval = 200;
/// More rows make typing slow, and nobody reads them
constexpr size_t kMaxRows = 400;
/// The width of the texts on the right side
constexpr int kDetailsWidth = 430;

wxWeakRef<clAddLibraryDlg> the_dialog;

/// The zoom of CodeLite and the text size of the desktop: the texts need the room
int Scale(int pixels)
{
    static constexpr int kNormalTextHeight = 17;
    const wxWindow* frame = EventNotifier::Get()->TopFrame();
    return std::max(clTheme::Scale(pixels), pixels * frame->GetCharHeight() / kNormalTextHeight);
}

wxSize ScaleSize(int width, int height) { return {Scale(width), height == wxDefaultCoord ? height : Scale(height)}; }

wxString ToWx(const std::string& text) { return wxString::FromUTF8(text); }

wxString FormatSize(double mb)
{
    if (mb < 0) {
        return _("size not known");
    }
    if (mb > 0 && mb < 0.1) {
        return _("under 0.1 MB");
    }
    return mb < 10 ? wxString::Format("%.1f MB", mb) : wxString::Format("%.0f MB", mb);
}

wxString Join(const std::vector<std::string>& items)
{
    wxString text;
    for (const auto& item : items) {
        text << (text.empty() ? "" : ", ") << ToWx(item);
    }
    return text;
}

wxStaticText* NewLink(wxWindow* parent, const wxString& address)
{
    auto* link = new wxStaticText(parent, wxID_ANY, address);
    link->SetForegroundColour(clTheme::Get(clThemeColour::kLink));
    link->SetCursor(wxCURSOR_HAND);
    link->SetToolTip(_("Open in the browser"));
    link->Bind(wxEVT_LEFT_UP, [link, address](wxMouseEvent&) {
        if (!clHasSelectedText(link)) {
            ::wxLaunchDefaultBrowser(address);
        }
    });
    return link;
}
} // namespace

void clAddLibraryDlg::Open(wxWindow* parent, const wxString& header, const wxString& library, Mode mode)
{
    if (!the_dialog) {
        the_dialog = new clAddLibraryDlg(parent);
    }
    // While a library is installed, the window shows that
    if (the_dialog->m_state == State::kChoose || the_dialog->m_state == State::kDone) {
        the_dialog->ShowHeader(header, library, mode);
    }
    the_dialog->Show();
    the_dialog->Raise();
}

bool clAddLibraryDlg::IsBusy()
{
    return the_dialog && (the_dialog->m_state == State::kSystemPackages || the_dialog->m_state == State::kInstalling);
}

clAddLibraryDlg::clAddLibraryDlg(wxWindow* parent)
    : wxDialog(parent,
               wxID_ANY,
               _("Add Library"),
               wxDefaultPosition,
               wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_installer(this)
    , m_search_timer(this)
    , m_system_timer(this)
    , m_install_timer(this)
{
    SetName("AddLibraryDlg");
    const auto to_path = [](const wxString& path) { return std::filesystem::path(path.ToStdString(wxConvUTF8)); };
    m_catalog_error = ToWx(m_catalog.Load(to_path(clLibraryInstaller::GetFolder()),
                                          to_path(clStandardPaths::Get().GetUserDataDir() + "/cpp-libraries.json")));
    m_catalog.UseSystem(to_path(clLibraryInstaller::GetFolder()), clSystemPackages::GetFamily().ToStdString());

    SetSizer(new wxBoxSizer(wxVERTICAL));
    m_book = new wxSimplebook(this);
    m_book->AddPage(CreateChoosePage(m_book), "");
    m_book->AddPage(CreateInstallPage(m_book), "");
    GetSizer()->Add(m_book, wxSizerFlags(1).Expand().Border(wxALL, 10));

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    m_target_label = new wxStaticText(this, wxID_ANY, _("Add to:"));
    m_target = new wxChoice(this, wxID_ANY);
    m_target->SetToolTip(_("The program or library of your project that uses the new library"));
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
        UpdateDetails();
    });
    m_search->Bind(wxEVT_TEXT, &clAddLibraryDlg::OnSearch, this);
    m_search->Bind(wxEVT_CHAR_HOOK, &clAddLibraryDlg::OnSearchKey, this);
    m_list->Bind(wxEVT_DATAVIEW_SELECTION_CHANGED, &clAddLibraryDlg::OnSelection, this);
    m_main->Bind(wxEVT_BUTTON, &clAddLibraryDlg::OnMainButton, this);
    m_back->Bind(wxEVT_BUTTON, &clAddLibraryDlg::OnBack, this);
    m_close->Bind(wxEVT_BUTTON, &clAddLibraryDlg::OnCloseButton, this);
    Bind(wxEVT_CLOSE_WINDOW, &clAddLibraryDlg::OnClose, this);
    Bind(wxEVT_ACTIVATE, &clAddLibraryDlg::OnActivate, this);
    Bind(wxEVT_TIMER, &clAddLibraryDlg::OnSearchTimer, this, m_search_timer.GetId());
    Bind(wxEVT_TIMER, &clAddLibraryDlg::OnSystemTimer, this, m_system_timer.GetId());
    Bind(wxEVT_TIMER, &clAddLibraryDlg::OnInstallTimer, this, m_install_timer.GetId());
    Bind(wxEVT_LIBRARY_SYSTEM_CHECKED, &clAddLibraryDlg::OnSystemChecked, this);
    Bind(wxEVT_LIBRARY_INSTALL_STEP, &clAddLibraryDlg::OnStep, this);
    Bind(wxEVT_LIBRARY_INSTALL_OUTPUT, &clAddLibraryDlg::OnOutput, this);
    Bind(wxEVT_LIBRARY_INSTALL_DONE, &clAddLibraryDlg::OnDone, this);
    EventNotifier::Get()->Bind(wxEVT_XMAKE_SETUP_DONE, &clAddLibraryDlg::OnXmakeReady, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &clAddLibraryDlg::OnThemeChanged, this);

    wxSize size{Scale(960), Scale(620)};
    size.DecTo(wxDisplay{parent}.GetClientArea().GetSize() * 0.95);
    SetSize(size);
    clMakeTextSelectable(this);
    CentreOnParent();
}

clAddLibraryDlg::~clAddLibraryDlg()
{
    EventNotifier::Get()->Unbind(wxEVT_XMAKE_SETUP_DONE, &clAddLibraryDlg::OnXmakeReady, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &clAddLibraryDlg::OnThemeChanged, this);
}

wxWindow* clAddLibraryDlg::CreateChoosePage(wxWindow* parent)
{
    auto* page = new wxPanel(parent);
    page->SetSizer(new wxBoxSizer(wxVERTICAL));

    m_search = new wxSearchCtrl(page, wxID_ANY);
    m_search->SetHint(_("Search by name, by header or by what it does, for example json"));
    m_search->ShowCancelButton(true);
    page->GetSizer()->Add(m_search, wxSizerFlags().Expand());

    auto* project = new wxBoxSizer(wxHORIZONTAL);
    m_project_label = new wxStaticText(page, wxID_ANY, "");
    m_setup_button = new wxButton(page, wxID_ANY, _("Set Up Xmake..."));
    m_setup_button->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        wxCommandEvent event{wxEVT_MENU, m_project.empty() ? XRCID("new_cpp_project") : XRCID("setup_xmake")};
        EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
    });
    project->Add(m_project_label, wxSizerFlags(1).CenterVertical());
    page->Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        // After the sizer gave the text its new width
        CallAfter(&clAddLibraryDlg::WrapProjectText);
    });
    project->Add(m_setup_button, wxSizerFlags().CenterVertical());
    page->GetSizer()->Add(project, wxSizerFlags().Expand().Border(wxTOP | wxBOTTOM, 8));

    auto* parts = new wxBoxSizer(wxHORIZONTAL);
    m_list = new clThemedListCtrl(page);
    m_list->AppendTextColumn(_("Name"));
    m_list->AppendTextColumn(_("What it does"));
    // A short list cuts the titles of the columns, and the texts say enough
    m_list->SetShowHeader(false);
    m_list->SetMinSize(ScaleSize(300, 300));
    parts->Add(m_list, wxSizerFlags(1).Expand().Border(wxRIGHT, 10));

    m_details = new wxScrolledWindow(page, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL);
    m_details->SetScrollRate(0, Scale(10));
    m_details->SetSizer(new wxBoxSizer(wxVERTICAL));
    m_details->SetMinSize(ScaleSize(kDetailsWidth + 25, 300));
    parts->Add(m_details, wxSizerFlags().Expand());
    page->GetSizer()->Add(parts, wxSizerFlags(1).Expand());
    return page;
}

wxWindow* clAddLibraryDlg::CreateInstallPage(wxWindow* parent)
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
    m_install_page->GetSizer()->Add(m_install_title, wxSizerFlags().Expand());
    m_install_page->GetSizer()->Add(m_install_text, wxSizerFlags().Expand().Border(wxTOP | wxBOTTOM, 8));
    m_progress = new wxGauge(m_install_page, wxID_ANY, 100, wxDefaultPosition, ScaleSize(200, 6));
    m_result = new wxPanel(m_install_page);
    m_result->SetSizer(new wxBoxSizer(wxVERTICAL));
    m_result_text = new wxStaticText(m_result, wxID_ANY, "");
    m_result_text->SetFont(m_result_text->GetFont().Bold().Larger());
    m_result->GetSizer()->Add(m_result_text, wxSizerFlags().Expand().Border(wxALL, 8));
    // Both use the same space: otherwise the window grows a little with each installed library
    auto* status = new wxBoxSizer(wxVERTICAL);
    m_result_text->SetLabelText("X");
    status->SetMinSize(-1, m_result->GetBestSize().y);
    status->AddStretchSpacer();
    status->Add(m_progress, wxSizerFlags().Expand());
    status->AddStretchSpacer();
    status->Add(m_result, wxSizerFlags().Expand());
    m_install_page->GetSizer()->Add(status, wxSizerFlags().Expand().Border(wxBOTTOM, 8));
    m_install_page->GetSizer()->Add(m_log, wxSizerFlags(1).Expand());
    return m_install_page;
}

void clAddLibraryDlg::ShowHeader(const wxString& header, const wxString& name, Mode mode)
{
    m_start_now = false;
    SetState(State::kChoose, "");
    m_header = header;
    // UpdateList() keeps the library that is selected
    const auto& libraries = m_catalog.GetLibraries();
    const auto library = std::ranges::find(libraries, name.ToStdString(wxConvUTF8), &clCppLibrary::name);
    m_library = library == libraries.end() ? nullptr : &*library;
    SetTitle(m_library && mode == Mode::kSuggestion ? _("Add Library (suggested by the AI)") : _("Add Library"));
    m_parts = m_library ? m_library->GetFirstParts(header.ToStdString(wxConvUTF8)) : std::vector<size_t>{};
    m_version.clear();
    m_linking = clXmakeFile::Linking::kDefault;
    m_is_own_copy = false;
    m_search->ChangeValue(m_library ? name : header);
    ReadProject();
    UpdateList();
    m_search->SetFocus();
    m_search->SelectAll();
    m_start_now = mode == Mode::kStart && m_library;
    StartNow();
}

void clAddLibraryDlg::StartNow()
{
    if (!m_start_now || m_state != State::kChoose || !m_is_checked) {
        return; // OnSystemChecked() tries it again
    }
    m_start_now = false;
    // Packages of the system need the password of the user, and several targets are a choice
    const bool has_system_packages = NeedsSystemCheck() && !m_installer.GetSystemPackages().missing.empty();
    if (GetProblem().empty() && !has_system_packages && m_target->GetCount() == 1) {
        Start();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The project

void clAddLibraryDlg::ReadProject()
{
    const wxString old_target = GetTarget();
    m_project.clear();
    m_project_text.clear();
    m_xmake = clXmake::FindProgram();

    IEditor* editor = clGetManager()->GetActiveEditor();
    const wxString file = editor && !editor->IsRemoteFile() ? editor->GetFileName().GetFullPath() : wxString();
    if (clFileSystemWorkspace::Get().IsOpen()) {
        const wxString top = clFileSystemWorkspace::Get().GetDir();
        if (!file.empty()) {
            m_project = clXmake::FindProject(file, top);
        }
        if (m_project.empty() && clXmake::IsProject(top)) {
            m_project = top;
        }
    } else if (!file.empty()) {
        m_project = clXmake::FindProject(file);
    }

    m_target->Clear();
    if (!m_project.empty()) {
        m_project_text = ReadProjectFile().value_or("");
        for (const auto& target : clXmakeFile{m_project_text}.GetTargets()) {
            m_target->Append(ToWx(target));
        }
        const int old = old_target.empty() ? wxNOT_FOUND : m_target->FindString(old_target, true);
        m_target->SetSelection(old != wxNOT_FOUND ? old : (m_target->IsEmpty() ? wxNOT_FOUND : 0));
    }
    UpdateProjectText();
}

void clAddLibraryDlg::WrapProjectText()
{
    // The whole text is also the tip. At a large zoom it needs more than one line
    m_project_label->SetLabel(m_project_label->GetToolTipText());
    if (const int width = m_project_label->GetSize().GetWidth(); width > 0) {
        m_project_label->Wrap(width);
    }
    m_project_label->GetParent()->Layout();
}

void clAddLibraryDlg::UpdateProjectText()
{
    wxString text;
    if (!m_catalog_error.empty()) {
        text << _("There is a mistake in the list of libraries: ") << m_catalog_error;
    } else if (m_project.empty()) {
        text = _("No Xmake project is open, so you can only look around here. A project is a folder with a file "
                 "xmake.lua.");
    } else if (m_xmake.empty()) {
        text = _("Xmake is not installed yet. It downloads and builds the libraries.");
    } else {
        text << _("Project: ") << m_project;
    }
    m_project_label->SetToolTip(text);
    WrapProjectText();
    m_setup_button->SetLabel(m_project.empty() ? _("New C++ Project...") : _("Set Up Xmake..."));
    m_setup_button->Show(m_project.empty() || m_xmake.empty());
    m_setup_button->GetParent()->Layout();
}

wxString clAddLibraryDlg::GetTarget() const { return m_target->GetStringSelection(); }

std::optional<std::string> clAddLibraryDlg::ReadProjectFile() const
{
    const wxString path = m_project + "/" + clXmake::kProjectFile;
    if (IEditor* editor = clGetManager()->FindEditor(path)) {
        return editor->GetEditorText().ToStdString(wxConvUTF8);
    }
    std::ifstream file{path.ToStdString(wxConvUTF8), std::ios::binary};
    if (!file) {
        return std::nullopt;
    }
    return std::string{std::istreambuf_iterator<char>{file}, {}};
}

bool clAddLibraryDlg::WriteProjectFile(const std::string& text)
{
    const wxString path = m_project + "/" + clXmake::kProjectFile;
    if (IEditor* editor = clGetManager()->FindEditor(path)) {
        editor->SetEditorText(ToWx(text));
        return editor->Save();
    }
    std::ofstream file{path.ToStdString(wxConvUTF8), std::ios::binary | std::ios::trunc};
    file << text;
    file.close();
    return !file.fail();
}

// ---------------------------------------------------------------------------------------------------------------------
// The list

wxString clAddLibraryDlg::GetStatus(const clCppLibrary& library) const
{
    if (library.install == clCppLibrary::Install::kNone) {
        return _("built in");
    }
    if (library.install == clCppLibrary::Install::kByHand) {
        return library.only_for == "windows" ? _("Windows only") : _("by hand");
    }
    const std::string target = GetTarget().ToStdString(wxConvUTF8);
    return !target.empty() && clXmakeFile{m_project_text}.HasLibrary(target, library) ? _("added") : wxString();
}

void clAddLibraryDlg::UpdateList()
{
    const std::string text = m_search->GetValue().Trim().Trim(false).ToStdString(wxConvUTF8);
    // The libraries with exactly this header first
    std::vector<const clCppLibrary*> libraries;
    if (text.find_first_of("/.") != std::string::npos) {
        libraries = m_catalog.FindByHeader(text);
    }
    for (const auto* library : m_catalog.Search(text)) {
        if (std::ranges::find(libraries, library) == libraries.end()) {
            libraries.push_back(library);
        }
    }

    wxWindowUpdateLocker locker{m_list};
    const clCppLibrary* old = m_library;
    m_list->DeleteAllItems();
    // The packages of the project, one time and not for each row
    const std::string target = GetTarget().ToStdString(wxConvUTF8);
    const clXmakeFile file{m_project_text};
    for (size_t i = 0; i < std::min(libraries.size(), kMaxRows); ++i) {
        const clCppLibrary& library = *libraries[i];
        wxString status;
        if (library.install != clCppLibrary::Install::kAuto) {
            status = GetStatus(library);
        } else if (!target.empty() && file.HasLibrary(target, library)) {
            status = _("added");
        }
        wxVector<wxVariant> row;
        row.push_back(status.empty() ? ToWx(library.name) : ToWx(library.name) + " (" + status + ")");
        row.push_back(ToWx(library.description));
        const wxDataViewItem item = m_list->AppendItem(row, reinterpret_cast<wxUIntPtr>(&library));
        if (library.install != clCppLibrary::Install::kAuto) {
            m_list->SetItemTextColour(item, clTheme::Get(clThemeColour::kDimText), 0);
            m_list->SetItemTextColour(item, clTheme::Get(clThemeColour::kDimText), 1);
        }
    }

    const auto end = libraries.begin() + std::min(libraries.size(), kMaxRows);
    const auto iter = std::find(libraries.begin(), end, old);
    if (iter != end) {
        m_list->Select(m_list->RowToItem(iter - libraries.begin()));
        SelectLibrary(old);
    } else if (!text.empty() && !libraries.empty()) {
        m_list->Select(m_list->RowToItem(0));
        SelectLibrary(libraries[0]);
    } else {
        SelectLibrary(nullptr);
    }
}

void clAddLibraryDlg::SelectLibrary(const clCppLibrary* library)
{
    if (library != m_library) {
        m_start_now = false; // the user chooses
        m_library = library;
        m_version.clear();
        m_linking = clXmakeFile::Linking::kDefault;
        m_is_own_copy = false;
        const std::string header = m_search->GetValue().Trim().Trim(false).ToStdString(wxConvUTF8);
        m_parts = library ? library->GetFirstParts(header) : std::vector<size_t>{};
        m_details->Scroll(0, 0);
    }
    CheckSystem();
    UpdateDetails();
}

void clAddLibraryDlg::CheckSystem()
{
    m_is_checked = !NeedsSystemCheck();
    if (!m_is_checked) {
        m_installer.CheckSystemPackages(GetChosen().GetSystemPackages());
    }
}

void clAddLibraryDlg::OnSearch(wxCommandEvent& event)
{
    event.Skip();
    m_search_timer.StartOnce(kSearchDelay);
}

void clAddLibraryDlg::OnSearchTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    UpdateList();
}

void clAddLibraryDlg::OnSearchKey(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    const int row = m_list->GetSelectedRow();
    if (key == WXK_DOWN || key == WXK_UP) {
        // Move in the list, the text field keeps the keyboard
        const int next = row == wxNOT_FOUND ? 0 : row + (key == WXK_DOWN ? 1 : -1);
        if (next >= 0 && next < static_cast<int>(m_list->GetItemCount())) {
            const wxDataViewItem item = m_list->RowToItem(next);
            m_list->Select(item);
            m_list->EnsureVisible(item);
            SelectLibrary(reinterpret_cast<const clCppLibrary*>(m_list->GetItemData(item)));
        }
    } else if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
        // Enter only searches: installing something needs a click, or the keyboard on the button
        m_search_timer.Stop();
        UpdateList();
    } else {
        event.Skip();
    }
}

void clAddLibraryDlg::OnSelection(wxDataViewEvent& event)
{
    event.Skip();
    const wxDataViewItem item = m_list->GetSelection();
    if (item.IsOk()) {
        const auto* library = reinterpret_cast<const clCppLibrary*>(m_list->GetItemData(item));
        if (library != m_library) {
            SelectLibrary(library);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The details

void clAddLibraryDlg::AddTitle(wxBoxSizer* sizer, const wxString& text)
{
    auto* control = new wxStaticText(m_details, wxID_ANY, text);
    control->SetFont(control->GetFont().Bold());
    sizer->Add(control, wxSizerFlags().Border(wxTOP, Scale(12)));
}

void clAddLibraryDlg::AddText(wxBoxSizer* sizer, const wxString& text, bool is_dim)
{
    auto* control = new wxStaticText(m_details, wxID_ANY, "");
    control->SetLabelText(text);
    if (is_dim) {
        control->SetForegroundColour(clTheme::Get(clThemeColour::kDimText));
    }
    control->Wrap(Scale(kDetailsWidth));
    sizer->Add(control, wxSizerFlags().Border(wxTOP, Scale(4)));
}

bool clAddLibraryDlg::NeedsSystemCheck() const
{
    return m_library && m_library->install == clCppLibrary::Install::kAuto && !GetChosen().GetSystemPackages().empty();
}

wxString clAddLibraryDlg::GetProblem() const
{
    if (!m_library || m_library->install != clCppLibrary::Install::kAuto) {
        return " "; // the details say it already
    }
    if (m_project.empty()) {
        return _("Open an Xmake project to add it. In every other project you can add a library by hand, as before.");
    }
    if (m_xmake.empty()) {
        return _("Set up Xmake first, with the button above.");
    }
    const clCppLibrary chosen = GetChosen();
    // Without a list of parts, some packages build all of them, and that takes hours
    const bool needs_part = std::ranges::any_of(m_library->parts, [](const auto& part) {
        return std::ranges::any_of(
            part.configs, [](const auto& config) { return std::holds_alternative<std::string>(config.second); });
    });
    if (needs_part && m_parts.empty()) {
        return _("Tick at least one part.");
    }
    const std::string target = GetTarget().ToStdString(wxConvUTF8);
    const clXmakeFile file{m_project_text};
    if (!target.empty() && file.HasLibrary(target, chosen)) {
        if (clXmakeProject::Get().IsMissing(m_project, chosen.package)) {
            return _("It is in your project already, but Xmake has not built it for the settings of your xmake.lua. "
                     "Press F7 (Build) to do that.");
        }
        return m_library->parts.empty() ? _("It is in your project already.")
                                        : _("It is in your project already. Tick more parts to add them.");
    }
    if (target.empty() || !file.AddLibrary(target, chosen, GetOptions())) {
        return _("CodeLite does not understand your xmake.lua well enough to change it. Add the lines below by hand, "
                 "then build.");
    }
    if (!m_is_checked) {
        return " ";
    }
    const auto& system = m_installer.GetSystemPackages();
    if (NeedsSystemCheck() && !system.error.empty() && system.error != "no-apt") {
        return wxString::Format(
            _("%s cannot install the packages that it needs: %s"), clSystemPackages::GetSystemName(), system.error);
    }
    if (NeedsSystemCheck() && system.error == "no-apt" && m_library->GetSource() == clCppLibrary::Source::kSystem) {
        return _("It comes from the package manager of the system. CodeLite does not know the one of this system, "
                 "so install it by hand.");
    }
    return wxEmptyString;
}

clXmakeFile::Options clAddLibraryDlg::GetOptions() const
{
    const wxString name = m_is_own_copy ? wxFileName(m_project).GetFullName() : wxString();
    return {m_version.ToStdString(wxConvUTF8), m_linking, name.ToStdString(wxConvUTF8)};
}

void clAddLibraryDlg::AddParts(wxBoxSizer* sizer)
{
    if (m_library->parts.empty()) {
        return;
    }
    AddTitle(sizer, _("Parts"));
    const std::string target = GetTarget().ToStdString(wxConvUTF8);
    const clXmakeFile file{m_project_text};
    auto* grid = new wxFlexGridSizer(2, Scale(4), Scale(14));
    for (size_t i = 0; i < m_library->parts.size(); ++i) {
        auto* box = new wxCheckBox(m_details, wxID_ANY, ToWx(m_library->parts[i].name));
        if (!target.empty() && file.HasLibrary(target, m_library->WithParts({i}))) {
            // Its lines are there. Taking it away is a change by hand
            box->SetValue(true);
            box->Disable();
            box->SetToolTip(_("It is in your project already"));
        } else {
            box->SetValue(std::ranges::find(m_parts, i) != m_parts.end());
        }
        box->Bind(wxEVT_CHECKBOX, [this, i](wxCommandEvent& event) {
            std::erase(m_parts, i);
            if (event.IsChecked()) {
                m_parts.push_back(i);
                std::ranges::sort(m_parts);
            }
            // The clicked box is deleted and made again
            CallAfter([this] {
                if (m_state == State::kChoose && m_library) {
                    CheckSystem();
                    UpdateDetails();
                }
            });
        });
        grid->Add(box);
    }
    sizer->Add(grid, wxSizerFlags().Border(wxTOP, Scale(4)));
}

void clAddLibraryDlg::AddPlan(wxBoxSizer* sizer)
{
    AddTitle(sizer, _("What is installed"));
    auto* grid = new wxFlexGridSizer(3, Scale(3), Scale(14));
    const auto add_row = [&](const wxString& what, const wxString& from, const wxString& size) {
        int column = 0;
        for (const wxString& text : {what, from, size}) {
            auto* control = new wxStaticText(m_details, wxID_ANY, "");
            control->SetLabelText(text);
            control->Wrap(Scale(column == 0 ? 210 : 120));
            if (column > 0) {
                control->SetForegroundColour(clTheme::Get(clThemeColour::kDimText));
            }
            grid->Add(control, wxSizerFlags(0));
            ++column;
        }
    };

    const clCppLibrary chosen = GetChosen();
    double total = 0;
    int unknown = 0;
    bool is_download = false;
    const auto add_download = [&](const wxString& what, const wxString& from, double mb) {
        add_row(what, from.empty() ? _("its own website") : from, FormatSize(mb));
        is_download = true;
        if (mb < 0) {
            ++unknown;
        } else {
            total += mb;
        }
    };

    const auto source = m_library->GetSource();
    const wxString vcpkg = clLibraryInstaller::GetVcpkgFolder();
    if (NeedsSystemCheck()) {
        const auto& system = m_installer.GetSystemPackages();
        const wxString names = Join(chosen.system_packages);
        if (names.empty() && (!m_is_checked || system.missing.empty())) {
            // Only the usual programs that vcpkg needs, and they are there
        } else if (!m_is_checked) {
            add_row(names, clSystemPackages::GetSystemName(), _("checking..."));
        } else if (system.error == "no-apt") {
            add_row(Join(chosen.GetSystemPackages()), _("your system"), _("install by hand, if missing"));
            ++unknown;
        } else if (system.missing.empty() && system.error.empty()) {
            add_row(names, clSystemPackages::GetSystemName(), _("already there"));
        } else {
            wxString missing;
            for (const auto& name : system.missing) {
                missing << (missing.empty() ? "" : ", ") << name;
            }
            const int more = system.count - static_cast<int>(system.missing.size());
            if (more > 0) {
                missing << " " << wxString::Format(_("and %d more that they need"), more);
            }
            add_download(missing,
                         clSystemPackages::GetSystemName(),
                         system.error.empty() && system.count > 0 ? system.download : -1);
        }
    }
    const bool is_copy = source == clCppLibrary::Source::kCopy;
    if (source != clCppLibrary::Source::kSystem && !is_copy) {
        if (!wxDirExists(clXmake::GetGlobalFolder() + "/repositories/xmake-repo")) {
            add_download(_("The package list of Xmake (only once)"), "github.com", 45);
        }
        if (source == clCppLibrary::Source::kVcpkg &&
            !(wxFileName::IsFileExecutable(vcpkg + "/vcpkg") || wxFileName::FileExists(vcpkg + "/vcpkg.exe"))) {
            // The program with its recipes, and the CMake that it downloads for itself
            add_download(_("vcpkg, the second package manager (only once)"), "github.com", 90);
        }
    }
    bool is_first = true;
    for (const auto& download : m_catalog.GetDownloads(chosen)) {
        wxString name = ToWx(download.package);
        name.Replace("vcpkg::", "");
        const bool is_there = is_first ? clLibraryState::IsInstalled(chosen, m_project) && !m_is_own_copy
                                       : clLibraryState::IsPackageInstalled(download.package);
        if (is_there || (download.tool && ThePlatform->Which(name))) {
            if (is_first) {
                add_row(name, "", _("already there"));
            }
        } else {
            add_download(name, ToWx(download.from), download.mb);
        }
        is_first = false;
    }
    sizer->Add(grid, wxSizerFlags().Border(wxTOP, Scale(4)));

    if (m_is_checked || !NeedsSystemCheck()) {
        m_tag->Add(clSizeTag::Create(m_details, total, unknown > 0), wxSizerFlags().Border(wxTOP, Scale(6)));
    }

    // Xmake installs all libraries of the project, for example when it comes from another computer
    std::vector<std::string> others;
    const clXmakeFile file{m_project_text};
    for (const auto& library : m_catalog.GetLibraries()) {
        if (!m_library->package.empty() && library.package != m_library->package &&
            library.install == clCppLibrary::Install::kAuto && library.GetSource() != clCppLibrary::Source::kSystem &&
            file.HasRequires(library) && !clLibraryState::IsPackageInstalled(library.package) &&
            std::ranges::find(others, library.GetAlias()) == others.end()) {
            others.push_back(library.GetAlias());
        }
    }
    if (!others.empty()) {
        AddText(sizer,
                wxString::Format(
                    _("Your project also uses %s. If they are missing, they are downloaded too."), Join(others)));
    }

    if (is_download) {
        wxString text;
        if (total > 0 && total < 0.1) {
            text << _("Download: under 0.1 MB. Parts that are already on this computer are left out.");
        } else if (total > 0) {
            text << wxString::Format(
                _("Download: up to about %s. Parts that are already on this computer are left out."),
                FormatSize(total));
        }
        if (unknown > 0) {
            text << (text.empty() ? "" : " ")
                 << wxString::Format(
                        wxPLURAL("The size of %d part is not known.", "The size of %d parts is not known.", unknown),
                        unknown);
        }
        AddText(sizer, text);
        const bool is_windows = clSystemPackages::GetManager() == clSystemPackages::Manager::kMsys2;
        const bool needs_password =
            !is_windows && m_is_checked && NeedsSystemCheck() && !m_installer.GetSystemPackages().missing.empty();
        if (is_copy) {
            AddText(
                sizer,
                wxString::Format(_("The files are copied into the folder %s of your project. They are a part of it, "
                                   "so you can read and change them."),
                                 ToWx(chosen.GetCopyFolder())),
                true);
        } else if (source != clCppLibrary::Source::kSystem && is_windows) {
            AddText(sizer,
                    _("Most libraries are built on your computer, which can take some minutes. They go into hidden "
                      "folders of your user folder and of the CodeLite tools."),
                    true);
        } else if (source != clCppLibrary::Source::kSystem) {
            AddText(
                sizer,
                source == clCppLibrary::Source::kVcpkg
                    ? _("It is built on your computer, which can take some minutes. It goes into the hidden folders "
                        "~/.xmake and ~/.local/share/vcpkg in your home folder.")
                    : _("Most libraries are built on your computer, which can take some minutes. They go into the "
                        "hidden folder ~/.xmake in your home folder."),
                true);
        }
        if (is_windows && m_is_checked && NeedsSystemCheck() && !m_installer.GetSystemPackages().missing.empty()) {
            AddText(sizer,
                    _("The part from MSYS2 is downloaded in a terminal, where you press Enter. It needs no password."),
                    true);
        }
        if (needs_password) {
            AddText(sizer,
                    wxString::Format(_("The part from %s is for the whole computer. It opens a terminal, where you "
                                       "press Enter and type your password."),
                                     clSystemPackages::GetSystemName()),
                    true);
        }
    }
}

void clAddLibraryDlg::AddAdvanced(wxBoxSizer* sizer)
{
    auto* title = new wxStaticText(
        m_details,
        wxID_ANY,
        (m_show_advanced ? wxString::FromUTF8("\u25BE ") : wxString::FromUTF8("\u25B8 ")) + _("Advanced"));
    title->SetFont(title->GetFont().Bold());
    title->SetCursor(wxCURSOR_HAND);
    title->Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
        m_show_advanced = !m_show_advanced;
        // The clicked text is deleted
        CallAfter(&clAddLibraryDlg::UpdateDetails);
    });
    sizer->Add(title, wxSizerFlags().Border(wxTOP, Scale(12)));
    if (!m_show_advanced) {
        return;
    }

    auto* grid = new wxFlexGridSizer(2, Scale(5), Scale(8));
    const auto add_label = [&](const wxString& text) {
        grid->Add(new wxStaticText(m_details, wxID_ANY, text), wxSizerFlags().CenterVertical());
    };
    add_label(_("Version:"));
    auto* version = new wxTextCtrl(m_details, wxID_ANY, m_version, wxDefaultPosition, ScaleSize(230, -1));
    version->SetHint(_("the newest one"));
    version->SetToolTip(_("For example 2.6.x. Only versions that Xmake knows work"));
    version->Bind(wxEVT_TEXT, [this, version](wxCommandEvent&) {
        m_version = version->GetValue().Trim().Trim(false);
        UpdateNewLines();
        m_details->Layout();
    });
    // A vcpkg version needs a different way to install
    const bool is_xmake = m_library->GetSource() == clCppLibrary::Source::kXmake;
    // A package that xmake.lua describes itself has one version
    const bool has_own_package = !m_library->root_lines.empty() && m_library->root_lines[0].starts_with("package(");
    version->Enable(is_xmake && !has_own_package);
    grid->Add(version);

    add_label(_("Linking:"));
    wxArrayString choices;
    choices.Add(_("As the library recommends"));
    choices.Add(_("Static: a part of your program"));
    choices.Add(_("Shared: a separate .so file"));
    auto* linking = new wxChoice(m_details, wxID_ANY, wxDefaultPosition, ScaleSize(230, -1), choices);
    linking->SetSelection(static_cast<int>(m_linking));
    linking->Bind(wxEVT_CHOICE, [this](wxCommandEvent& event) {
        m_linking = static_cast<clXmakeFile::Linking>(event.GetSelection());
        CallAfter(&clAddLibraryDlg::UpdateDetails);
    });
    linking->Enable((is_xmake && !has_own_package) || m_library->GetSource() == clCppLibrary::Source::kVcpkg);
    grid->Add(linking);

    add_label(_("Copy:"));
    wxArrayString copies;
    copies.Add(_("One for all your projects"));
    copies.Add(_("A separate one for this project"));
    auto* copy = new wxChoice(m_details, wxID_ANY, wxDefaultPosition, ScaleSize(230, -1), copies);
    copy->SetToolTip(_("One copy for all saves time and space. A separate one is downloaded and built again"));
    copy->SetSelection(m_is_own_copy ? 1 : 0);
    copy->Bind(wxEVT_CHOICE, [this](wxCommandEvent& event) {
        m_is_own_copy = event.GetSelection() == 1;
        CallAfter(&clAddLibraryDlg::UpdateDetails);
    });
    // The other sources have one place for each library
    copy->Enable(is_xmake && !has_own_package);
    grid->Add(copy);
    sizer->Add(grid, wxSizerFlags().Border(wxTOP, Scale(4)));
}

void clAddLibraryDlg::UpdateNewLines()
{
    const clCppLibrary chosen = GetChosen();
    const auto lines = clXmakeFile{m_project_text}
                           .GetNewLines(chosen, GetOptions())
                           .value_or(clXmakeFile::GetLines(chosen, GetOptions()));
    wxString text;
    // A description of a package or of a rule is long: only its frame is shown, the whole text is in the tooltip
    wxString all;
    for (const auto& line : lines.root_lines) {
        all << ToWx(line) << "\n";
    }
    if (lines.root_lines.size() > 2) {
        text << ToWx(lines.root_lines.front()) << "\n    "
             << wxString::Format(
                    _("... %d lines: how to get and use it"), static_cast<int>(lines.root_lines.size()) - 2)
             << "\n"
             << ToWx(lines.root_lines.back()) << "\n";
    } else {
        text << all;
    }
    if (!lines.requires_line.empty()) {
        text << ToWx(lines.requires_line) << "\n";
    }
    for (const auto& line : lines.target_lines) {
        text << ToWx(line) << "\n";
    }
    text.Trim();
    m_new_lines->SetLabelText(text);
    m_new_lines->SetToolTip(all);
    // wxWidgets 3.3.2 does nothing for a width that it had before, also when the text is new
    m_new_lines->Wrap(-1);
    m_new_lines->Wrap(Scale(kDetailsWidth));
}

void clAddLibraryDlg::UpdateDetails()
{
    wxWindowUpdateLocker locker{m_details};
    auto* sizer = static_cast<wxBoxSizer*>(m_details->GetSizer());
    sizer->Clear(true);
    m_tag = nullptr;

    if (!m_library) {
        AddText(sizer,
                m_list->GetItemCount() == 0
                    ? _("Nothing fits. Try another word, or add the library by hand: every way that worked before "
                        "still works.")
                    : _("Choose a library on the left. You see here what will be installed, before anything is "
                        "downloaded."),
                true);
    } else {
        auto* name = new wxStaticText(m_details, wxID_ANY, "");
        name->SetLabelText(ToWx(m_library->name));
        name->SetFont(name->GetFont().Bold().Larger());
        sizer->Add(name);
        m_tag = new wxBoxSizer(wxVERTICAL);
        sizer->Add(m_tag);
        AddText(sizer, ToWx(m_library->description));
        if (!m_library->homepage.empty()) {
            sizer->Add(NewLink(m_details, ToWx(m_library->homepage)), wxSizerFlags().Border(wxTOP, Scale(4)));
        }

        const wxString problem = GetProblem();
        if (!problem.Strip(wxString::both).empty()) {
            auto* control = new wxStaticText(m_details, wxID_ANY, "");
            control->SetLabelText(problem);
            control->SetForegroundColour(clTheme::Get(clThemeColour::kWarning));
            control->Wrap(Scale(kDetailsWidth));
            sizer->Add(control, wxSizerFlags().Border(wxTOP, Scale(12)));
        }

        if (m_library->install == clCppLibrary::Install::kNone) {
            AddTitle(sizer, _("Nothing to install"));
            AddText(sizer,
                    clSystemPackages::GetManager() == clSystemPackages::Manager::kMsys2
                        ? _("It is a part of your compiler or of Windows. Include the header and use it.")
                        : _("It is a part of your compiler or of Linux. Include the header and use it."));
        } else if (m_library->install == clCppLibrary::Install::kByHand) {
            const bool on_windows = clSystemPackages::GetManager() == clSystemPackages::Manager::kMsys2;
            const bool is_windows = m_library->only_for == "windows" && !on_windows;
            AddTitle(sizer, is_windows ? _("Only for Windows") : _("Not automatic yet"));
            AddText(sizer,
                    is_windows ? _("This library does not work on Linux.")
                    : on_windows && m_library->only_for == "linux"
                        ? _("This library does not work on Windows.")
                        : _("This library needs steps that CodeLite cannot do yet. You can add it by hand."));
        } else {
            AddParts(sizer);
            AddPlan(sizer);
            AddTitle(sizer, _("New lines in xmake.lua"));
            m_new_lines = new wxStaticText(m_details, wxID_ANY, "");
            m_new_lines->SetFont(wxFontInfo(m_new_lines->GetFont().GetPointSize()).Family(wxFONTFAMILY_TELETYPE));
            UpdateNewLines();
            sizer->Add(m_new_lines, wxSizerFlags().Border(wxTOP, Scale(4)));
        }

        if (!m_library->note.empty()) {
            AddTitle(sizer, _("Good to know"));
            AddText(sizer, ToWx(m_library->note));
        }
        if (!m_library->headers.empty()) {
            AddTitle(sizer, _("Headers"));
            AddText(sizer, Join(m_library->headers), true);
        }
        if (m_library->install == clCppLibrary::Install::kAuto) {
            AddAdvanced(sizer);
        }
    }
    clMakeTextSelectable(m_details);
    m_details->FitInside();
    m_details->Layout();
    UpdateButtons();
}

void clAddLibraryDlg::UpdateButtons()
{
    const bool is_choose = m_state == State::kChoose;
    const bool is_running = m_state == State::kSystemPackages || m_state == State::kInstalling;
    m_target_label->Show(is_choose && m_target->GetCount() > 1);
    m_target->Show(is_choose && m_target->GetCount() > 1);
    m_back->Show(!is_choose);
    m_back->SetLabel(is_running ? _("Stop") : (m_state == State::kDone ? _("Add Another") : _("Back")));
    m_close->SetLabel(is_running ? _("Hide") : _("Close"));
    const bool is_there = m_library && !m_project.empty() && !m_is_own_copy &&
                          clLibraryState::GetDownload(*m_library, m_project).is_nothing;
    m_main->SetLabel(is_there ? _("Add") : _("Download and Add"));
    m_main->Show(is_choose);
    m_main->Enable(is_choose && GetProblem().empty());
    Layout();
}

// ---------------------------------------------------------------------------------------------------------------------
// Install

void clAddLibraryDlg::OnMainButton(wxCommandEvent& event)
{
    wxUnusedVar(event);
    // The file can be changed since the window was opened
    ReadProject();
    if (m_state == State::kChoose && GetProblem().empty()) {
        Start();
    } else {
        UpdateDetails();
    }
}

void clAddLibraryDlg::Start()
{
    // Installing reads xmake.lua, and this runs its code
    if (!clXmakeProject::ConfirmTrust(this, m_project)) {
        return;
    }
    m_job_library = GetChosen();
    m_is_stopped = false;
    m_log->Clear();
    m_install_title->SetLabel(wxString::Format(_("Adding %s"), ToWx(m_job_library.name)));
    const auto& system = m_installer.GetSystemPackages();
    if (NeedsSystemCheck() && !system.missing.empty() && system.error.empty()) {
        InstallSystemPackages();
    } else {
        AddAndInstall();
    }
}

void clAddLibraryDlg::InstallSystemPackages()
{
    std::vector<std::string> missing;
    for (const auto& name : m_installer.GetSystemPackages().missing) {
        missing.push_back(name.ToStdString());
    }
    CloseTerminal();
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
            ? wxString(_("First some packages from MSYS2. The command is ready in the terminal below: press Enter "
                         "there. CodeLite goes on by itself."))
            : wxString::Format(_("First some packages from %s. The command is ready in the terminal below: press Enter "
                                 "there, type your password, and press Enter once more if it asks. CodeLite goes on by "
                                 "itself."),
                               clSystemPackages::GetSystemName()));
    m_system_timer.Start(kSystemCheckInterval);
    m_terminal->CallAfter(&TerminalHost::SetFocus);
}

void clAddLibraryDlg::OnSystemTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_state == State::kSystemPackages) {
        m_installer.CheckSystemPackages(m_job_library.GetSystemPackages(), true);
    }
}

void clAddLibraryDlg::OnSystemChecked(clCommandEvent& event)
{
    wxUnusedVar(event);
    if (m_state == State::kChoose) {
        m_is_checked = true;
        UpdateDetails();
        StartNow();
    } else if (m_state == State::kSystemPackages && m_installer.GetSystemPackages().missing.empty() &&
               m_installer.GetSystemPackages().error.empty()) {
        AddAndInstall();
    }
}

void clAddLibraryDlg::AddAndInstall()
{
    m_system_timer.Stop();
    CloseTerminal();
    const auto text = ReadProjectFile();
    const std::string target = GetTarget().ToStdString(wxConvUTF8);
    const auto changed =
        text ? clXmakeFile{*text}.AddLibrary(target, m_job_library, GetOptions()) : std::optional<std::string>{};
    if (!changed) {
        SetState(State::kFailed, _("The file xmake.lua was changed in the meantime. Go back and try again."));
        return;
    }
    m_old_text = *text;
    m_new_text = *changed;
    if (!WriteProjectFile(m_new_text)) {
        SetState(State::kFailed, _("The file xmake.lua could not be saved."));
        return;
    }

    SetState(State::kInstalling,
             _("What is missing is downloaded and built now. You can go on with your work in the meantime."));
    clLibraryInstaller::Job job;
    job.project = m_project;
    if (const auto lines = clXmakeFile{*text}.GetNewLines(m_job_library, GetOptions());
        lines && !lines->requires_line.empty()) {
        for (const auto& line : lines->root_lines) {
            job.lines.Add(ToWx(line));
        }
        job.lines.Add(ToWx(lines->requires_line));
    }
    if (const auto* copy = m_catalog.GetCopy(m_job_library)) {
        job.copy = ToWx(m_job_library.GetCopyFolder());
        job.files = copy->files;
    }
    if (m_job_library.GetSource() == clCppLibrary::Source::kVcpkg) {
        job.vcpkg = clLibraryInstaller::GetVcpkgFolder();
    }
    const bool is_open_project =
        clXmakeProject::Get().IsOpen() &&
        wxFileName::DirName(clFileSystemWorkspace::Get().GetDir()).SameAs(wxFileName::DirName(m_project));
    job.write_compile_commands = !is_open_project;
    m_is_stopped = false;
    // Xmake can be silent for minutes, above all on Windows: the bar moves and the time counts in any case
    m_log->AppendText(_("Downloading and building. A large library can take many minutes without a new line here.") +
                      "\n");
    m_install_watch.Start();
    m_install_timer.Start(kPulseInterval);
    m_installer.Install(job);
}

void clAddLibraryDlg::OnInstallTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_state != State::kInstalling) {
        m_install_timer.Stop();
        return;
    }
    m_progress->Pulse();
    const long seconds = m_install_watch.Time() / 1000;
    const wxString title = wxString::Format(_("Adding %s"), ToWx(m_job_library.name)) +
                           wxString::Format("  (%ld:%02ld)", seconds / 60, seconds % 60);
    if (m_install_title->GetLabel() != title) {
        m_install_title->SetLabel(title);
    }
}

void clAddLibraryDlg::OnStep(clCommandEvent& event)
{
    m_install_text->SetLabel(event.GetString() == "vcpkg" ? _("vcpkg is set up. This happens only the first time.")
                             : event.GetString() == "files"
                                 ? _("The files of the library are downloaded and copied into your project.")
                                 : _("Xmake downloads and builds what is missing. You can go on with your work in the "
                                     "meantime."));
    m_install_page->Layout();
}

void clAddLibraryDlg::OnOutput(clCommandEvent& event)
{
    m_log->AppendText(event.GetString());
    m_progress->Pulse();
}

void clAddLibraryDlg::UpdateResult()
{
    const bool is_ok = m_state == State::kDone;
    m_progress->Show(m_state == State::kInstalling);
    m_result->Show(is_ok || m_state == State::kFailed);
    if (!m_result->IsShown()) {
        return;
    }
    const wxColour background = clTheme::Get(is_ok ? clThemeColour::kSuccess : clThemeColour::kError);
    m_result->SetBackgroundColour(background);
    m_result_text->SetForegroundColour(DrawingUtils::IsDark(background) ? *wxWHITE : *wxBLACK);
    const wxString name = ToWx(m_job_library.name);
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

void clAddLibraryDlg::OnDone(clCommandEvent& event)
{
    const wxString name = ToWx(m_job_library.name);
    wxString message;
    if (event.GetInt() == 1) {
        m_install_title->SetLabel(name);
        message << wxString::Format(_("%s is in your project now."), name);
        if (!m_header.empty()) {
            message << " " << wxString::Format(_("The line with <%s> works in a moment."), m_header);
        } else if (!m_job_library.headers.empty()) {
            message << " " << wxString::Format(_("Use it with #include <%s>"), ToWx(m_job_library.headers[0]));
        }
        if (m_log->IsEmpty()) {
            m_log->AppendText(_("Everything that it needs is on this computer."));
        }
        SetState(State::kDone, message);
        clXmakeProject::Get().Update();
    } else {
        message << (m_is_stopped
                        ? _("Stopped.")
                        : wxString::Format(_("%s could not be installed. The reason is in the text below."), name))
                << " ";
        // Only when nobody changed the file in the meantime
        if (ReadProjectFile() == m_new_text && WriteProjectFile(m_old_text)) {
            message << _("Your xmake.lua is again as it was before.");
        } else {
            message << _("Remove its lines from xmake.lua, or your project cannot be built.");
        }
        SetState(State::kFailed, message);
    }
    if (!IsShown()) {
        clGetManager()->DisplayMessage(message, event.GetInt() == 1 ? wxICON_INFORMATION : wxICON_WARNING);
        if (event.GetInt() == 1) {
            Destroy();
        }
    }
}

void clAddLibraryDlg::SetState(State state, const wxString& message)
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

void clAddLibraryDlg::CloseTerminal()
{
    if (m_terminal) {
        m_terminal->Destroy();
        m_terminal = nullptr;
    }
    m_log->Show();
    m_install_page->Layout();
}

void clAddLibraryDlg::OnBack(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (m_state == State::kInstalling) {
        // The end of the process brings the rest, see OnDone()
        m_is_stopped = true;
        m_installer.Stop();
        return;
    }
    if (m_state == State::kSystemPackages) {
        m_system_timer.Stop();
        CloseTerminal();
    }
    const bool is_done = m_state == State::kDone;
    SetState(State::kChoose, "");
    if (is_done) {
        m_header.clear();
        m_search->ChangeValue("");
        m_library = nullptr;
    }
    ReadProject();
    UpdateList();
    m_search->SetFocus();
}

void clAddLibraryDlg::OnCloseButton(wxCommandEvent& event)
{
    wxUnusedVar(event);
    Close();
}

void clAddLibraryDlg::OnClose(wxCloseEvent& event)
{
    wxUnusedVar(event);
    if (m_state == State::kInstalling) {
        // It goes on. The menu entry shows the window again
        Hide();
        return;
    }
    Destroy();
}

void clAddLibraryDlg::OnActivate(wxActivateEvent& event)
{
    event.Skip();
    if (!event.GetActive() || m_state != State::kChoose) {
        return;
    }
    // The user was in the editor or in another project
    const wxString project = m_project;
    const std::string text = m_project_text;
    const wxString xmake = m_xmake;
    ReadProject();
    if (project != m_project || text != m_project_text || xmake != m_xmake) {
        UpdateList();
    }
}

void clAddLibraryDlg::OnXmakeReady(clCommandEvent& event)
{
    event.Skip();
    if (m_state == State::kChoose) {
        ReadProject();
        UpdateDetails();
    }
}

void clAddLibraryDlg::OnThemeChanged(wxCommandEvent& event)
{
    event.Skip();
    if (m_state == State::kChoose) {
        CallAfter(&clAddLibraryDlg::UpdateList);
    } else {
        CallAfter(&clAddLibraryDlg::UpdateResult);
    }
}
