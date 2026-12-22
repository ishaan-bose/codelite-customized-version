// The parts of LSP::Manager that keep the editor and clangd up to date without an action of the user: the inlay hints,
// and the changes on the disk
#include "EditorView/InlayHintsView.hpp"
#include "LSPManager.hpp"
#include "globals.h"
#include "imanager.h"
#include "macros.h"

#include <algorithm>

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

void Manager::OnClangdTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    CHECK_COND_RET(!m_shutdown_in_progress);

    auto iter = std::ranges::find_if(
        m_servers, [](const auto& entry) { return entry.second->IsClangd() && entry.second->IsInitialized(); });
    if (iter == m_servers.end()) {
        return;
    }
    auto server = iter->second;

    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    std::erase_if(
        editors, [&server](IEditor* editor) { return editor->IsRemoteFile() || !server->CanHandle(*editor); });
    if (editors.empty()) {
        return;
    }

    std::set<std::filesystem::path> folders;
    for (const IEditor* editor : editors) {
        folders.insert(std::filesystem::path{editor->GetFileName().GetPath().ToStdWstring()});
    }
    if (m_clangdConfig.Check(folders, std::filesystem::path{server->GetCompileCommandsDir().ToStdWstring()})) {
        // clangd finds a new file only after 30 seconds, and it keeps the old errors until the next edit
        LSP_DEBUG() << "The compile settings were changed. Restarting" << server->GetName() << endl;
        clGetManager()->SetStatusMessage(_("The compile settings were changed, reading the code again"), 3);
        RestartServer(server->GetName());
        return;
    }

    // The missing header can appear at any time: created here, by a build, or by git
    if (HasMissingInclude()) {
        server->CheckFilesOnDisk(*editors.front());
    }
}

void Manager::OnAppActivated(wxActivateEvent& event)
{
    event.Skip();
    if (!event.GetActive() || m_shutdown_in_progress) {
        return;
    }
    // Another program can have changed the headers
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (editor && !editor->IsRemoteFile()) {
        if (auto server = GetServerForEditor(*editor)) {
            server->CheckFilesOnDisk(*editor);
        }
    }
}
} // namespace LSP
