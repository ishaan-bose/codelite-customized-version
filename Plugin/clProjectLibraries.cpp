#include "clProjectLibraries.hpp"

#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "Python/clPython.hpp"
#include "Rust/clCargo.hpp"
#include "Rust/clCargoProject.hpp"
#include "Rust/clCrates.hpp"
#include "Theme/clTheme.hpp"
#include "Xmake/clLibraryState.hpp"
#include "Xmake/clXmake.hpp"
#include "Xmake/clXmakeProject.hpp"
#include "bitmap_loader.h"
#include "clFileSystemEvent.h"
#include "clStartPanel.hpp"
#include "clSystemSettings.h"
#include "clThemedListCtrl.h"
#include "clWorkspaceEvent.hpp"
#include "clXmakeFile.hpp"
#include "cl_config.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <wx/app.h>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/wupdlock.h>
#include <wx/xrc/xmlres.h>

wxDEFINE_EVENT(wxEVT_LIBRARIES_CHANGED, clCommandEvent);

namespace
{

wxString ToWx(const std::string& text) { return wxString::FromUTF8(text); }

std::string Trim(const std::string& text)
{
    const size_t begin = text.find_first_not_of(" \t\r");
    return begin == std::string::npos ? std::string() : text.substr(begin, text.find_last_not_of(" \t\r") - begin + 1);
}

/// "a" and 'a' are a
std::string Unquote(const std::string& text)
{
    return text.size() >= 2 && (text[0] == '"' || text[0] == '\'') && text.back() == text[0]
               ? text.substr(1, text.size() - 2)
               : text;
}

/// Cut a comment, but not a # inside of a text
std::string WithoutComment(const std::string& line)
{
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        if (quote) {
            quote = line[i] == quote ? 0 : quote;
        } else if (line[i] == '"' || line[i] == '\'') {
            quote = line[i];
        } else if (line[i] == '#') {
            return line.substr(0, i);
        }
    }
    return line;
}

/// The text behind `key =` in { version = "1", features = ["a"] }
std::string GetInlineValue(const std::string& table, const std::string& key)
{
    size_t pos = 0;
    while ((pos = table.find(key, pos)) != std::string::npos) {
        const size_t before = table.find_last_not_of(" \t", pos == 0 ? 0 : pos - 1);
        const size_t equals = table.find_first_not_of(" \t", pos + key.size());
        const bool is_key = before != std::string::npos && (table[before] == '{' || table[before] == ',') &&
                            equals != std::string::npos && table[equals] == '=';
        pos += key.size();
        if (!is_key) {
            continue;
        }
        const size_t begin = table.find_first_of("\"'", equals);
        const size_t end = begin == std::string::npos ? begin : table.find(table[begin], begin + 1);
        return end == std::string::npos ? std::string() : table.substr(begin + 1, end - begin - 1);
    }
    return {};
}

/// The version of a package of Xmake, when there is only one on this computer
wxString GetXmakeVersion(const std::string& package)
{
    if (package.empty() || package.find("::") != std::string::npos) {
        return {};
    }
    const wxString folder =
        clXmake::GetGlobalFolder() + "/packages/" + wxString(wxTolower(wxUniChar(package[0]))) + "/" + ToWx(package);
    wxString version;
    wxString other;
    if (wxDirExists(folder)) {
        wxDir dir{folder};
        if (dir.IsOpened() && dir.GetFirst(&version, "", wxDIR_DIRS) && dir.GetNext(&other)) {
            return {};
        }
    }
    return version.StartsWith("v") ? version.Mid(1) : version;
}

/// The line with this text between quotes
int FindLine(const std::string& text, const std::string& word)
{
    for (const char quote : {'"', '\''}) {
        for (size_t pos = text.find(quote + word); pos != std::string::npos; pos = text.find(quote + word, pos + 1)) {
            const size_t end = pos + 1 + word.size();
            // "fmt", "fmt 11.x" and "fmt~MyGame", but not "fmtlib"
            if (end < text.size() && (text[end] == quote || text[end] == ' ' || text[end] == '~')) {
                return static_cast<int>(std::count(text.begin(), text.begin() + pos, '\n'));
            }
        }
    }
    return 0;
}
} // namespace

std::string clProjectLibraries::ReadText(const wxString& path)
{
    if (IEditor* editor = clGetManager()->FindEditor(path)) {
        return editor->GetEditorText().ToStdString(wxConvUTF8);
    }
    std::ifstream file{path.ToStdString(wxConvUTF8), std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
}

std::vector<clProjectLibraries::CargoEntry> clProjectLibraries::ParseCargoToml(const std::string& text)
{
    std::vector<CargoEntry> result;
    const auto is_table = [](const std::string& name) {
        return name == "dependencies" || name == "dev-dependencies" || name == "build-dependencies" ||
               name == "workspace.dependencies" ||
               (name.starts_with("target.") && (name.ends_with(".dependencies") || name.ends_with("-dependencies")));
    };
    enum class Part { kOther, kList, kOne } part = Part::kOther;
    int open = 0; // brackets of a list that goes on in the next lines
    int line_number = -1;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t end = std::min(text.find('\n', pos), text.size());
        const std::string line = Trim(WithoutComment(text.substr(pos, end - pos)));
        pos = end + 1;
        ++line_number;
        const bool is_inside = open > 0;
        open += static_cast<int>(std::ranges::count(line, '[') + std::ranges::count(line, '{') -
                                 std::ranges::count(line, ']') - std::ranges::count(line, '}'));
        if (line.empty() || is_inside) {
            continue;
        }
        if (line[0] == '[') {
            open = 0;
            part = Part::kOther;
            if (line.starts_with("[[") || line.back() != ']') {
                continue;
            }
            const std::string table = Trim(line.substr(1, line.size() - 2));
            const size_t dot = table.rfind('.');
            if (is_table(table)) {
                part = Part::kList;
            } else if (dot != std::string::npos && is_table(Trim(table.substr(0, dot)))) {
                part = Part::kOne; // [dependencies.serde]
                result.push_back({Unquote(Trim(table.substr(dot + 1))), {}, line_number});
            }
            continue;
        }
        const size_t equals = line.find('=');
        if (part == Part::kOther || equals == std::string::npos) {
            continue;
        }
        const std::string key = Trim(line.substr(0, equals));
        const std::string value = Trim(line.substr(equals + 1));
        if (part == Part::kOne) {
            if (key == "version") {
                result.back().version = Unquote(value);
            } else if (key == "package") {
                result.back().name = Unquote(value);
            }
            continue;
        }
        CargoEntry entry{Unquote(key), {}, line_number};
        if (const size_t dot = key.find('.'); key[0] != '"' && dot != std::string::npos) {
            // serde.workspace = true, serde.version = "1"
            entry.name = Trim(key.substr(0, dot));
            entry.version = key.substr(dot) == ".version" ? Unquote(value) : std::string();
        } else if (value.starts_with("{")) {
            entry.version = GetInlineValue(value, "version");
            if (const std::string package = GetInlineValue(value, "package"); !package.empty()) {
                entry.name = package;
            }
        } else {
            entry.version = Unquote(value);
        }
        const auto same = std::ranges::find(result, entry.name, &CargoEntry::name);
        if (same == result.end()) {
            result.push_back(entry);
        } else if (same->version.empty()) {
            same->version = entry.version;
        }
    }
    return result;
}

std::vector<clProjectLibraries::Library> clProjectLibraries::ReadPython(const wxString& project)
{
    wxString path = project + "/" + clPython::kProjectFile;
    std::vector<clPython::Requirement> entries;
    if (wxFileName::FileExists(path)) {
        entries = clPython::ParsePyproject(ReadText(path));
    } else {
        path = project + "/" + clPython::kRequirementsFile;
        if (wxFileName::FileExists(path)) {
            entries = clPython::ParseRequirements(ReadText(path));
        }
    }
    const auto installed = clPython::ReadInstalled(project);
    std::set<std::string> names;
    std::vector<Library> result;
    for (const auto& entry : entries) {
        if (!names.insert(clPython::Normalise(entry.name)).second) {
            continue;
        }
        Library item;
        item.name = ToWx(entry.name);
        item.is_python = true;
        item.file = path;
        item.line = entry.line;
        const auto found = installed.find(clPython::Normalise(entry.name));
        item.is_there = found != installed.end();
        item.version = item.is_there ? ToWx(found->second) : ToWx(entry.spec);
        result.push_back(item);
    }
    return result;
}

std::vector<clProjectLibraries::Library> clProjectLibraries::ReadXmake(const wxString& project, const std::string& text)
{
    std::vector<Library> result;
    const clXmakeFile file{text};
    const auto targets = file.GetTargets();
    std::set<std::string> lines; // two entries of the list can be the same package
    std::set<std::string> packages;
    for (const auto& library : clLibraryState::GetCatalog().GetLibraries()) {
        if (library.install != clCppLibrary::Install::kAuto ||
            std::ranges::none_of(targets, [&](const auto& target) { return file.HasLibrary(target, library); })) {
            continue;
        }
        packages.insert(library.package);
        if (!library.package.empty() && !lines.insert(clXmakeFile::GetLines(library, {}).requires_line).second) {
            continue;
        }
        Library item;
        item.name = ToWx(library.name);
        item.is_there = clLibraryState::IsInstalled(library, project);
        item.version = item.is_there ? GetXmakeVersion(library.package) : wxString();
        item.file = project + "/" + clXmake::kProjectFile;
        std::string word = library.package.empty() ? library.GetCopyFolder() : library.package;
        if (library.package.empty() && library.copy.empty() && !library.target_lines.empty()) {
            // It is only in its target, for example add_rules("yacc")
            const std::string& line = library.target_lines[0];
            const size_t start = line.find('"') + 1;
            word = line.substr(start, line.find('"', start) - start);
        }
        item.line = FindLine(text, word);
        result.push_back(item);
    }
    // The user can write names that are not in the list of CodeLite
    for (const auto& required : file.GetRequires()) {
        const std::string package = required.substr(0, required.find_first_of(" ~"));
        if (packages.insert(package).second) {
            const size_t colon = package.rfind("::");
            Library item;
            item.name = ToWx(colon == std::string::npos ? package : package.substr(colon + 2));
            item.is_known = false;
            // Only for the packages that CodeLite can find
            item.is_there = !clXmakeProject::Get().IsMissing(project, package) &&
                            ((colon != std::string::npos && !package.starts_with("vcpkg::")) ||
                             clLibraryState::IsPackageInstalled(package));
            item.version = item.is_there ? GetXmakeVersion(package) : wxString();
            item.file = project + "/" + clXmake::kProjectFile;
            item.line = FindLine(text, package);
            result.push_back(item);
        }
    }
    return result;
}

std::vector<clProjectLibraries::Library> clProjectLibraries::ReadCargo(const wxArrayString& folders)
{
    std::vector<Library> result;
    if (folders.empty()) {
        return result;
    }
    const auto locked = clCrates::ParseLock(ReadText(folders[0] + "/Cargo.lock"));
    const auto installed = clCrates::GetInstalled(clCargo::GetCargoHome());
    std::set<std::string> names;
    for (const auto& folder : folders) {
        const wxString path = folder + "/" + clCargo::kProjectFile;
        for (const auto& entry : ParseCargoToml(ReadText(path))) {
            if (!names.insert(entry.name).second) {
                continue;
            }
            Library item;
            item.name = ToWx(entry.name);
            item.is_crate = true;
            item.file = path;
            item.line = entry.line;
            item.version = ToWx(entry.version);
            // Cargo.lock has the exact version
            const auto lock = std::ranges::find(locked, entry.name, &clCrates::Locked::name);
            const auto versions = installed.find(entry.name);
            if (lock != locked.end()) {
                item.version = ToWx(lock->version);
                // A library from a folder or from git is not in the shared folder
                item.is_known = lock->is_official;
                item.is_there =
                    !lock->is_official || (versions != installed.end() && versions->second.contains(lock->version));
            } else {
                item.is_there = versions != installed.end();
            }
            result.push_back(item);
        }
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
// The panel

clLibrariesPanel::clLibrariesPanel(wxWindow* parent)
    : wxPanel(parent)
    , m_timer(this)
{
    const int gap = clTheme::Get(clThemeSize::kGap);
    const int padding = clTheme::Get(clThemeSize::kPadding);
    m_title = new wxStaticText(this, wxID_ANY, _("Libraries"));
    m_title->SetFont(m_title->GetFont().Bold());
    m_empty = new wxStaticText(this, wxID_ANY, wxEmptyString);
    m_list = new clThemedListCtrl(this);
    m_list->SetShowHeader(false);
    m_list->AppendTextColumn(_("Name"));
    m_list->AppendTextColumn(_("Version"));
    m_add = new clLinkButton(this, wxID_ANY, "plus", _("Add Library..."));
    m_add->Bind(wxEVT_BUTTON, [](wxCommandEvent&) { clStartPanel::RunCommand("add_library"); });

    SetSizer(new wxBoxSizer(wxVERTICAL));
    GetSizer()->Add(m_title, wxSizerFlags().Border(wxALL, padding));
    GetSizer()->Add(m_empty, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, padding));
    GetSizer()->Add(m_list, wxSizerFlags(1).Expand());
    GetSizer()->Add(m_add, wxSizerFlags().Expand().Border(wxALL, gap));
    Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        CallAfter(&clLibrariesPanel::UpdateEmptyText);
    });

    m_list->Bind(wxEVT_DATAVIEW_ITEM_ACTIVATED, &clLibrariesPanel::OnOpenItem, this);
    m_list->Bind(wxEVT_DATAVIEW_ITEM_CONTEXT_MENU, &clLibrariesPanel::OnItemMenu, this);
    Bind(wxEVT_TIMER, &clLibrariesPanel::OnTimer, this, m_timer.GetId());

    auto* notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_LIBRARIES_CHANGED, &clLibrariesPanel::OnChanged<clCommandEvent>, this);
    notifier->Bind(wxEVT_FILE_SAVED, &clLibrariesPanel::OnChanged<clCommandEvent>, this);
    notifier->Bind(wxEVT_BUILD_ENDED, &clLibrariesPanel::OnChanged<clBuildEvent>, this);
    notifier->Bind(wxEVT_WORKSPACE_LOADED, &clLibrariesPanel::OnChanged<clWorkspaceEvent>, this);
    notifier->Bind(wxEVT_WORKSPACE_CLOSED, &clLibrariesPanel::OnChanged<clWorkspaceEvent>, this);
    notifier->Bind(wxEVT_FILE_CREATED, &clLibrariesPanel::OnChanged<clFileSystemEvent>, this);
    notifier->Bind(wxEVT_FILE_DELETED, &clLibrariesPanel::OnChanged<clFileSystemEvent>, this);
    notifier->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &clLibrariesPanel::OnChanged<wxCommandEvent>, this);
    wxTheApp->Bind(wxEVT_ACTIVATE_APP, &clLibrariesPanel::OnChanged<wxActivateEvent>, this);
    notifier->Bind(wxEVT_BITMAPS_UPDATED, &clLibrariesPanel::OnThemeChanged, this);
    UpdateHeader();
    m_timer.StartOnce(kUpdateDelay);
}

clLibrariesPanel::~clLibrariesPanel()
{
    auto* notifier = EventNotifier::Get();
    notifier->Unbind(wxEVT_LIBRARIES_CHANGED, &clLibrariesPanel::OnChanged<clCommandEvent>, this);
    notifier->Unbind(wxEVT_FILE_SAVED, &clLibrariesPanel::OnChanged<clCommandEvent>, this);
    notifier->Unbind(wxEVT_BUILD_ENDED, &clLibrariesPanel::OnChanged<clBuildEvent>, this);
    notifier->Unbind(wxEVT_WORKSPACE_LOADED, &clLibrariesPanel::OnChanged<clWorkspaceEvent>, this);
    notifier->Unbind(wxEVT_WORKSPACE_CLOSED, &clLibrariesPanel::OnChanged<clWorkspaceEvent>, this);
    notifier->Unbind(wxEVT_FILE_CREATED, &clLibrariesPanel::OnChanged<clFileSystemEvent>, this);
    notifier->Unbind(wxEVT_FILE_DELETED, &clLibrariesPanel::OnChanged<clFileSystemEvent>, this);
    notifier->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &clLibrariesPanel::OnChanged<wxCommandEvent>, this);
    wxTheApp->Unbind(wxEVT_ACTIVATE_APP, &clLibrariesPanel::OnChanged<wxActivateEvent>, this);
    notifier->Unbind(wxEVT_BITMAPS_UPDATED, &clLibrariesPanel::OnThemeChanged, this);
}

void clLibrariesPanel::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    UpdateLibraries();
}

std::vector<clProjectLibraries::Library> clLibrariesPanel::Read(bool& has_project) const
{
    has_project = false;
    std::vector<clProjectLibraries::Library> result;
    // A folder can hold several projects: the one of the open file, as in the "Add Library" window. That window also
    // works for a file alone, without an open folder
    const auto& workspace = clFileSystemWorkspace::Get();
    const wxString top = workspace.IsOpen() ? workspace.GetDir() : wxString();
    IEditor* editor = clGetManager()->GetActiveEditor();
    const wxString file = editor && !editor->IsRemoteFile() ? editor->GetFileName().GetFullPath() : wxString();

    wxString xmake = file.empty() ? wxString() : clXmake::FindProject(file, top);
    if (xmake.empty() && !top.empty() && clXmake::IsProject(top)) {
        xmake = top;
    }
    if (!xmake.empty()) {
        has_project = true;
        result =
            clProjectLibraries::ReadXmake(xmake, clProjectLibraries::ReadText(xmake + "/" + clXmake::kProjectFile));
    }

    wxString python = file.empty() ? wxString() : clPython::FindProject(file, top);
    if (python.empty() && !top.empty() && clPython::IsProject(top)) {
        python = top;
    }
    if (!python.empty()) {
        has_project = true;
        const auto libraries = clProjectLibraries::ReadPython(python);
        result.insert(result.end(), libraries.begin(), libraries.end());
    }

    wxString cargo = file.empty() ? wxString() : clCargo::FindProject(file, top);
    if (cargo.empty() && !top.empty() && clCargo::IsProject(top)) {
        cargo = top;
    }
    if (!cargo.empty()) {
        has_project = true;
        wxArrayString folders;
        const auto& info = clCargoProject::Get().GetInfo();
        if (info && !info->workspace_root.empty()) {
            folders.Add(info->workspace_root);
            for (const auto& member : info->members) {
                if (folders.Index(member) == wxNOT_FOUND) {
                    folders.Add(member);
                }
            }
        }
        if (folders.Index(cargo) == wxNOT_FOUND) {
            folders.Add(cargo);
        }
        auto crates = clProjectLibraries::ReadCargo(folders);
        if (info) {
            // Cargo knows better: it does not need the libraries for other systems, and the optional ones
            const auto& missing = clCargoProject::Get().GetMissing();
            for (auto& crate : crates) {
                crate.is_there |= missing.Index(crate.name) == wxNOT_FOUND;
            }
        }
        result.insert(result.end(), crates.begin(), crates.end());
    }
    return result;
}

void clLibrariesPanel::UpdateLibraries()
{
    bool has_project = false;
    const auto libraries = Read(has_project);
    if (libraries == m_libraries && has_project == m_has_project) {
        return;
    }
    wxWindowUpdateLocker locker{this};
    const wxString selected = GetSelection() ? GetSelection()->name : wxString();
    m_libraries = libraries;
    m_list->DeleteAllItems();
    for (size_t i = 0; i < m_libraries.size(); ++i) {
        const auto& library = m_libraries[i];
        wxVector<wxVariant> row;
        row.push_back(library.name);
        row.push_back(library.is_there ? library.version : _("not downloaded yet"));
        const wxDataViewItem item = m_list->AppendItem(row, i);
        m_list->SetItemTextColour(
            item, clTheme::Get(library.is_there ? clThemeColour::kDimText : clThemeColour::kWarning), 1);
        if (library.name == selected) {
            m_list->Select(item);
        }
    }
    m_has_project = has_project;
    UpdateHeader();
}

void clLibrariesPanel::UpdateHeader()
{
    m_title->SetLabel(m_libraries.empty()
                          ? _("Libraries")
                          : wxString::Format(_("Libraries (%d)"), static_cast<int>(m_libraries.size())));
    m_empty->SetForegroundColour(clTheme::Get(clThemeColour::kDimText));
    m_empty->Show(m_libraries.empty());
    m_list->Show(!m_libraries.empty());
    m_add->Show(m_has_project);
    UpdateEmptyText();
    Layout();
}

void clLibrariesPanel::UpdateEmptyText()
{
    // The panel can be narrower than the text, above all at a large zoom. As in clStartPanel
    const int padding = 2 * clTheme::Get(clThemeSize::kPadding);
    const int width = std::clamp(GetClientSize().x - padding, clTheme::Scale(80), clTheme::Scale(220));
    m_empty->SetLabel(m_has_project ? _("This project has no libraries yet.")
                                    : _("The libraries of a project are listed here. Open a C++ (Xmake), Rust or "
                                        "Python project, or a file of one."));
    // wxWidgets 3.3.2 does nothing for a width that it had before, also when the text is new
    m_empty->Wrap(-1);
    m_empty->Wrap(width);
    m_empty->InvalidateBestSize();
    Layout();
}

void clLibrariesPanel::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    // The colours are also in the rows
    m_libraries.clear();
    CallAfter(&clLibrariesPanel::UpdateLibraries);
}

const clProjectLibraries::Library* clLibrariesPanel::GetSelection() const
{
    const int row = m_list->GetSelectedRow();
    return row == wxNOT_FOUND || row >= static_cast<int>(m_libraries.size()) ? nullptr : &m_libraries[row];
}

void clLibrariesPanel::OnOpenItem(wxDataViewEvent& event)
{
    wxUnusedVar(event);
    if (const auto* library = GetSelection()) {
        if (library->is_known) {
            ShowDetails(*library);
        } else {
            GoToLine(*library);
        }
    }
}

void clLibrariesPanel::OnItemMenu(wxDataViewEvent& event)
{
    if (event.GetItem().IsOk()) {
        m_list->Select(event.GetItem());
    }
    if (!GetSelection()) {
        return;
    }
    const auto library = *GetSelection(); // the list can change while the menu is open
    enum { kDetails = 1, kLine, kAdd };
    wxMenu menu;
    menu.Append(kDetails, _("Show Details"))->Enable(library.is_known);
    menu.Append(kLine, wxString::Format(_("Go to Its Line in %s"), wxFileName(library.file).GetFullName()));
    menu.AppendSeparator();
    menu.Append(kAdd, _("Add Library..."));
    switch (m_list->GetPopupMenuSelectionFromUser(menu)) {
    case kDetails:
        ShowDetails(library);
        break;
    case kLine:
        GoToLine(library);
        break;
    case kAdd:
        clStartPanel::RunCommand("add_library");
        break;
    default:
        break;
    }
}

void clLibrariesPanel::ShowDetails(const clProjectLibraries::Library& library)
{
    wxCommandEvent event{wxEVT_MENU,
                         library.is_crate    ? XRCID("show_crate")
                         : library.is_python ? XRCID("add_pypi")
                                             : XRCID("show_library")};
    event.SetString(library.name);
    EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
}

void clLibrariesPanel::GoToLine(const clProjectLibraries::Library& library)
{
    if (IEditor* editor = clGetManager()->OpenFile(library.file)) {
        auto ctrl = editor->GetCtrl();
        const int line = std::min(library.line, ctrl->GetLineCount() - 1);
        ctrl->EnsureVisibleEnforcePolicy(line);
        ctrl->GotoLine(line);
        editor->SetActive();
    }
}
