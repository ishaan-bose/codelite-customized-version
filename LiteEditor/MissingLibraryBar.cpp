#include "MissingLibraryBar.hpp"

#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "LSP/LSPEvent.h"
#include "LSP/LSPManager.hpp"
#include "Python/clPython.hpp"
#include "Rust/clCargo.hpp"
#include "Rust/clCargoProject.hpp"
#include "Rust/clCrates.hpp"
#include "Theme/clTheme.hpp"
#include "Xmake/clLibraryState.hpp"
#include "Xmake/clXmake.hpp"
#include "bitmap_loader.h"
#include "clAddCrateDlg.hpp"
#include "clAddLibraryDlg.hpp"
#include "clAddPythonDlg.hpp"
#include "clProjectLibraries.hpp"
#include "clStartPanel.hpp"
#include "clXmakeFile.hpp"
#include "cl_config.h"
#include "cl_editor.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "fileextmanager.h"
#include "frame.h"
#include "globals.h"
#include "imanager.h"
#include "mainbook.h"

#include <algorithm>
#include <wx/button.h>
#include <wx/dcbuffer.h>
#include <wx/sizer.h>
#include <wx/statbmp.h>
#include <wx/stattext.h>

namespace
{
const wxString kIgnored = "libraries/ignored";
constexpr size_t kMaxIgnored = 300;

wxString ToWx(const std::string& text) { return wxString::FromUTF8(text); }

/// "actix_web" in the code is "actix-web" on crates.io
bool IsSameCrate(std::string a, std::string b)
{
    std::ranges::replace(a, '-', '_');
    std::ranges::replace(b, '-', '_');
    return a == b;
}

/// "about 3.2 MB from github.com"
wxString GetDownloadText(const clLibraryState::Download& download)
{
    wxString size;
    if (download.mb > 0 && download.mb < 0.1 && download.unknown == 0) {
        size = _("under 0.1 MB");
    } else if (download.mb > 0) {
        size = wxString::Format(download.mb < 10 ? "%.1f MB" : "%.0f MB", download.mb);
        size = wxString::Format(download.unknown > 0 ? _("more than %s") : _("about %s"), size);
    } else {
        size = _("size not known");
    }
    return download.from.empty() ? size : wxString::Format(_("%s from %s"), size, download.from);
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// The bar

MissingLibraryBar::MissingLibraryBar(wxWindow* parent, clEditor* editor)
    : m_editor(editor)
{
    Hide(); // before Create(): its place is not known yet
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Create(parent, wxID_ANY, wxDefaultPosition, wxSize(1, 1), wxBORDER_NONE | wxTAB_TRAVERSAL | wxCLIP_SIBLINGS);

    m_icon = new wxStaticBitmap(this, wxID_ANY, wxNullBitmap);
    m_text = new wxStaticText(
        this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
    // Without this, a long text makes the bar wider than the editor
    m_text->SetMinSize(wxSize(1, -1));
    m_button = new wxButton(this, wxID_OK, _("Add"));
    m_ignore = new wxButton(this, wxID_IGNORE, _("Ignore"));
    m_ignore->SetToolTip(_("Do not show this again for this library in this project"));

    const int gap = clTheme::Get(clThemeSize::kGap);
    const int padding = clTheme::Get(clThemeSize::kPadding);
    m_texts = new wxBoxSizer(wxHORIZONTAL);
    m_texts->Add(m_icon, wxSizerFlags().CenterVertical().Border(wxLEFT, padding));
    m_texts->Add(m_text, wxSizerFlags(1).CenterVertical().Border(wxLEFT | wxRIGHT, padding));
    m_buttons = new wxBoxSizer(wxHORIZONTAL);
    m_buttons->AddStretchSpacer(); // the buttons stay on the right, also below the text
    m_buttons->Add(m_button, wxSizerFlags().CenterVertical().Border(wxTOP | wxBOTTOM | wxRIGHT, gap));
    m_buttons->Add(m_ignore, wxSizerFlags().CenterVertical().Border(wxTOP | wxBOTTOM | wxRIGHT, gap));
    auto* sizer = new wxBoxSizer(wxHORIZONTAL);
    sizer->Add(m_texts, wxSizerFlags(1).Expand());
    sizer->Add(m_buttons, wxSizerFlags().Expand());
    SetSizer(sizer);
    UpdateStyles();

    Bind(wxEVT_IDLE, &MissingLibraryBar::OnIdle, this);
    Bind(wxEVT_PAINT, &MissingLibraryBar::OnPaint, this);
    Bind(wxEVT_SIZE, &MissingLibraryBar::OnSize, this);
    editor->Bind(wxEVT_DESTROY, &MissingLibraryBar::OnEditorDestroyed, this);
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &MissingLibraryBar::OnThemeChanged, this);
}

MissingLibraryBar::~MissingLibraryBar()
{
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &MissingLibraryBar::OnThemeChanged, this);
    if (m_editor) {
        m_editor->Unbind(wxEVT_DESTROY, &MissingLibraryBar::OnEditorDestroyed, this);
        m_editor->SetTopSpace(0);
    }
}

void MissingLibraryBar::OnEditorDestroyed(wxWindowDestroyEvent& event)
{
    event.Skip();
    if (event.GetEventObject() == m_editor.get()) {
        m_editor = nullptr;
        Hide();
        CallAfter([this] { Destroy(); });
    }
}

void MissingLibraryBar::SetTexts(const wxString& text, const wxString& button)
{
    m_message = text;
    m_text->SetToolTip(text);
    m_button->SetLabelText(button);
    Layout();
    Place();
}

void MissingLibraryBar::WrapText(int width)
{
    // The text says how much is downloaded, so do not cut it when the editor is narrow: use more lines, and put the
    // buttons below the text when two lines are not enough. The text itself asks for one pixel only
    width -= m_texts->CalcMin().GetWidth();
    const int beside = width - m_buttons->CalcMin().GetWidth();
    const bool is_below = m_text->GetTextExtent(m_message).GetWidth() > 2 * beside;
    auto* sizer = static_cast<wxBoxSizer*>(GetSizer());
    if (is_below != (sizer->GetOrientation() == wxVERTICAL)) {
        sizer->SetOrientation(is_below ? wxVERTICAL : wxHORIZONTAL);
        Layout();
    }
    width = is_below ? width : beside;

    wxString text;
    wxString line;
    for (const auto& word : wxSplit(m_message, ' ', 0)) {
        const wxString longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && m_text->GetTextExtent(longer).GetWidth() > width) {
            text << line << "\n";
            line = word;
        } else {
            line = longer;
        }
    }
    text << line;
    if (m_text->GetLabelText() != text) {
        m_text->SetLabelText(text);
        m_text->InvalidateBestSize();
        Layout();
    }
}

void MissingLibraryBar::UpdateStyles()
{
    SetBackgroundColour(clTheme::Get(clThemeColour::kBarBg));
    m_text->SetForegroundColour(clTheme::Get(clThemeColour::kText));
    m_icon->SetBitmap(clGetManager()->GetStdIcons()->LoadBitmap("download"));
    Refresh();
}

void MissingLibraryBar::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    UpdateStyles();
    CallAfter(&MissingLibraryBar::Place); // the zoom can be different
}

void MissingLibraryBar::OnPaint(wxPaintEvent& event)
{
    wxUnusedVar(event);
    wxAutoBufferedPaintDC dc(this);
    const wxRect rect = GetClientRect();
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(GetBackgroundColour());
    dc.DrawRectangle(rect);
    dc.SetBrush(clTheme::Get(clThemeColour::kBorder));
    dc.DrawRectangle(0, rect.GetHeight() - 1, rect.GetWidth(), 1);
}

void MissingLibraryBar::OnSize(wxSizeEvent& event)
{
    event.Skip();
    Layout();
    Refresh();
}

void MissingLibraryBar::OnIdle(wxIdleEvent& event)
{
    event.Skip();
    Place();
}

void MissingLibraryBar::Place()
{
    // Another tab was selected, or the tab is in another window now
    if (!m_editor || !m_editor->IsShownOnScreen() || wxGetTopLevelParent(m_editor) != wxGetTopLevelParent(this)) {
        if (IsShown()) {
            Hide();
        }
        return;
    }
    const int width = m_editor->GetSize().GetWidth();
    WrapText(width);
    // One more pixel for the line at the bottom
    const int height = GetSizer()->CalcMin().GetHeight() + 1;
    m_editor->SetTopSpace(height);
    const wxPoint top = GetParent()->ScreenToClient(m_editor->GetScreenPosition());
    const wxRect rect{top.x, top.y - height, width, height};
    if (rect != GetRect()) {
        SetSize(rect);
    }
    if (!IsShown()) {
        Show();
        Raise();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// What to offer

MissingLibraries::MissingLibraries()
    : m_timer(this)
{
    Bind(wxEVT_TIMER, &MissingLibraries::OnTimer, this, m_timer.GetId());
    auto* notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_LSP_SET_DIAGNOSTICS, &MissingLibraries::OnChanged<LSPEvent>, this);
    notifier->Bind(wxEVT_LSP_CLEAR_DIAGNOSTICS, &MissingLibraries::OnChanged<LSPEvent>, this);
    notifier->Bind(wxEVT_LIBRARIES_CHANGED, &MissingLibraries::OnChanged<clCommandEvent>, this);
    notifier->Bind(wxEVT_FILE_SAVED, &MissingLibraries::OnChanged<clCommandEvent>, this);
    notifier->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &MissingLibraries::OnChanged<wxCommandEvent>, this);
    notifier->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &MissingLibraries::OnActiveEditorChanged, this);
}

MissingLibraries::~MissingLibraries()
{
    m_timer.Stop();
    auto* notifier = EventNotifier::Get();
    notifier->Unbind(wxEVT_LSP_SET_DIAGNOSTICS, &MissingLibraries::OnChanged<LSPEvent>, this);
    notifier->Unbind(wxEVT_LSP_CLEAR_DIAGNOSTICS, &MissingLibraries::OnChanged<LSPEvent>, this);
    notifier->Unbind(wxEVT_LIBRARIES_CHANGED, &MissingLibraries::OnChanged<clCommandEvent>, this);
    notifier->Unbind(wxEVT_FILE_SAVED, &MissingLibraries::OnChanged<clCommandEvent>, this);
    notifier->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &MissingLibraries::OnChanged<wxCommandEvent>, this);
    notifier->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &MissingLibraries::OnActiveEditorChanged, this);
}

void MissingLibraries::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    // Without a delay, so that the text does not jump when the user comes back to a tab
    m_timer.StartOnce(1);
}

void MissingLibraries::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    Update();
}

bool MissingLibraries::IsIgnored(const wxString& project, const wxString& name)
{
    return clConfig::Get().Read(kIgnored, wxArrayString()).Index(project + "|" + name) != wxNOT_FOUND;
}

void MissingLibraries::Update()
{
    auto* editor = dynamic_cast<clEditor*>(clGetManager()->GetActiveEditor());
    const Offer offer = editor ? Find(editor) : Offer();
    if (m_bar && (m_bar->GetEditor() != editor || offer.action == Action::kNone)) {
        // Only the active editor has one
        m_bar->Unbind(wxEVT_BUTTON, &MissingLibraries::OnButton, this);
        m_bar->Destroy();
        m_bar = nullptr;
    }
    m_offer = offer;
    if (offer.action == Action::kNone) {
        return;
    }
    if (!m_bar) {
        m_bar = new MissingLibraryBar(clMainFrame::Get()->GetMainBook(), editor);
        m_bar->Bind(wxEVT_BUTTON, &MissingLibraries::OnButton, this);
    }
    m_bar->SetTexts(offer.text, offer.button);
}

MissingLibraries::Offer MissingLibraries::Find(clEditor* editor)
{
    if (editor->IsRemoteFile() || !clConfig::Get().Read(kConfigShowMissingLibraries, true) ||
        clAddLibraryDlg::IsBusy() || clAddCrateDlg::IsBusy() || clAddPythonDlg::IsBusy()) {
        return {};
    }
    const wxString file = editor->GetFileName().GetFullPath();
    if (FileExtManager::GetType(file) == FileExtManager::TypeRust) {
        const Offer offer = FindNotDownloaded(file);
        if (offer.action != Action::kNone && !IsIgnored(offer.project, offer.name)) {
            return offer;
        }
    }
    for (const auto& missing : LSP::Manager::GetInstance().GetMissingLibraries(file)) {
        Offer offer = missing.is_crate    ? FindCrate(missing.name, file)
                      : missing.is_python ? FindPython(missing.name, file)
                                          : FindHeader(missing.name, file);
        if (offer.action != Action::kNone && !IsIgnored(offer.project, offer.name)) {
            return offer;
        }
    }
    return {};
}

MissingLibraries::Offer MissingLibraries::FindHeader(const wxString& header, const wxString& file)
{
    Offer offer;
    offer.name = header;
    // In every other project, the user adds libraries by hand
    const auto& workspace = clFileSystemWorkspace::Get();
    offer.project = clXmake::FindProject(file, workspace.IsOpen() ? workspace.GetDir() : wxString());
    if (offer.project.empty()) {
        return {};
    }

    std::vector<const clCppLibrary*> libraries;
    for (const auto* library : clLibraryState::GetCatalog().FindByHeader(header.ToStdString(wxConvUTF8))) {
        if (library->install != clCppLibrary::Install::kNone && library->only_for != "windows") {
            libraries.push_back(library);
        }
    }
    if (libraries.empty()) {
        return {}; // most likely a file of the project itself
    }

    const clXmakeFile project{clProjectLibraries::ReadText(offer.project + "/" + clXmake::kProjectFile)};
    const auto targets = project.GetTargets();
    const std::string name = header.ToStdString(wxConvUTF8);
    for (const auto* entry : libraries) {
        // The project can use the library without the part that has this header
        const bool is_in_part = std::ranges::any_of(entry->parts, [&name](const auto& part) {
            return std::ranges::find(part.headers, name) != part.headers.end();
        });
        const clCppLibrary library = is_in_part ? entry->WithParts(entry->GetFirstParts(name)) : *entry;
        if (std::ranges::any_of(targets, [&](const auto& target) { return project.HasLibrary(target, library); })) {
            if (clLibraryState::IsInstalled(library, offer.project)) {
                return {}; // clangd needs a moment to see it
            }
            offer.action = Action::kBuild;
            // A copy with other settings does not count, for example after a new line in xmake.lua
            offer.text = wxString::Format(
                clLibraryState::IsPackageInstalled(library.package, library.configs)
                    ? _("%s was not found. %s is in your project, but Xmake has to build it again for the settings of "
                        "your xmake.lua.")
                    : _("%s was not found. %s is in your project, but not on this computer yet."),
                header,
                ToWx(library.name));
            offer.button = _("Build and Download...");
            return offer;
        }
    }

    if (libraries.size() > 1) {
        offer.action = Action::kAddLibrary;
        offer.text = wxString::Format(_("%s was not found. %d libraries have it, for example %s."),
                                      header,
                                      static_cast<int>(libraries.size()),
                                      ToWx(libraries[0]->name));
        offer.button = _("Choose Library...");
        return offer;
    }

    const clCppLibrary library = libraries[0]->WithParts(libraries[0]->GetFirstParts(name));
    offer.library = ToWx(library.name);
    if (library.install == clCppLibrary::Install::kByHand) {
        offer.action = Action::kShowLibrary;
        offer.text = wxString::Format(
            _("%s was not found. It is a part of %s, which you install by hand."), header, offer.library);
        offer.button = _("Show How...");
        return offer;
    }

    offer.action = Action::kAddLibrary;
    const auto download = clLibraryState::GetDownload(library, offer.project);
    // The dots tell that there is one more step. See clAddLibraryDlg::StartNow()
    const bool has_question = download.is_system || targets.size() != 1 || clXmake::FindProgram().empty();
    if (download.is_nothing) {
        offer.text = wxString::Format(
            _("%s was not found. It is a part of the library %s, which is on this computer."), header, offer.library);
        offer.button = has_question ? _("Add...") : _("Add");
    } else {
        offer.text = wxString::Format(_("%s was not found. It is a part of the library %s (%s)."),
                                      header,
                                      offer.library,
                                      GetDownloadText(download));
        offer.button = has_question ? _("Download and Add...") : _("Download and Add");
    }
    return offer;
}

MissingLibraries::Offer MissingLibraries::FindNotDownloaded(const wxString& file)
{
    // rust-analyzer shows no problems at all until every library of the project is there
    auto& cargo = clCargoProject::Get();
    if (!cargo.HasSource(file)) {
        return {};
    }
    const wxArrayString& names = cargo.GetMissing();
    if (names.empty()) {
        return {};
    }
    Offer offer;
    offer.project = clFileSystemWorkspace::Get().GetDir();
    offer.name = wxJoin(names, ',');
    offer.action = Action::kBuild;
    offer.text = names.size() == 1
                     ? wxString::Format(_("The library %s is in your project, but not on this computer yet."), names[0])
                     : wxString::Format(_("%d libraries of your project are not on this computer yet, for example %s."),
                                        static_cast<int>(names.size()),
                                        names[0]);
    offer.button = _("Build and Download...");
    return offer;
}

MissingLibraries::Offer MissingLibraries::FindCrate(const wxString& name, const wxString& file)
{
    Offer offer;
    offer.name = name;
    const auto& workspace = clFileSystemWorkspace::Get();
    offer.project = clCargo::FindProject(file, workspace.IsOpen() ? workspace.GetDir() : wxString());
    if (offer.project.empty()) {
        return {};
    }

    const std::string crate = name.ToStdString(wxConvUTF8);
    wxArrayString folders;
    folders.Add(offer.project);
    for (const auto& library : clProjectLibraries::ReadCargo(folders)) {
        if (IsSameCrate(library.name.ToStdString(wxConvUTF8), crate)) {
            return {}; // rust-analyzer needs a moment to see it, or see FindNotDownloaded()
        }
    }

    offer.action = Action::kAddCrate;
    const auto installed = clCrates::GetInstalled(clCargo::GetCargoHome());
    if (std::ranges::any_of(installed, [&](const auto& entry) { return IsSameCrate(entry.first, crate); })) {
        offer.text =
            wxString::Format(_("The library %s is not in your project. It is on this computer already."), name);
        offer.button = _("Add");
    } else {
        // Its size and its description come from crates.io, and that needs the internet: only after a click
        offer.text = wxString::Format(_("The library %s is not in your project."), name);
        offer.button = _("Download and Add...");
    }
    return offer;
}

MissingLibraries::Offer MissingLibraries::FindPython(const wxString& module, const wxString& file)
{
    Offer offer;
    const auto& workspace = clFileSystemWorkspace::Get();
    offer.project = clPython::FindProject(file, workspace.IsOpen() ? workspace.GetDir() : wxString());
    if (offer.project.empty()) {
        return {};
    }
    offer.name = clAddPythonDlg::GetLibraryOfImport(module);
    const std::string wanted = clPython::Normalise(offer.name.ToStdString(wxConvUTF8));
    if (clPython::ReadInstalled(offer.project).contains(wanted)) {
        return {}; // the server needs a moment to see it
    }
    offer.action = Action::kAddPython;
    offer.text = offer.name == module
                     ? wxString::Format(_("The library %s is not in your project."), module)
                     : wxString::Format(_("%s was not found. It is a part of the library %s."), module, offer.name);
    offer.button = _("Add...");
    return offer;
}

void MissingLibraries::OnButton(wxCommandEvent& event)
{
    const Offer offer = m_offer;
    wxWindow* parent = clMainFrame::Get();
    if (event.GetId() == wxID_IGNORE) {
        wxArrayString ignored = clConfig::Get().Read(kIgnored, wxArrayString());
        ignored.Add(offer.project + "|" + offer.name);
        if (ignored.size() > kMaxIgnored) {
            ignored.RemoveAt(0, ignored.size() - kMaxIgnored);
        }
        clConfig::Get().Write(kIgnored, ignored);
        clGetManager()->SetStatusMessage(
            _("Ignored. You can still add the library with the light bulb, or with Build > Add Library"), 8);
    } else {
        switch (offer.action) {
        case Action::kAddLibrary:
            clAddLibraryDlg::Open(
                parent,
                offer.name,
                offer.library,
                offer.library.empty() ? clAddLibraryDlg::Mode::kNormal : clAddLibraryDlg::Mode::kStart);
            break;
        case Action::kShowLibrary:
            clAddLibraryDlg::Open(parent, offer.name, offer.library);
            break;
        case Action::kAddCrate:
            clAddCrateDlg::Open(parent, offer.name, clAddCrateDlg::Mode::kStart);
            break;
        case Action::kAddPython:
            clAddPythonDlg::Open(parent, offer.name);
            break;
        case Action::kBuild:
            clStartPanel::RunCommand("build_active_project");
            break;
        case Action::kNone:
            break;
        }
    }
    // The button had the focus, and the bar can go away
    if (IEditor* editor = clGetManager()->GetActiveEditor(); editor && event.GetId() == wxID_IGNORE) {
        editor->SetActive();
    }
    m_timer.StartOnce(1);
}
