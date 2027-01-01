// The parts of LSP::Manager that keep the editor and clangd up to date without an action of the user: the inlay hints,
// and the changes on the disk
#include "ClangdChecks.hpp"
#include "EditorView/InlayHintsView.hpp"
#include "HeaderIncludes.hpp"
#include "LSPManager.hpp"
#include "Rust/clCrates.hpp"
#include "StringUtils.h"
#include "clWorkspaceManager.h"
#include "fileextmanager.h"
#include "globals.h"
#include "imanager.h"
#include "macros.h"

#include <algorithm>
#include <wx/dialog.h>
#include <wx/regex.h>

namespace LSP
{
void Manager::RequestInlayHints(IEditor* editor)
{
    // Do not slow down the editor with huge generated files
    constexpr int kMaxDocumentLength = 2 * 1024 * 1024;

    CHECK_PTR_RET(editor);
    if (!InlayHintsView::IsEnabled() || editor->GetCtrl()->GetLength() > kMaxDocumentLength) {
        return;
    }
    if (auto server = GetServerForEditor(*editor)) {
        server->SendInlayHintRequest(*editor);
    }
}

void Manager::OnInlayHints(LSPEvent& event)
{
    event.Skip();
    IEditor* editor = FindEditor(event.GetFileName());
    // Drop the reply when the text changed since the request: the editor asks again
    if (editor && InlayHintsView::IsEnabled() && editor->GetModificationCount() == event.GetModificationCount()) {
        InlayHintsView::Show(editor->GetCtrl(), event.GetInlayHints());
    }
}

void Manager::OnToggleInlayHints(wxCommandEvent& event)
{
    wxUnusedVar(event);
    const bool enabled = !InlayHintsView::IsEnabled();
    InlayHintsView::SetEnabled(enabled);

    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        if (enabled) {
            RequestInlayHints(editor);
        } else {
            InlayHintsView::Clear(editor->GetCtrl());
        }
    }
}

void Manager::OnToggleInlayHintsUI(wxUpdateUIEvent& event) { event.Check(InlayHintsView::IsEnabled()); }

bool Manager::HasMissingInclude() const
{
    return std::ranges::any_of(m_diagnostics, [](const auto& entry) {
        return std::ranges::any_of(entry.second, [](const LSP::Diagnostic& diagnostic) {
            return diagnostic.GetMessage().Contains("file not found");
        });
    });
}

std::vector<wxString> Manager::FindProjectIncludes(IEditor* editor, const LSP::Diagnostic& diagnostic) const
{
    const wxString file = editor->GetRemotePathOrLocal();
    // rust-analyzer and basedpyright offer the imports of the whole project themselves
    if (!FileExtManager::IsCxxFile(file) || editor->IsRemoteFile()) {
        return {};
    }
    auto ctrl = editor->GetCtrl();
    const int line = diagnostic.GetRange().GetStart().GetLine();
    if (line >= ctrl->GetLineCount()) {
        return {};
    }
    const int start = std::min(
        ctrl->PositionRelativeCodeUnits(ctrl->PositionFromLine(line), diagnostic.GetRange().GetStart().GetCharacter()),
        ctrl->GetLineEndPosition(line));
    HeaderIncludes::UnknownName name;
    if (start < 0 || !HeaderIncludes::ParseMessage(
                         diagnostic.GetMessage(), ctrl->GetTextRange(start, ctrl->GetLineEndPosition(line)), &name)) {
        return {};
    }
    wxString root = wxFileName(file).GetPath();
    if (auto* workspace = clWorkspaceManager::Get().GetWorkspace()) {
        const wxString dir = wxFileName(workspace->GetFileName()).GetPath();
        if (file.StartsWith(dir)) {
            root = dir;
        }
    } else if (root == wxGetHomeDir()) {
        return {}; // a loose file: do not read all of the home folder
    }
    return HeaderIncludes::Find(root, file, ctrl->GetText(), name, line);
}

void Manager::AddInclude(IEditor* editor, const wxString& header)
{
    auto ctrl = editor->GetCtrl();
    const int line = HeaderIncludes::GetIncludeLine(ctrl->GetText());
    const wxString eol = ctrl->GetEOLMode() == wxSTC_EOL_CRLF ? "\r\n" : "\n";
    wxString text = "#include \"" + header + "\"";
    const bool at_end = line >= ctrl->GetLineCount();
    const int pos = at_end ? ctrl->GetLength() : ctrl->PositionFromLine(line);
    // Not InsertText(): after it only one of several carets is left
    ctrl->SetTargetRange(pos, pos);
    ctrl->ReplaceTarget(at_end ? eol + text : text + eol);
    clGetManager()->SetStatusMessage(wxString::Format(_("Added %s"), text), 3);
}

wxString Manager::GetMissingHeader(const LSP::Diagnostic& diagnostic)
{
    // clangd: 'fmt/core.h' file not found
    static const wxRegEx message{"'([^']+)' file not found"};
    const wxString text = diagnostic.GetMessage();
    return message.Matches(text) ? message.GetMatch(text, 1) : wxString();
}

wxString Manager::GetMissingCrate(const LSP::Diagnostic& diagnostic)
{
    // rust-analyzer: unresolved extern crate, unresolved import `serde`
    // rustc: unresolved import `serde`, cannot find module or crate `rand` in this scope, can't find crate for `rand`,
    // use of unresolved module or unlinked crate `rand`, use of undeclared crate or module `rand`
    static const wxRegEx message{
        "(unresolved import|unlinked crate|crate or module|module or crate|crate for) `([^`]+)`"};
    const wxString text = diagnostic.GetMessage();
    if (!message.Matches(text)) {
        return {};
    }
    const wxString path = message.GetMatch(text, 2);
    const wxString name = path.BeforeFirst(':');
    // These are the project itself and the libraries of Rust
    static const wxArrayString known = StringUtils::BuildArgv("crate self super std core alloc proc_macro test");
    // "a::b" is a wrong name in a library that is there, or a missing library. rustc knows: "help: ... unlinked crate"
    const bool is_library = path == name || text.Contains("unlinked crate") || text.Contains("add it to your");
    return is_library && known.Index(name) == wxNOT_FOUND && clCrates::IsValidName(name.ToStdString(wxConvUTF8))
               ? name
               : wxString();
}

wxString Manager::GetMissingModule(const LSP::Diagnostic& diagnostic)
{
    // basedpyright: Import "cv2" could not be resolved
    static const wxRegEx message{"Import \"([A-Za-z_][A-Za-z0-9_.]*)\" could not be resolved"};
    const wxString text = diagnostic.GetMessage();
    return message.Matches(text) ? message.GetMatch(text, 1).BeforeFirst('.') : wxString();
}

std::vector<Manager::MissingLibrary> Manager::GetMissingLibraries(const wxString& filepath) const
{
    std::vector<MissingLibrary> result;
    const auto iter = m_diagnostics.find(filepath);
    if (iter == m_diagnostics.end()) {
        return result;
    }
    for (const auto& diagnostic : iter->second) {
        MissingLibrary missing;
        missing.line = diagnostic.GetRange().GetStart().GetLine();
        missing.name = GetMissingHeader(diagnostic);
        if (missing.name.empty()) {
            missing.name = GetMissingCrate(diagnostic);
            missing.is_crate = true;
        }
        if (missing.name.empty()) {
            missing.name = GetMissingModule(diagnostic);
            missing.is_crate = false;
            missing.is_python = true;
        }
        const bool is_known =
            std::ranges::any_of(result, [&missing](const auto& other) { return other.name == missing.name; });
        if (!missing.name.empty() && !is_known) {
            result.push_back(missing);
        }
    }
    std::ranges::stable_sort(result, {}, &MissingLibrary::line);
    return result;
}

wxString Manager::GetMissingHeader(const wxString& filepath, int line) const
{
    auto iter = m_diagnostics.find(filepath);
    if (iter != m_diagnostics.end()) {
        for (const auto& diagnostic : iter->second) {
            if (diagnostic.GetRange().GetStart().GetLine() == line) {
                if (const wxString header = GetMissingHeader(diagnostic); !header.empty()) {
                    return header;
                }
            }
        }
    }
    return wxEmptyString;
}

void Manager::OnClangdTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    CHECK_COND_RET(!m_shutdown_in_progress);

    // Do not start a server again while the user works in a dialog, for example a list of quick fixes or "Rename
    // Symbol"
    for (wxWindow* window : wxTopLevelWindows) {
        auto dialog = dynamic_cast<wxDialog*>(window);
        if (dialog && dialog->IsModal()) {
            return;
        }
    }

    // A clangd that crashed too often is not running: new compile settings can repair it
    auto iter = std::ranges::find_if(m_servers, [this](const auto& entry) {
        return entry.second->IsClangd() && (entry.second->IsInitialized() ||
                                            (!entry.second->IsRunning() && m_restartCounters.contains(entry.first)));
    });
    if (iter == m_servers.end()) {
        return;
    }
    auto server = iter->second;

    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    std::erase_if(editors, [&server](IEditor* editor) {
        return editor->IsRemoteFile() || !server->IsLanguageSupported(LanguageServerProtocol::GetLanguageId(*editor));
    });
    if (editors.empty()) {
        return;
    }

    std::set<std::filesystem::path> folders;
    for (const IEditor* editor : editors) {
        folders.insert(std::filesystem::path{editor->GetFileName().GetPath().ToStdWstring()});
    }
    if (m_clangdConfig.Check(folders,
                             std::filesystem::path{server->GetCompileCommandsDir().ToStdWstring()},
                             std::filesystem::path{ClangdChecks::GetUserConfigFile().ToStdWstring()})) {
        // clangd finds a new file only after 30 seconds, and it keeps the old errors until the next edit
        LSP_DEBUG() << "The compile settings were changed. Restarting" << server->GetName() << endl;
        clGetManager()->SetStatusMessage(_("The compile settings were changed, reading the code again"), 3);
        m_restartCounters.erase(server->GetName());
        RestartServer(server->GetName());
        return;
    }

    // The missing header can appear at any time: created here, by a build, or by git. A header can also be changed by a
    // command in the terminal of CodeLite. clangd does nothing when all the files are the same
    constexpr int kTicksBetweenChecks = 5;
    ++m_clangdTicks;
    if (HasMissingInclude() || (m_clangdTicks % kTicksBetweenChecks == 0 && wxTheApp->IsActive())) {
        CheckFilesOnDisk();
    }
}

void Manager::CheckFilesOnDisk()
{
    if (m_shutdown_in_progress || m_remoteHelper->IsRemoteWorkspaceOpened()) {
        return;
    }
    for (const auto& [_, server] : m_servers) {
        server->CheckFilesOnDisk();
    }
}

void Manager::OnAppActivated(wxActivateEvent& event)
{
    event.Skip();
    if (event.GetActive()) {
        // Another program can have changed the headers
        CheckFilesOnDisk();
    }
}

void Manager::OnFileMoved(clFileSystemEvent& event)
{
    event.Skip();
    // The tabs get their new path in another handler of this event
    CallAfter(&Manager::OpenMovedFiles, event.GetNewpath());
}

void Manager::OpenMovedFiles(const wxString& new_path)
{
    CHECK_COND_RET(!m_shutdown_in_progress);
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        const wxString path = editor->GetFileName().GetFullPath();
        if (editor->IsRemoteFile() || (path != new_path && !path.StartsWith(new_path + wxFILE_SEP_PATH))) {
            continue;
        }
        // The marks of the old file. The servers find the problems again
        if (!m_diagnostics.contains(editor->GetRemotePathOrLocal())) {
            editor->DelAllCompilerMarkers();
            ShowUnusedCode(editor);
        }
        const bool is_active = editor == clGetManager()->GetActiveEditor();
        if (is_active) {
            UpdateNavigationBar();
            StartServersForEditor(editor);
        }
        for (const auto& [_, server] : m_servers) {
            if (is_active) {
                server->OpenEditor(*editor);
            } else {
                server->SyncEditor(*editor);
            }
        }
    }
}
} // namespace LSP
