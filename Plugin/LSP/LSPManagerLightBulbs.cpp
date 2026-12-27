// The parts of LSP::Manager that show a light bulb in the margin when there are code actions: a filled one in each line
// with a problem that a language server can fix, and an empty one in the line of the caret for everything else
#include "LSPManager.hpp"
#include "RustAnalyzer.hpp"
#include "cl_config.h"
#include "globals.h"
#include "imanager.h"
#include "macros.h"

#include <algorithm>
#include <cstdlib>

namespace LSP
{
namespace
{
/// Each problem is a question to the server, so do not ask about thousands of them
constexpr size_t kMaxQuestions = 40;
/// Show what is known when a server does not answer: about 3 seconds
constexpr int kMaxTicks = 10;

bool IsEnabled() { return clConfig::Get().Read(kConfigShowLightBulbs, true); }
} // namespace

bool Manager::HasCodeActions(IEditor* editor) const
{
    const auto servers = const_cast<Manager*>(this)->GetServersForEditor(*editor);
    return std::ranges::any_of(
        servers, [](const auto& server) { return server->IsInitialized() && server->IsCodeActionSupported(); });
}

void Manager::OnLightBulbTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_shutdown_in_progress || !wxTheApp->IsActive()) {
        return;
    }
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (!editor) {
        return;
    }
    if (!m_bulbs.questions.empty() && ++m_bulbs.ticks > kMaxTicks) {
        m_bulbs.questions.clear();
        ShowFixBulbs();
    }

    // Wait until the user stops typing or moving
    auto ctrl = editor->GetCtrl();
    const wxString path = editor->GetRemotePathOrLocal();
    const std::pair caret{ctrl->GetSelectionStart(), ctrl->GetSelectionEnd()};
    if (path != m_bulbs.caret_path || caret != m_bulbs.caret ||
        editor->GetModificationCount() != m_bulbs.caret_modification_count) {
        const int line = ctrl->GetCurrentLine();
        if (path != m_bulbs.caret_path || line != m_bulbs.caret_line) {
            if (IEditor* old = FindEditor(m_bulbs.caret_path)) {
                old->ShowCaretBulb(wxNOT_FOUND);
            }
        }
        m_bulbs.caret_path = path;
        m_bulbs.caret = caret;
        m_bulbs.caret_line = line;
        m_bulbs.caret_modification_count = editor->GetModificationCount();
        m_bulbs.is_caret_asked = false;
        m_bulbs.has_caret_actions = false;
        m_bulbs.caret_questions.clear();
        return;
    }

    if (!HasCodeActions(editor)) {
        return; // the server can still be starting
    }
    if (m_bulbs.questions.empty() && m_bulbs.new_problems.erase(path) > 0) {
        AskForFixes(editor);
    }
    if (!m_bulbs.is_caret_asked) {
        m_bulbs.is_caret_asked = true;
        AskForCaretActions(editor);
    }
}

void Manager::AskForFixes(IEditor* editor)
{
    m_bulbs.path = editor->GetRemotePathOrLocal();
    m_bulbs.modification_count = editor->GetModificationCount();
    m_bulbs.questions.clear();
    m_bulbs.lines.clear();
    m_bulbs.ticks = 0;

    const auto iter = m_diagnostics.find(m_bulbs.path);
    std::vector<LSP::Diagnostic> problems;
    if (IsEnabled() && iter != m_diagnostics.end()) {
        problems = iter->second;
    }
    // The visible ones first
    auto ctrl = editor->GetCtrl();
    const int center = ctrl->DocLineFromVisible(ctrl->GetFirstVisibleLine() + ctrl->LinesOnScreen() / 2);
    std::ranges::stable_sort(problems, {}, [center](const LSP::Diagnostic& diagnostic) {
        return std::abs(diagnostic.GetRange().GetStart().GetLine() - center);
    });

    wxArrayString only;
    only.Add("quickfix");
    const auto servers = GetServersForEditor(*editor);
    for (const auto& diagnostic : problems) {
        if (m_bulbs.questions.size() >= kMaxQuestions) {
            break;
        }
        const int line = diagnostic.GetRange().GetStart().GetLine();
        if (!GetMissingHeader(diagnostic).empty() || !GetMissingCrate(diagnostic).empty()) {
            m_bulbs.lines.insert(line); // CodeLite can look for the library
            continue;
        }
        for (const auto& server : servers) {
            if (!server->IsInitialized() || !server->IsCodeActionSupported()) {
                continue;
            }
            const auto ask = [&](const LSP::Range& range, const std::vector<LSP::Diagnostic>& diags) {
                m_bulbs.questions.emplace(++m_bulbs.last_id, line);
                server->SendCodeActionRequest(*editor, range, diags, only, m_bulbs.last_id);
            };
            ask(diagnostic.GetRange(), {diagnostic});
            if (server->GetName() == RustAnalyzer::NAME) {
                // Its fix can be at another place, see RequestCodeActions()
                for (const auto& related : GetRelatedRanges(diagnostic, m_bulbs.path)) {
                    ask(related, {});
                }
            }
        }
    }
    if (m_bulbs.questions.empty()) {
        ShowFixBulbs();
    }
}

void Manager::AskForCaretActions(IEditor* editor)
{
    if (!IsEnabled()) {
        return;
    }
    const auto [start, end] = m_bulbs.caret;
    auto ctrl = editor->GetCtrl();
    const LSP::Range range{LSP::Position{ctrl->LineFromPosition(start), editor->GetColumnInChars(start)},
                           LSP::Position{ctrl->LineFromPosition(end), editor->GetColumnInChars(end)}};
    for (const auto& server : GetServersForEditor(*editor)) {
        if (server->IsInitialized() && server->IsCodeActionSupported()) {
            m_bulbs.caret_questions.insert(++m_bulbs.last_id);
            server->SendCodeActionRequest(*editor, range, {}, {}, m_bulbs.last_id);
        }
    }
}

void Manager::OnLightBulbActions(LSPEvent& event)
{
    const auto& actions = event.GetCodeActions();
    if (m_bulbs.caret_questions.erase(event.GetInt()) > 0) {
        // Actions for the whole file are possible in every line: they are not worth a bulb
        const bool is_useful = std::ranges::any_of(actions, [](const LSP::CodeAction& action) {
            return !action.IsDisabled() && !action.GetKind().StartsWith("source");
        });
        m_bulbs.has_caret_actions |= is_useful;
        IEditor* editor = FindEditor(m_bulbs.caret_path);
        if ((is_useful || m_bulbs.caret_questions.empty()) && editor &&
            editor->GetModificationCount() == m_bulbs.caret_modification_count &&
            editor->GetCtrl()->GetCurrentLine() == m_bulbs.caret_line) {
            // The bulb of another place in the same line can still be there
            editor->ShowCaretBulb(m_bulbs.has_caret_actions ? m_bulbs.caret_line : wxNOT_FOUND);
        }
        return;
    }

    const auto question = m_bulbs.questions.find(event.GetInt());
    if (question == m_bulbs.questions.end()) {
        return; // too late
    }
    if (std::ranges::any_of(actions, [](const LSP::CodeAction& action) { return !action.IsDisabled(); })) {
        m_bulbs.lines.insert(question->second);
    }
    m_bulbs.questions.erase(question);
    if (m_bulbs.questions.empty()) {
        ShowFixBulbs();
    }
}

void Manager::ShowFixBulbs()
{
    IEditor* editor = FindEditor(m_bulbs.path);
    if (!editor) {
        return;
    }
    if (editor->GetModificationCount() == m_bulbs.modification_count) {
        editor->ShowFixBulbs(m_bulbs.lines);
    } else {
        // The lines are not right any more. Ask again
        m_bulbs.new_problems.insert(m_bulbs.path);
    }
}

void Manager::OnLightBulbClicked(clEditorEvent& event)
{
    event.Skip();
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (editor && editor->GetRemotePathOrLocal() == event.GetFileName()) {
        RequestActionsInLine(editor, event.GetLineNumber());
    }
}
} // namespace LSP
