#include "LSP/LSPManager.hpp"

#include "BlockTimer.hpp"
#include "ClangdChecks.hpp"
#include "EditorView/clPeekView.hpp"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "FileSystemWorkspace/clFileSystemWorkspaceView.hpp"
#include "LSP/DiagnosticsData.hpp"
#include "LSP/LSPEvent.h"
#include "LSP/PythonTools.hpp"
#include "LSP/RustAnalyzer.hpp"
#include "LSPOutlineViewDlg.h"
#include "LanguageServerConfig.h"
#include "Problems/ErrorText.hpp"
#include "Python/clPython.hpp"
#include "Rust/clCargoProject.hpp"
#include "StringUtils.h"
#include "clEditorBar.h"
#include "clEditorStateLocker.h"
#include "clProcessLock.hpp"
#include "clSTCHelper.hpp"
#include "clSelectSymbolDialog.h"
#include "clWorkspaceManager.h"
#include "cl_calltip.h"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "clangd/CompileCommandsGenerator.h"
#include "codelite_events.h"
#include "ctags_manager.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "lexer_configuration.h"
#include "macromanager.h"
#include "macros.h"
#include "wxCodeCompletionBoxManager.h"
#if USE_SFTP
#include "clSFTPManager.hpp"
#endif

#include "assistant/common/magic_enum.hpp"

#include <algorithm>
#include <optional>
#include <thread>
#include <tuple>
#include <wx/app.h>
#include <wx/arrstr.h>
#include <wx/choicdlg.h>
#include <wx/menu.h>
#include <wx/regex.h>
#include <wx/stc/stc.h>
#include <wx/wupdlock.h>
#ifdef __WXGTK__
#include <gtk/gtk.h>
#endif

namespace LSP
{

namespace
{
constexpr int kLightBulbInterval = 300;

struct SymbolClientData : public wxClientData {
    SymbolClientData(const LSP::Location& loc) { location = loc; }
    LSP::Location location;
};

/// The first line and the last line of the function around `line`. Blocks that only hold other functions (a class, a
/// namespace) do not count. Returns the whole document when there is no function
std::pair<int, int> GetFunctionLines(wxStyledTextCtrl* ctrl, int line)
{
    static const wxRegEx re_container(
        "(^|[^a-zA-Z0-9_])(namespace|class|struct|union|extern|impl|trait|mod)[^a-zA-Z0-9_]");
    std::pair<int, int> result{0, ctrl->GetLineCount() - 1};
    for (int parent = ctrl->GetFoldParent(line); parent != wxNOT_FOUND; parent = ctrl->GetFoldParent(parent)) {
        // The brace can be alone on its line
        int header = parent;
        if (header > 0 && ctrl->GetLine(header).Trim().Trim(false) == "{") {
            --header;
        }
        if (!re_container.Matches(ctrl->GetLine(header))) {
            result = {header, ctrl->GetLastChild(parent, -1)};
        }
    }
    return result;
}

/// Find the word at the caret in the code around it, but not in comments, strings and keywords.
/// `known_ranges` are the uses that the server found: one of them outside of the function means that the symbol is not
/// local, and then the whole document is searched
std::vector<std::pair<int, int>> FindSameWord(wxStyledTextCtrl* ctrl,
                                              const std::vector<std::pair<int, int>>& known_ranges)
{
    constexpr size_t kMaxResults = 1000;
    const int caret = ctrl->GetCurrentPos();
    const int word_start = ctrl->WordStartPosition(caret, true);
    const int word_end = ctrl->WordEndPosition(caret, true);
    const wxString word = ctrl->GetTextRange(word_start, word_end);
    if (word.empty() || wxIsdigit(word[0]) || clSTCHelper::IsPositionInComment(ctrl, word_start)) {
        return {};
    }

    // The semantic highlight gives sub styles to the names that the server knows
    auto get_style = [ctrl](int pos) { return ctrl->GetStyleFromSubStyle(ctrl->GetStyleAt(pos)); };
    const int style = get_style(word_start);
    if (ctrl->GetLexer() == wxSTC_LEX_CPP && style != wxSTC_C_IDENTIFIER && style != wxSTC_C_WORD2 &&
        style != wxSTC_C_GLOBALCLASS) {
        return {};
    }

    const auto [first_line, last_line] = GetFunctionLines(ctrl, ctrl->LineFromPosition(caret));
    int from = ctrl->PositionFromLine(first_line);
    int to = ctrl->GetLineEndPosition(last_line);
    if (std::any_of(known_ranges.begin(), known_ranges.end(), [from, to](const auto& range) {
            return range.first < from || range.second > to;
        })) {
        from = 0;
        to = ctrl->GetLength();
    }

    std::vector<std::pair<int, int>> matches;
    while (matches.size() < kMaxResults) {
        int match_end = wxNOT_FOUND;
        const int match = ctrl->FindText(from, to, word, wxSTC_FIND_WHOLEWORD | wxSTC_FIND_MATCHCASE, &match_end);
        if (match == wxNOT_FOUND || match_end <= match) {
            break;
        }
        if (get_style(match) == style) {
            matches.emplace_back(match, match_end);
        }
        from = match_end;
    }
    return matches;
}

bool compare_file_name(const wxString& a, const wxString& b)
{
#ifdef __WXMSW__
    return a.CmpNoCase(b) == 0;
#else
    return a.Cmp(b) == 0;
#endif
}

// JSON config helpers
JSONItem json_get_server_config(JSON* root, const wxString& server_name)
{
    auto json = root->toElement();
    if (!json.hasNamedObject("servers")) {
        return JSONItem{nullptr};
    }
    auto servers = json["servers"];
    int count = servers.arraySize();
    for (int i = 0; i < count; ++i) {
        auto server = servers[i];
        if (server["name"].toString() != server_name) {
            continue;
        }
        return server;
    }
    return JSONItem{nullptr};
}

wxString json_get_server_config_command(JSON* root, const wxString& server_name)
{
    auto json = json_get_server_config(root, server_name);
    if (!json.isOk()) {
        return wxEmptyString;
    }
    return json["command"].toString();
}

wxArrayString json_get_server_config_command_array(JSON* root, const wxString& server_name)
{
    auto json = json_get_server_config(root, server_name);
    if (!json.isOk()) {
        return {};
    }

    if (json.hasNamedObject("command") && json["command"].isArray()) {
        return json["command"].toArrayString();
    }
    return {};
}

wxString json_get_server_config_working_directory(JSON* root, const wxString& server_name)
{
    auto json = json_get_server_config(root, server_name);
    if (!json.isOk()) {
        return wxEmptyString;
    }
    return json["working_directory"].toString();
}

clEnvList_t json_get_server_config_env(JSON* root, const wxString& server_name)
{
    auto json = json_get_server_config(root, server_name);
    if (!json.isOk()) {
        return {};
    }

    auto env = json["env"];
    int env_size = env.arraySize();
    clEnvList_t env_list;
    for (int n = 0; n < env_size; ++n) {
        auto env_entry = env[n];
        wxString env_name = env_entry["name"].toString();
        wxString env_value = env_entry["value"].toString();
        env_list.push_back({env_name, env_value});
    }
    return env_list;
}

} // namespace

Manager::Manager()
{
    EventNotifier::Get()->Bind(wxEVT_FILE_SAVED, &Manager::OnFileSaved, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_CLOSED, &Manager::OnWorkspaceClosed, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_LOADED, &Manager::OnWorkspaceOpen, this);
    EventNotifier::Get()->Bind(wxEVT_FILE_CLOSED, &Manager::OnEditorClosed, this);
    EventNotifier::Get()->Bind(wxEVT_PATH_MOVED, &Manager::OnFileMoved, this);
    EventNotifier::Get()->Bind(wxEVT_FILE_SAVEAS, &Manager::OnFileMoved, this);
    EventNotifier::Get()->Bind(wxEVT_ALL_EDITORS_CLOSED, &Manager::OnAllEditorsClosed, this);
    EventNotifier::Get()->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &Manager::OnActiveEditorChanged, this);
    EventNotifier::Get()->Bind(wxEVT_GOING_DOWN, &Manager::OnGoinDown, this);

    EventNotifier::Get()->Bind(wxEVT_COMPILE_COMMANDS_JSON_GENERATED, &Manager::OnCompileCommandsGenerated, this);
    EventNotifier::Get()->Bind(wxEVT_BUILD_ENDED, &Manager::OnBuildEnded, this);
    EventNotifier::Get()->Bind(wxEVT_OPEN_RESOURCE_SHOWING, &Manager::OnOpenResourceShowing, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_FILES_SCANNED, &Manager::OnWorkspaceScanCompleted, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_SET_DIAGNOSTICS, &Manager::OnSetDiagnostics, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_CLEAR_DIAGNOSTICS, &Manager::OnClearDiagnostics, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &Manager::OnEditorConfigChanged, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_MARGIN_CLICKED, &Manager::OnMarginClicked, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_CODE_ACTIONS, &Manager::OnCodeActionAvailable, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_CODE_ACTION_RESOLVED, &Manager::OnCodeActionResolved, this);
    m_codeActionsTimer.Bind(wxEVT_TIMER, &Manager::OnCodeActionsTimeout, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_LIGHT_BULB_CLICKED, &Manager::OnLightBulbClicked, this);
    m_bulbs.timer.Bind(wxEVT_TIMER, &Manager::OnLightBulbTimer, this);
    m_bulbs.timer.Start(kLightBulbInterval);

    Bind(wxEVT_LSP_DEFINITION, &Manager::OnSymbolFound, this);
    Bind(wxEVT_LSP_COMPLETION_READY, &Manager::OnCompletionReady, this);
    Bind(wxEVT_LSP_REPARSE_NEEDED, &Manager::OnReparseNeeded, this);
    Bind(wxEVT_LSP_RESTART_NEEDED, &Manager::OnRestartNeeded, this);
    Bind(wxEVT_LSP_INITIALIZED, &Manager::OnLSPInitialized, this);
    Bind(wxEVT_LSP_METHOD_NOT_FOUND, &Manager::OnMethodNotFound, this);
    Bind(wxEVT_LSP_SIGNATURE_HELP, &Manager::OnSignatureHelp, this);
    Bind(wxEVT_LSP_HOVER, &Manager::OnHover, this);
    Bind(wxEVT_LSP_SHOW_QUICK_OUTLINE_DLG, &Manager::OnShowQuickOutlineDlg, this);
    Bind(wxEVT_LSP_DOCUMENT_SYMBOLS_OUTLINE_VIEW, &Manager::OnOulineViewSymbols, this);
    Bind(wxEVT_LSP_DOCUMENT_SYMBOLS_FOR_HIGHLIGHT, &Manager::OnDocumentSymbolsForHighlight, this);
    Bind(wxEVT_LSP_SEMANTICS, &Manager::OnSemanticTokens, this);
    Bind(wxEVT_LSP_EDIT_FILES, &Manager::OnApplyEdits, this);
    Bind(wxEVT_LSP_ON_TYPE_FORMATTED, &Manager::OnTypeFormatted, this);
    Bind(wxEVT_LSP_DOCUMENT_LINKS, &Manager::OnDocumentLinks, this);
    Bind(wxEVT_LSP_DOCUMENT_HIGHLIGHTS, &Manager::OnDocumentHighlights, this);
    Bind(wxEVT_LSP_SELECTION_RANGES, &Manager::OnSelectionRanges, this);
    Bind(wxEVT_LSP_INLAY_HINTS, &Manager::OnInlayHints, this);
    Bind(wxEVT_LSP_PEEK_LOCATIONS, &Manager::OnPeekLocations, this);

    // Global accelerators
    wxTheApp->Bind(wxEVT_MENU, &Manager::OnFindReferences, this, XRCID("lsp_find_references"));
    wxTheApp->Bind(wxEVT_MENU, &Manager::OnRenameSymbol, this, XRCID("lsp_rename_symbol"));
    wxTheApp->Bind(wxEVT_MENU, &Manager::OnCodeActions, this, XRCID("lsp_code_actions"));
    wxTheApp->Bind(wxEVT_MENU, &Manager::OnOpenDocumentLink, this, XRCID("lsp_open_document_link"));
    wxTheApp->Bind(wxEVT_MENU, &Manager::OnExpandSelection, this, XRCID("expand_selection"));
    wxTheApp->Bind(wxEVT_MENU, &Manager::OnShrinkSelection, this, XRCID("shrink_selection"));
    wxTheApp->Bind(wxEVT_MENU, &Manager::OnPeek, this, XRCID("peek_definition"));
    wxTheApp->Bind(wxEVT_MENU, &Manager::OnPeek, this, XRCID("peek_references"));

    wxTheApp->Bind(wxEVT_MENU, &Manager::OnToggleInlayHints, this, XRCID("toggle_inlay_hints"));
    wxTheApp->Bind(wxEVT_UPDATE_UI, &Manager::OnToggleInlayHintsUI, this, XRCID("toggle_inlay_hints"));

    m_remoteHelper.reset(new CodeLiteRemoteHelper);
    EventNotifier::Get()->Bind(wxEVT_CARGO_TRUSTED, &Manager::OnCargoTrusted, this);
    EventNotifier::Get()->Bind(wxEVT_CARGO_SETUP_DONE, &Manager::OnCargoSetupDone, this);

    constexpr int kClangdTimerInterval = 2000;
    m_clangdTimer = std::make_unique<wxTimer>(this);
    Bind(wxEVT_TIMER, &Manager::OnClangdTimer, this, m_clangdTimer->GetId());
    m_clangdTimer->Start(kClangdTimerInterval);
    wxTheApp->Bind(wxEVT_ACTIVATE_APP, &Manager::OnAppActivated, this);
}

Manager::~Manager()
{
    EventNotifier::Get()->Unbind(wxEVT_FILE_SAVED, &Manager::OnFileSaved, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_CLOSED, &Manager::OnWorkspaceClosed, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_LOADED, &Manager::OnWorkspaceOpen, this);
    EventNotifier::Get()->Unbind(wxEVT_FILE_CLOSED, &Manager::OnEditorClosed, this);
    EventNotifier::Get()->Unbind(wxEVT_PATH_MOVED, &Manager::OnFileMoved, this);
    EventNotifier::Get()->Unbind(wxEVT_FILE_SAVEAS, &Manager::OnFileMoved, this);
    EventNotifier::Get()->Unbind(wxEVT_ALL_EDITORS_CLOSED, &Manager::OnAllEditorsClosed, this);
    EventNotifier::Get()->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &Manager::OnActiveEditorChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_FILES_SCANNED, &Manager::OnWorkspaceScanCompleted, this);
    EventNotifier::Get()->Unbind(wxEVT_COMPILE_COMMANDS_JSON_GENERATED, &Manager::OnCompileCommandsGenerated, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILD_ENDED, &Manager::OnBuildEnded, this);
    EventNotifier::Get()->Unbind(wxEVT_GOING_DOWN, &Manager::OnGoinDown, this);
    EventNotifier::Get()->Unbind(wxEVT_CARGO_TRUSTED, &Manager::OnCargoTrusted, this);
    EventNotifier::Get()->Unbind(wxEVT_CARGO_SETUP_DONE, &Manager::OnCargoSetupDone, this);

    EventNotifier::Get()->Unbind(wxEVT_OPEN_RESOURCE_SHOWING, &Manager::OnOpenResourceShowing, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_SET_DIAGNOSTICS, &Manager::OnSetDiagnostics, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_CLEAR_DIAGNOSTICS, &Manager::OnClearDiagnostics, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &Manager::OnEditorConfigChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_MARGIN_CLICKED, &Manager::OnMarginClicked, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_CODE_ACTIONS, &Manager::OnCodeActionAvailable, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_CODE_ACTION_RESOLVED, &Manager::OnCodeActionResolved, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_LIGHT_BULB_CLICKED, &Manager::OnLightBulbClicked, this);
    m_bulbs.timer.Stop();

    Unbind(wxEVT_LSP_SHOW_QUICK_OUTLINE_DLG, &Manager::OnShowQuickOutlineDlg, this);
    Unbind(wxEVT_LSP_DEFINITION, &Manager::OnSymbolFound, this);
    Unbind(wxEVT_LSP_COMPLETION_READY, &Manager::OnCompletionReady, this);
    Unbind(wxEVT_LSP_REPARSE_NEEDED, &Manager::OnReparseNeeded, this);
    Unbind(wxEVT_LSP_RESTART_NEEDED, &Manager::OnRestartNeeded, this);
    Unbind(wxEVT_LSP_INITIALIZED, &Manager::OnLSPInitialized, this);
    Unbind(wxEVT_LSP_METHOD_NOT_FOUND, &Manager::OnMethodNotFound, this);
    Unbind(wxEVT_LSP_SIGNATURE_HELP, &Manager::OnSignatureHelp, this);
    Unbind(wxEVT_LSP_HOVER, &Manager::OnHover, this);
    Unbind(wxEVT_LSP_DOCUMENT_SYMBOLS_OUTLINE_VIEW, &Manager::OnOulineViewSymbols, this);
    Unbind(wxEVT_LSP_SEMANTICS, &Manager::OnSemanticTokens, this);
    Unbind(wxEVT_LSP_DOCUMENT_SYMBOLS_FOR_HIGHLIGHT, &Manager::OnDocumentSymbolsForHighlight, this);
    Unbind(wxEVT_LSP_EDIT_FILES, &Manager::OnApplyEdits, this);
    Unbind(wxEVT_LSP_ON_TYPE_FORMATTED, &Manager::OnTypeFormatted, this);
    Unbind(wxEVT_LSP_DOCUMENT_LINKS, &Manager::OnDocumentLinks, this);
    Unbind(wxEVT_LSP_DOCUMENT_HIGHLIGHTS, &Manager::OnDocumentHighlights, this);
    Unbind(wxEVT_LSP_SELECTION_RANGES, &Manager::OnSelectionRanges, this);
    Unbind(wxEVT_LSP_INLAY_HINTS, &Manager::OnInlayHints, this);
    Unbind(wxEVT_LSP_PEEK_LOCATIONS, &Manager::OnPeekLocations, this);

    if (m_quick_outline_dlg) {
        m_quick_outline_dlg->Destroy();
        m_quick_outline_dlg = nullptr;
    }
}

Manager& Manager::GetInstance()
{
    static Manager manager;
    return manager;
}

void Manager::Initialise() {}

//
// Completion API.
//

void Manager::ShowOutlineView(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    auto server = GetServerForEditor(*editor);
    if (server == nullptr || !server->IsDocumentSymbolsSupported()) {
        // Let others handle this
        clCodeCompletionEvent evt{wxEVT_CC_SHOW_QUICK_OUTLINE};
        evt.SetFileName(editor->GetRemotePathOrLocal());
        EventNotifier::Get()->AddPendingEvent(evt);
        return;
    }

    auto cb = [this](std::optional<LSPEvent> event) {
        if (m_quick_outline_dlg && m_quick_outline_dlg->IsShown()) {
            // the user requested the outline more than once, and an earlier reply already showed the dialog
            return;
        }
        clGetManager()->SetStatusMessage(_("Showing outline view dialog"), 1);
        if (event.has_value()) {
            ShowQuickOutlineDialog(event.value());
        } else {
            // Not here: the server object called us, and it can be deleted while the message is open
            wxTheApp->CallAfter([]() { ::clMessageBox(_("Could not find symbols for the current editor")); });
        }
    };
    RequestSymbolsForEditor(editor, std::move(cb));
}

bool Manager::GenerateDocBlock(IEditor* editor)
{
    CHECK_PTR_RET_FALSE(editor);
    auto server = GetServerForEditor(*editor);
    if (server == nullptr || !server->SendOnTypeFormattingRequest(*editor, "\n")) {
        return false;
    }
    // the reply arrives later, see OnTypeFormatted()
    m_pendingDocBlocks[editor->GetRemotePathOrLocal()] = std::hash<wxString>{}(editor->GetEditorText());
    return true;
}

void Manager::CodeComplete(IEditor* editor, LSP::CompletionItem::eTriggerKind kind)
{
    __PERF_IF_ENABLED(BlockTimer timer{"CodeComplete"};)
    CHECK_PTR_RET(editor);

    __PERF_IF_ENABLED(BlockTimer timer_preps{"Preps"};)
    auto server = GetServerForEditor(*editor);
    auto ctrl = editor->GetCtrl();
    int curpos = ctrl->GetCurrentPos();
    auto file_path = editor->GetRemotePathOrLocal();
    __PERF_IF_ENABLED(timer_preps.Finish());

    if (server == nullptr || clSTCHelper::IsPositionInComment(ctrl, curpos)) {
        __PERF_IF_ENABLED(BlockTimer timer_word_completion{"WordCompletion"};)
        clCodeCompletionEvent evt{wxEVT_CC_CODE_COMPLETE};
        evt.SetPosition(curpos);
        evt.SetTriggerKind(kind);
        evt.SetFileName(file_path);
        if (!EventNotifier::Get()->ProcessEvent(evt)) {
            // Try simple word completion.
            wxCommandEvent wordCompleteEvent{wxEVT_MENU, XRCID("simple_word_completion")};
            EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(wordCompleteEvent);
        }
        return;
    }

    {
        __PERF_IF_ENABLED(BlockTimer timer_focus_completion{"FindFocus"};)
        if (editor->GetCtrl() != wxWindow::FindFocus()) {
            return;
        }
    }
    {
        __PERF_IF_ENABLED(BlockTimer timer_cc{"Calling Code Complete"};)
        server->CodeComplete(*editor, kind == LSP::CompletionItem::kTriggerUser);
    }
}

void Manager::ResolveCompletion(IEditor* editor, const wxString& item)
{
    CHECK_PTR_RET(editor);
    if (auto server = GetServerForEditor(*editor)) {
        server->SendCompletionResolveRequest(item);
    }
}

void Manager::FindDeclaration(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    auto server = GetServerForEditor(*editor);
    if (server == nullptr || !server->IsDeclarationSupported()) {
        clCodeCompletionEvent event_declaration(wxEVT_CC_FIND_SYMBOL_DECLARATION);
        event_declaration.SetFileName(editor->GetRemotePathOrLocal());
        EventNotifier::Get()->ProcessEvent(event_declaration);
        return;
    }

    server->FindDeclaration(*editor, false);
}

void Manager::FindImplementation(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    auto server = GetServerForEditor(*editor);
    if (server && server->IsImplementationSupported()) {
        server->FindImplementation(*editor);
        return;
    }
    clCodeCompletionEvent event_definition(wxEVT_CC_FIND_SYMBOL_DEFINITION);
    event_definition.SetFileName(editor->GetRemotePathOrLocal());
    EventNotifier::Get()->ProcessEvent(event_definition);
}

void Manager::FindSymbol(IEditor* editor)
{
    CHECK_PTR_RET(editor);

    auto server = GetServerForEditor(*editor);
    if (server == nullptr) {
        // Let others handle this
        clCodeCompletionEvent findEvent{wxEVT_CC_FIND_SYMBOL};
        findEvent.SetWord(editor->GetWordAtCaret());
        findEvent.SetPosition(editor->GetCurrentPosition());
        findEvent.SetFileName(editor->GetRemotePathOrLocal());
        EventNotifier::Get()->AddPendingEvent(findEvent);
        return;
    }

    // A document link (for example the file of an `include` statement) wins over the definition
    if (server->IsDocumentLinkSupported()) {
        int pos = editor->GetSelection().IsEmpty() ? editor->GetCurrentPosition() : editor->GetSelectionStart();
        LSP::Position position{editor->LineFromPos(pos), editor->GetColumnInChars(pos)};
        auto iter = m_documentLinks.find(editor->GetRemotePathOrLocal());
        if (iter == m_documentLinks.end() || iter->second.modification_count != editor->GetModificationCount()) {
            // The links are out of date. The reply opens the link, or goes to the definition
            if (RequestDocumentLinks(editor, position)) {
                return;
            }
        } else {
            for (const auto& link : iter->second.links) {
                if (link.Contains(position)) {
                    OpenDocumentLink(link);
                    return;
                }
            }
        }
    }

    server->FindDefinition(*editor);
}

const std::vector<LSP::DocumentLink>* Manager::GetDocumentLinks(IEditor* editor)
{
    if (editor == nullptr) {
        return nullptr;
    }
    auto server = GetServerForEditor(*editor);
    if (server == nullptr || !server->IsDocumentLinkSupported()) {
        return nullptr;
    }

    const wxString path = editor->GetRemotePathOrLocal();
    wxUint64 modification_count = editor->GetModificationCount();
    auto iter = m_documentLinks.find(path);
    if (iter != m_documentLinks.end() && iter->second.modification_count == modification_count) {
        return &iter->second.links;
    }

    // out of date: ask once per text
    auto pending = m_pendingDocumentLinks.find(path);
    if (pending == m_pendingDocumentLinks.end() || pending->second != modification_count) {
        RequestDocumentLinks(editor);
    }
    return nullptr;
}

std::optional<LSP::DocumentLink> Manager::GetDocumentLinkAt(IEditor* editor, int pos)
{
    const auto* links = GetDocumentLinks(editor);
    if (links == nullptr) {
        return std::nullopt;
    }

    LSP::Position position{editor->LineFromPos(pos), editor->GetColumnInChars(pos)};
    for (const auto& link : *links) {
        if (link.Contains(position)) {
            return link;
        }
    }
    return std::nullopt;
}

void Manager::OpenDocumentLink(const LSP::DocumentLink& link)
{
    wxString target = link.GetTarget();
    if (target.StartsWith("http://") || target.StartsWith("https://")) {
        ::wxLaunchDefaultBrowser(target);
        return;
    }

    if (!target.StartsWith("file://")) {
        LSP_WARNING() << "Can not open document link:" << target << endl;
        return;
    }

    // A file link may end with a line number: `#L12` or `#12`
    int line = 0;
    wxString fragment = target.AfterLast('#');
    if (fragment != target) {
        target = target.BeforeLast('#');
        fragment.StartsWith("L", &fragment);
        long number = 0;
        if (fragment.BeforeFirst(',').ToLong(&number) && number > 0) {
            line = number - 1;
        }
    }
    OpenLocation(LSP::Location{target, LSP::Range{LSP::Position{line, 0}, LSP::Position{line, 0}}});
}

bool Manager::RequestDocumentLinks(IEditor* editor, const std::optional<LSP::Position>& openAt)
{
    CHECK_PTR_RET_FALSE(editor);
    auto server = GetServerForEditor(*editor);
    if (server == nullptr) {
        return false;
    }
    auto modification_count = server->SendDocumentLinkRequest(*editor, openAt);
    if (!modification_count.has_value()) {
        return false;
    }
    m_pendingDocumentLinks[editor->GetRemotePathOrLocal()] = *modification_count;
    return true;
}

void Manager::OnDocumentLinks(LSPEvent& event)
{
    event.Skip();
    IEditor* editor = FindEditor(event.GetFileName());
    CHECK_PTR_RET(editor);

    const wxString path = editor->GetRemotePathOrLocal();
    auto pending = m_pendingDocumentLinks.find(path);
    if (pending != m_pendingDocumentLinks.end() && pending->second == event.GetModificationCount()) {
        m_pendingDocumentLinks.erase(pending);
    }
    m_documentLinks[path] = DocumentLinks{event.GetModificationCount(), event.GetDocumentLinks()};

    if (!event.GetOpenAt().has_value() || editor != clGetManager()->GetActiveEditor()) {
        return;
    }

    // The reply to Find Symbol: open the link at the position, else go to the definition
    if (editor->GetModificationCount() == event.GetModificationCount()) {
        for (const auto& link : event.GetDocumentLinks()) {
            if (link.Contains(*event.GetOpenAt())) {
                OpenDocumentLink(link);
                return;
            }
        }
    }

    auto server = GetServerForEditor(*editor);
    CHECK_PTR_RET(server);
    server->FindDefinition(*editor);
}

void Manager::SendChanges(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    for (const auto& [_, server] : m_servers) {
        if (server->CanHandle(*editor)) {
            server->SendChanges(*editor);
        }
    }
}

void Manager::HighlightSymbolAtCaret(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    auto server = GetServerForEditor(*editor);
    if (!server || !server->SendDocumentHighlightRequest(*editor)) {
        ShowSymbolHighlight(editor, {});
    }
}

void Manager::ClearSymbolHighlight(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    auto ctrl = editor->GetCtrl();
    for (int indicator : {INDICATOR_SYMBOL_HIGHLIGHT, INDICATOR_SYMBOL_WRITE_HIGHLIGHT}) {
        ctrl->SetIndicatorCurrent(indicator);
        ctrl->IndicatorClearRange(0, ctrl->GetLength());
    }
}

void Manager::OnDocumentHighlights(LSPEvent& event)
{
    event.Skip();
    IEditor* editor = FindEditor(event.GetFileName());
    CHECK_PTR_RET(editor);

    // Drop the reply when the text or the caret changed since the request
    auto ctrl = editor->GetCtrl();
    if (editor->GetModificationCount() != event.GetModificationCount() || ctrl->HasSelection() ||
        clSTCHelper::PositionFromLSP(ctrl, event.GetLocation().GetRange().GetStart()) != ctrl->GetCurrentPos()) {
        return;
    }
    ShowSymbolHighlight(editor, event.GetDocumentHighlights());
}

bool Manager::HasErrors(IEditor* editor) const
{
    auto iter = m_diagnostics.find(editor->GetRemotePathOrLocal());
    return iter != m_diagnostics.end() &&
           std::any_of(iter->second.begin(), iter->second.end(), [](const LSP::Diagnostic& diagnostic) {
               return diagnostic.GetSeverity() == LSP::DiagnosticSeverity::Error;
           });
}

void Manager::ShowSymbolHighlight(IEditor* editor, const std::vector<LSP::DocumentHighlight>& highlights)
{
    ClearSymbolHighlight(editor);
    auto ctrl = editor->GetCtrl();
    std::vector<std::pair<int, int>> ranges;
    for (const auto& highlight : highlights) {
        const int start = clSTCHelper::PositionFromLSP(ctrl, highlight.GetRange().GetStart());
        const int end = clSTCHelper::PositionFromLSP(ctrl, highlight.GetRange().GetEnd());
        if (end > start) {
            ctrl->SetIndicatorCurrent(highlight.IsWrite() ? INDICATOR_SYMBOL_WRITE_HIGHLIGHT
                                                          : INDICATOR_SYMBOL_HIGHLIGHT);
            ctrl->IndicatorFillRange(start, end - start);
            ranges.emplace_back(start, end);
        }
    }

    // The server skips the code next to a syntax error, so it does not know every use: add the same word there
    if (!ranges.empty() && !HasErrors(editor)) {
        return;
    }
    ctrl->SetIndicatorCurrent(INDICATOR_SYMBOL_HIGHLIGHT);
    for (const auto& [start, end] : FindSameWord(ctrl, ranges)) {
        if (std::find(ranges.begin(), ranges.end(), std::make_pair(start, end)) == ranges.end()) {
            ctrl->IndicatorFillRange(start, end - start);
        }
    }
}

bool Manager::IsSelectionStepsValid(IEditor* editor) const
{
    if (m_selectionSteps.current >= m_selectionSteps.ranges.size() ||
        m_selectionSteps.path != editor->GetRemotePathOrLocal() ||
        m_selectionSteps.modification_count != editor->GetModificationCount()) {
        return false;
    }
    const auto& [start, end] = m_selectionSteps.ranges[m_selectionSteps.current];
    return start == editor->GetSelectionStart() && end == editor->GetSelectionEnd();
}

void Manager::ExpandSelection(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    if (IsSelectionStepsValid(editor)) {
        if (m_selectionSteps.current + 1 < m_selectionSteps.ranges.size()) {
            ++m_selectionSteps.current;
            const auto& [start, end] = m_selectionSteps.ranges[m_selectionSteps.current];
            editor->GetCtrl()->SetSelection(start, end);
        }
        return;
    }

    auto server = GetServerForEditor(*editor);
    if (server == nullptr || !server->SendSelectionRangeRequest(*editor, editor->GetSelectionStart())) {
        // No server: word, line and the whole file
        StartSelectionSteps(editor, {});
    }
}

void Manager::ShrinkSelection(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    if (IsSelectionStepsValid(editor) && m_selectionSteps.current > 0) {
        --m_selectionSteps.current;
        const auto& [start, end] = m_selectionSteps.ranges[m_selectionSteps.current];
        editor->GetCtrl()->SetSelection(start, end);
    }
}

void Manager::StartSelectionSteps(IEditor* editor, const std::vector<LSP::Range>& ranges)
{
    auto ctrl = editor->GetCtrl();
    const std::pair<int, int> selection{editor->GetSelectionStart(), editor->GetSelectionEnd()};
    const int line = ctrl->LineFromPosition(selection.first);

    // The server does not always return the word
    std::vector<std::pair<int, int>> candidates{
        {ctrl->WordStartPosition(selection.first, true), ctrl->WordEndPosition(selection.first, true)}};
    for (const auto& range : ranges) {
        candidates.push_back(
            {clSTCHelper::PositionFromLSP(ctrl, range.GetStart()), clSTCHelper::PositionFromLSP(ctrl, range.GetEnd())});
    }
    if (ranges.empty()) {
        candidates.push_back({ctrl->GetLineIndentPosition(line), ctrl->GetLineEndPosition(line)});
    }
    candidates.push_back({0, ctrl->GetLength()});

    // Every step must be bigger than the one before it
    m_selectionSteps = {editor->GetRemotePathOrLocal(), editor->GetModificationCount(), {selection}, 0};
    for (const auto& candidate : candidates) {
        const auto& last = m_selectionSteps.ranges.back();
        if (candidate != last && candidate.first <= last.first && candidate.second >= last.second) {
            m_selectionSteps.ranges.push_back(candidate);
        }
    }

    if (m_selectionSteps.ranges.size() > 1) {
        m_selectionSteps.current = 1;
        ctrl->SetSelection(m_selectionSteps.ranges[1].first, m_selectionSteps.ranges[1].second);
    }
}

void Manager::OnSelectionRanges(LSPEvent& event)
{
    event.Skip();
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);
    if (editor == FindEditor(event.GetFileName()) && editor->GetModificationCount() == event.GetModificationCount()) {
        StartSelectionSteps(editor, event.GetSelectionRanges());
    }
}

void Manager::OnExpandSelection(wxCommandEvent& event)
{
    wxUnusedVar(event);
    ExpandSelection(clGetManager()->GetActiveEditor());
}

void Manager::OnShrinkSelection(wxCommandEvent& event)
{
    wxUnusedVar(event);
    ShrinkSelection(clGetManager()->GetActiveEditor());
}

void Manager::OnPeek(wxCommandEvent& event)
{
    Peek(clGetManager()->GetActiveEditor(),
         event.GetId() == XRCID("peek_references") ? LSP::PeekLocationsRequest::Kind::References
                                                   : LSP::PeekLocationsRequest::Kind::Definition);
}

void Manager::Peek(IEditor* editor, LSP::PeekLocationsRequest::Kind kind)
{
    CHECK_PTR_RET(editor);
    auto server = GetServerForEditor(*editor);
    if (!server || !server->IsInitialized() || !server->SendPeekRequest(*editor, kind)) {
        clGetManager()->SetStatusMessage(_("There is no language server that can do this for this file"), 5);
    }
}

void Manager::OnPeekLocations(LSPEvent& event)
{
    event.Skip();
    IEditor* editor = clGetManager()->GetActiveEditor();
    const int line = event.GetLocation().GetRange().GetStart().GetLine();
    if (editor == nullptr || editor != FindEditor(event.GetFileName()) ||
        editor->LineFromPos(editor->GetSelectionStart()) != line) {
        // The user went to another place
        return;
    }

    const wxString current_path = event.GetFileName();
    std::vector<LSP::Location> locations = event.GetLocations();
    if (locations.empty()) {
        editor->ShowTooltip(event.GetInt() == static_cast<int>(LSP::PeekLocationsRequest::Kind::References)
                                ? _("No references were found")
                                : _("No definition was found"));
        return;
    }

    // This file first, then the others by name. In a file, from top to bottom
    auto sort_key = [&current_path](const LSP::Location& location) {
        const auto& start = location.GetRange().GetStart();
        return std::make_tuple(
            location.GetPath() != current_path, location.GetPath(), start.GetLine(), start.GetCharacter());
    };
    std::ranges::sort(locations, {}, sort_key);
    const auto duplicates = std::ranges::unique(locations, {}, sort_key);
    locations.erase(duplicates.begin(), duplicates.end());

    if (auto view = dynamic_cast<clPeekView*>(m_peek_view.get())) {
        view->CloseView();
    }
    m_peek_view = new clPeekView(editor, line, locations);
}

void Manager::OnOpenDocumentLink(wxCommandEvent& event)
{
    wxUnusedVar(event);
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    auto link = GetDocumentLinkAt(editor, editor->GetCurrentPosition());
    if (link.has_value()) {
        OpenDocumentLink(*link);
    }
}

void Manager::FunctionCalltip(IEditor* editor)
{
    CHECK_PTR_RET(editor);

    auto server = GetServerForEditor(*editor);
    if (server == nullptr || clSTCHelper::IsPositionInComment(editor->GetCtrl())) {
        // Let others handle this
        clCodeCompletionEvent findEvent{wxEVT_CC_CODE_COMPLETE_FUNCTION_CALLTIP};
        findEvent.SetWord(editor->GetWordAtCaret());
        findEvent.SetPosition(editor->GetCurrentPosition());
        findEvent.SetFileName(editor->GetRemotePathOrLocal());
        EventNotifier::Get()->AddPendingEvent(findEvent);
        return;
    }
    server->FunctionHelp(*editor);
}

void Manager::HoverTip(IEditor* editor)
{
    CHECK_PTR_RET(editor);

    if (ShowProblemTip(editor)) {
        return;
    }
    if (clSTCHelper::IsPositionInComment(editor->GetCtrl())) {
        return;
    }
    auto server = GetServerForEditor(*editor);
    if (server == nullptr) {
        clCodeCompletionEvent evtTypeinfo{wxEVT_CC_TYPEINFO_TIP};
        evtTypeinfo.SetPosition(editor->GetCurrentPosition());
        evtTypeinfo.SetInsideCommentOrString(false);
        evtTypeinfo.SetFileName(editor->GetRemotePathOrLocal());
        EventNotifier::Get()->AddPendingEvent(evtTypeinfo);
        return;
    }
    server->HoverTip(*editor);
}

void Manager::SemanticTokens(IEditor* editor)
{
    CHECK_PTR_RET(editor);

    auto server = GetServerForEditor(*editor);
    if (server == nullptr) {
        clCodeCompletionEvent event_semantic_tokens{wxEVT_CC_SEMANTICS_HIGHLIGHT};
        event_semantic_tokens.SetFileName(editor->GetRemotePathOrLocal());
        EventNotifier::Get()->AddPendingEvent(event_semantic_tokens);
        return;
    }

    server->OpenEditor(*editor);
    server->SendSemanticTokensRequest(*editor);
}

void Manager::WorkspaceSymbols(const wxString& filter)
{
    auto editor = clGetManager()->GetActiveEditor();
    LanguageServerProtocol::Ptr_t server{nullptr};
    if (editor) {
        // search for server for the current file.
        LSP_DEBUG() << "WorkspaceSymbols: searching for server for file:" << editor->GetRemotePathOrLocal() << endl;
        server = GetServerForEditor(*editor);
    } else {
        LSP_DEBUG() << "WorkspaceSymbols: searching for server for workspace type:"
                    << std::string{magic_enum::enum_name<FileExtManager::FileType>(
                           LanguageServerProtocol::workspace_file_type)}
                    << endl;
        // Try for the workspace.
        server = GetServerForFileType(LanguageServerProtocol::workspace_file_type);
    }
    CHECK_PTR_RET(server);
    server->SendWorkspaceSymbolsRequest(filter);
}

bool Manager::FindSymbols(const wxString& filter, LSP::ResponseCallback cb)
{
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    if (IEditor* active = clGetManager()->GetActiveEditor()) {
        editors.push_front(active);
    }
    for (IEditor* editor : editors) {
        const auto server = GetServerForEditor(*editor);
        if (server && server->RequestWorkspaceSymbols(filter, cb)) {
            return true;
        }
    }
    const auto server = GetServerForFileType(LanguageServerProtocol::workspace_file_type);
    return server && server->RequestWorkspaceSymbols(filter, cb);
}

void Manager::FindHeaderFile(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    auto server = GetServerForEditor(*editor);
    if (server == nullptr) {
        clCodeCompletionEvent find_header_event{wxEVT_CC_FIND_HEADER_FILE};
        find_header_event.SetWord(editor->GetWordAtCaret());
        find_header_event.SetFileName(editor->GetRemotePathOrLocal());
        EventNotifier::Get()->ProcessEvent(find_header_event);
        return;
    }
    server->FindDeclaration(*editor, true);
}

bool Manager::RequestSymbolsForEditor(IEditor* editor, LSP::ResponseCallback cb)
{
    CHECK_PTR_RET_FALSE(editor);
    auto server = GetServerForEditor(*editor);
    CHECK_PTR_RET_FALSE(server);
    CHECK_COND_RET_FALSE(server->IsDocumentSymbolsSupported());
    clGetManager()->SetStatusMessage(_("Requesting document symbols from LSP server..."), 1);
    server->DocumentSymbols(*editor, LSP::DocumentSymbolsRequest::CONTEXT_OUTLINE_VIEW, std::move(cb));
    return true;
}

void Manager::Reload(const std::unordered_set<wxString>& languages)
{
    wxBusyCursor bc;
    StopAll(languages);

    // If we are not enabled, stop here
    if (!LanguageServerConfig::Get().IsEnabled()) {
        return;
    }
    StartAll(languages);
}

LanguageServerProtocol::Ptr_t Manager::GetServerForEditor(const IEditor& editor)
{
    for (const auto& [_, server] : m_servers) {
        if (!server->IsHelper() && server->CanHandle(editor)) {
            return server;
        }
    }
    return LanguageServerProtocol::Ptr_t{nullptr};
}

std::vector<LanguageServerProtocol::Ptr_t> Manager::GetServersForEditor(const IEditor& editor)
{
    std::vector<LanguageServerProtocol::Ptr_t> servers;
    if (auto server = GetServerForEditor(editor)) {
        servers.push_back(server);
    }
    for (const auto& [_, server] : m_servers) {
        if (server->IsHelper() && server->CanHandle(editor)) {
            servers.push_back(server);
        }
    }
    return servers;
}

LanguageServerProtocol::Ptr_t Manager::GetFormattingServer(FileExtManager::FileType file_type)
{
    // ruff can run only for its warnings
    const bool use_ruff = PythonTools::Settings::Load().format;
    for (const auto& [name, server] : m_servers) {
        if ((use_ruff || name != PythonTools::RUFF) && server->IsHelper() && server->CanHandle(file_type) &&
            server->IsDocumentFormattingSupported()) {
            return server;
        }
    }
    return GetServerForFileType(file_type);
}

void Manager::SyncHelpers(IEditor& editor)
{
    for (const auto& [_, server] : m_servers) {
        if (server->IsHelper()) {
            server->SyncEditor(editor);
        }
    }
}

std::vector<LSP::Diagnostic> Manager::MergeDiagnostics(const wxString& server_name,
                                                       const wxString& path,
                                                       const std::vector<LSP::Diagnostic>& diagnostics)
{
    auto& servers = m_serverDiagnostics[path];
    if (diagnostics.empty()) {
        servers.erase(server_name);
    } else {
        servers[server_name] = diagnostics;
    }

    std::vector<LSP::Diagnostic> result;
    for (const auto& [name, server_diagnostics] : servers) {
        for (const auto& diagnostic : server_diagnostics) {
            // Drop the hint of one server ("os" is not accessed) when another one reports a problem at the same place
            const bool is_duplicate =
                diagnostic.GetSeverity() == LSP::DiagnosticSeverity::Hint &&
                std::ranges::any_of(servers, [&, &name = name](const auto& other) {
                    return other.first != name && std::ranges::any_of(other.second, [&](const auto& d) {
                               return d.GetSeverity() != LSP::DiagnosticSeverity::Hint &&
                                      d.GetRange().GetStart() == diagnostic.GetRange().GetStart();
                           });
                });
            if (!is_duplicate) {
                result.push_back(diagnostic);
            }
        }
    }
    if (servers.empty()) {
        m_serverDiagnostics.erase(path);
    }
    return result;
}

void Manager::ClearServerDiagnostics(const wxString& server_name)
{
    std::vector<wxString> paths;
    for (const auto& [path, servers] : m_serverDiagnostics) {
        if (servers.contains(server_name)) {
            paths.push_back(path);
        }
    }
    for (const wxString& path : paths) {
        // The other servers of the file keep their problems
        const auto diagnostics = MergeDiagnostics(server_name, path, {});
        LSPEvent event{diagnostics.empty() ? wxEVT_LSP_CLEAR_DIAGNOSTICS : wxEVT_LSP_SET_DIAGNOSTICS};
        event.SetFileName(path);
        event.GetLocation().SetPath(path);
        // The user did not fix the problems: the server was stopped. The "Problems" tab needs to know this
        event.SetServerName(server_name);
        event.SetDiagnostics(diagnostics);
        EventNotifier::Get()->AddPendingEvent(event);
    }
}

void Manager::OnSymbolFound(LSPEvent& event)
{
    // if we have more than one location - prompt the user
    if (event.GetLocations().empty()) {
        return;
    }

    LSP::Location location;
    if (event.GetLocations().size() > 1) {
        // multiple matches
        clSelectSymbolDialogEntry::List_t entries;
        entries.reserve(event.GetLocations().size());
        for (const auto& loc : event.GetLocations()) {
            entries.emplace_back();
            auto& entry = entries.back();
            // build the pattern: <file>:<line>
            entry.name = wxString::Format("%s:%d", loc.GetPath(), loc.GetRange().GetStart().GetLine() + 1);
            entry.clientData = new SymbolClientData(loc);
        }

        clSelectSymbolDialog dlg(EventNotifier::Get()->TopFrame(), entries);
        if (dlg.ShowModal() != wxID_OK) {
            return;
        }
        location = static_cast<SymbolClientData*>(dlg.GetSelection())->location;
    } else {
        location = event.GetLocations()[0];
    }
    OpenLocation(location);
}

void Manager::OpenLocation(const LSP::Location& location)
{
    // Manage the browser (BACK and FORWARD) ourself
    BrowseRecord from;
    IEditor* oldEditor = clGetManager()->GetActiveEditor();
    if (oldEditor) {
        from = oldEditor->CreateBrowseRecord();
    }

    // let someone else try and open this file first, as it might be a remote file
    LSPEvent open_event(wxEVT_LSP_OPEN_FILE);
    open_event.SetLocation(location);
    open_event.SetFileName(location.GetPath());
    open_event.SetLineNumber(location.GetRange().GetStart().GetLine());
    if (EventNotifier::Get()->ProcessEvent(open_event)) {
        // update the navigation
        BrowseRecord current_location{location};
        current_location.filename = open_event.GetFileName();
        NavMgr::Get()->StoreCurrentLocation(from, current_location);
        return;
    }

    wxFileName fn(location.GetPath());
    LSP_DEBUG() << "LSP: Opening file:" << fn << "(" << location.GetRange().GetStart().GetLine() << ":"
                << location.GetRange().GetStart().GetCharacter() << ")";

    auto cb = [=](IEditor* editor) {
        editor->GetCtrl()->ClearSelections();
        // try selecting using a location first
        if (!editor->SelectLocation(location)) {
            // try the range
            editor->SelectRangeAfter(location.GetRange());
        }
        BrowseRecord current_location{location};
        clDEBUG() << "location:" << wxString::FromUTF8(location.ToJSON().dump(2)) << endl;
        clDEBUG() << "Calling StoreCurrentLocation with:" << current_location << endl;
        NavMgr::Get()->StoreCurrentLocation(from, current_location);
    };
    clGetManager()->OpenFileAndAsyncExecute(fn.GetFullPath(), std::move(cb));
}

void Manager::OnLSPInitialized(LSPEvent& event)
{
    // Now that the workspace is loaded, parse the active file
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    LanguageServerProtocol::Ptr_t lsp = GetServerByName(event.GetServerName());
    if (!lsp) {
        return;
    }
    lsp->OpenEditor(*editor);

    // A server that was started again does not know the other tabs any more, and their old problems would stay
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* other : editors) {
        if (other != editor && m_sentFiles.contains(other->GetRemotePathOrLocal())) {
            lsp->SyncEditor(*other);
        }
    }
}

void Manager::OnSignatureHelp(LSPEvent& event)
{
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    // Signature help results are ready, display them in the editor
    const LSP::SignatureHelp& sighelp = event.GetSignatureHelp();

    TagEntryPtrVector_t tags;
    LSPSignatureHelpToTagEntries(tags, sighelp);

    if (tags.empty()) {
        return;
    }
    editor->ShowCalltip(std::make_shared<clCallTip>(tags));
}

void Manager::OnHover(LSPEvent& event)
{
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    const LSP::Hover& hover = event.GetHover();
    const LSP::MarkupContent& contents = hover.GetContents();
    const LSP::Range& range = hover.GetRange();

    if (contents.GetValue().IsEmpty()) {
        // No available tooltip
        return;
    }

    // Sanity check for range (if available)
    if (range.IsOk()) {
        // Is the mouse pointer still under the hovered position?
        int pos = editor->GetPosAtMousePointer();
        if (pos == wxNOT_FOUND) {
            return;
        }
        LSP::Position cur(editor->LineFromPos(pos), editor->GetColumnInChars(pos));
        if (cur < range.GetStart() || cur > range.GetEnd()) {
            // The hover is no longer valid
            return;
        }
    }

    if (contents.GetKind() == "markdown") {
        editor->ShowTooltip(contents.GetValue());
    } else {
        wxString fixedTip = contents.GetValue();
        StringUtils::DisableMarkdownStyling(fixedTip);
        editor->ShowTooltip(fixedTip);
    }
}

void Manager::OnMethodNotFound(LSPEvent& event) { wxUnusedVar(event); }

void Manager::OnCompletionReady(LSPEvent& event)
{
    const LSP::CompletionItem::Vec_t& items = event.GetCompletions();
    auto trigger_kind = event.GetTriggerKind();

    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    // The user may type on while the server works. That is fine as long as it is the same word
    IEditor* requesting_editor = FindEditor(event);
    if (requesting_editor && requesting_editor != editor) {
        return;
    }
    auto ctrl = editor->GetCtrl();
    if (wxCodeCompletionBoxManager::Get().IsFocusElsewhere(ctrl)) {
        LSP_DEBUG() << "The user is in another window, dropping the completions" << endl;
        return;
    }
    const int request_pos = clSTCHelper::PositionFromLSP(ctrl, event.GetLocation().GetRange().GetStart());
    const int caret = ctrl->GetCurrentPos();
    if (ctrl->LineFromPosition(request_pos) != ctrl->LineFromPosition(caret) ||
        ctrl->WordStartPosition(request_pos, true) != ctrl->WordStartPosition(caret, true)) {
        LSP_DEBUG() << "The caret moved, dropping the completions" << endl;
        return;
    }

    size_t flags = trigger_kind == LSP::CompletionItem::kTriggerUser ? wxCodeCompletionBox::kTriggerUser : 0;
    if (event.IsIncomplete()) {
        flags |= wxCodeCompletionBox::kIncomplete;
    }
    wxCodeCompletionBoxManager::Get().ShowCompletionBox(ctrl, items, flags);
}

void Manager::OnReparseNeeded(LSPEvent& event)
{
    LanguageServerProtocol::Ptr_t server = GetServerByName(event.GetServerName());
    if (!server) {
        return;
    }

    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    server->CloseEditor(*editor);
    server->OpenEditor(*editor);
}

void Manager::OnSemanticTokens(LSPEvent& event)
{
    __PERF_IF_ENABLED(BlockTimer timer{"OnSemanticTokens"})
    LanguageServerProtocol::Ptr_t server = GetServerByName(event.GetServerName());
    CHECK_PTR_RET(server);

    LSP_DEBUG() << "Processing semantic tokens from server:" << server->GetName() << "file:" << event.GetFileName()
                << endl;
    IEditor* editor = clGetManager()->FindEditor(event.GetFileName());
    if (!editor) {
        LSP_DEBUG() << "Could not locate file:" << event.GetFileName() << endl;
        // maybe the given path is on a remote machine, try again, using the remote path this time
        IEditor::List_t all_editors;
        clGetManager()->GetAllEditors(all_editors);
        for (auto e : all_editors) {
            if (e->IsRemoteFile() && (e->GetRemotePath() == event.GetFileName())) {
                editor = e;
                LSP_DEBUG() << "Found remote file:" << e->GetRemotePath() << endl;
                break;
            }
        }
    }
    CHECK_PTR_RET(editor);
    LSP_TRACE() << "Found the editor!" << endl;
    const auto& semanticTokens = event.GetSemanticTokens();

    wxStringSet_t variables_tokens = {"variable", "parameter", "typeParameter", "property"};
    wxStringSet_t classes_tokens = {"class", "enum", "namespace", "type", "struct", "trait", "interface"};
    wxStringSet_t method_tokens = {"function", "method"};

    wxStringSet_t classes_set;
    wxStringSet_t variables_set;
    wxStringSet_t methods_set;

    wxString classes_str;
    wxString variabls_str;
    wxString method_str;

    LSP_TRACE() << "Going over" << semanticTokens.size() << "tokens" << endl;
    for (const auto& token : semanticTokens) {
        // is this an interesting token?
        const wxString& token_type = server->GetSemanticToken(token.token_type);
        bool is_class = classes_tokens.count(token_type) > 0;
        bool is_variable = variables_tokens.count(token_type) > 0;
        bool is_method = method_tokens.count(token_type) > 0;

        if (!is_class && !is_variable && !is_method) {
            continue;
        }

        // read its name
        int start_pos = editor->GetCtrl()->PositionFromLine(token.line) + token.column;
        int end_pos = start_pos + token.length;
        wxString token_name = editor->GetTextRange(start_pos, end_pos);

        if (is_class && classes_set.count(token_name) == 0) {
            classes_set.insert(token_name);
            classes_str << token_name << " ";
        } else if (is_variable && variables_set.count(token_name) == 0) {
            variables_set.insert(token_name);
            variabls_str << token_name << " ";
        } else if (is_method && methods_set.count(token_name) == 0) {
            methods_set.insert(token_name);
            method_str << token_name << " ";
        }
    }
    LSP_TRACE() << "Done" << endl;

    // trim the strings, so we can rely on the below test (.empty())
    method_str.Trim().Trim(false);
    variabls_str.Trim().Trim(false);
    classes_str.Trim().Trim(false);

    LOG_IF_TRACE
    {
        LSP_TRACE() << "Classes:" << endl;
        LSP_TRACE() << classes_str << endl;
        LSP_TRACE() << "Methods:" << endl;
        LSP_TRACE() << method_str << endl;
        LSP_TRACE() << "Variables:" << endl;
        LSP_TRACE() << variabls_str << endl;
    }

    if (!classes_str.empty() || !variabls_str.empty() || !method_str.empty()) {
        // we got something to colour
        LSP_TRACE() << "Calling editor->SetSemanticTokens" << endl;
        editor->SetSemanticTokens(classes_str, variabls_str, method_str, wxEmptyString);
    } else {
        LSP_TRACE() << "empty semantic tokens, leaving editor untouched" << endl;
    }
    LSP_TRACE() << "Success" << endl;
}

void Manager::OnRestartNeeded(LSPEvent& event)
{
    // Don't keep restarting a crashing LSP
    // We consider a "crashing LSP" as:
    // 1. Crashed more than 10 times
    // 2. The interval between crashes is less than 1 minute

    LSP_DEBUG() << "LSP:" << event.GetServerName() << "needs to be restarted" << endl;
    if (auto server = GetServerByName(event.GetServerName()); !server || server->IsRunning()) {
        // The server was stopped or started again after this event was sent
        return;
    }
    if (!clProcessLock::CanStart(clProcessLock::Purpose::kLanguageServer)) {
        return; // Not a crash: it may not run now, and it is started again later
    }
    auto iter = m_restartCounters.find(event.GetServerName());
    if (iter == m_restartCounters.end()) {
        iter = m_restartCounters.insert({event.GetServerName(), {}}).first;
    }

    time_t curtime = time(nullptr);
    CrashInfo& crash_info = iter->second;
    if ((curtime - crash_info.last_crash) >= 60) {
        // if the last crash occurred over 1 min ago, reset the crash counters
        crash_info.times = 0;
    }

    crash_info.times++;              // increase the restart counter
    crash_info.last_crash = curtime; // remember when the crash occurred
    if (crash_info.times > 3) {
        LSP_WARNING() << "Too many restart failures for LSP:" << event.GetServerName() << ". Will not restart it again"
                      << endl;
        ClearServerDiagnostics(event.GetServerName());

        m_brokenServers.insert(event.GetServerName());
        ShowBrokenServer(clGetManager()->GetActiveEditor());
        return;
    }
    RestartServer(event.GetServerName());
}

void Manager::ShowBrokenServer(IEditor* editor)
{
    CHECK_PTR_RET(editor);
    // Not for a server that the user does not need: for example, "rust-analyzer" can be broken on a computer without
    // Rust
    const wxString language = LanguageServerProtocol::GetLanguageId(*editor);
    auto iter = std::ranges::find_if(m_brokenServers, [&](const wxString& name) {
        auto server = GetServerByName(name);
        return server && !server->IsRunning() && server->IsLanguageSupported(language);
    });
    if (iter == m_brokenServers.end()) {
        return;
    }
    const wxString name = *iter;
    m_brokenServers.erase(iter); // tell it once

    // The buttons are handled by the language server plugin
    std::vector<std::pair<wxWindowID, wxString>> buttons = {{XRCID("lsp-start-again"), _("Start again")}};
    if ((name == PythonTools::BASEDPYRIGHT || name == PythonTools::RUFF) &&
        !m_remoteHelper->IsRemoteWorkspaceOpened()) {
        buttons.push_back({XRCID("python-tools-install-again"), _("Install again")});
    }
    buttons.push_back({XRCID("lsp-open-settings"), _("Settings...")});
    buttons.push_back({wxID_CANCEL, _("Close")});
    clGetManager()->DisplayMessage(
        wxString::Format(_("The language server \"%s\" stopped several times and is off now. Completion and error "
                           "checks may be missing."),
                         name),
        wxICON_WARNING,
        buttons);
}

LanguageServerProtocol::Ptr_t Manager::GetServerByName(const wxString& name)
{
    if (m_servers.count(name) == 0) {
        return LanguageServerProtocol::Ptr_t(nullptr);
    }
    return m_servers[name];
}

void Manager::RestartServer(const wxString& name)
{
    {
        // Incase a server terminated, remove it from the list of servers
        // We do this in an inner block because 'server' (line below) will have
        // ref-count of 2 to make sure it is destroyed (i.e. unregister itself from
        // the service provider manager) the ref count needs to get to 0
        // Hence the inner block
        LanguageServerProtocol::Ptr_t server = GetServerByName(name);
        if (!server) {
            return;
        }
        LSP_DEBUG() << "Restarting LSP server:" << name << endl;
        server->Stop();

        // Remove the old instance
        m_servers.erase(name);
        ClearServerDiagnostics(name);
    }

    // Create new instance
    if (LanguageServerConfig::Get().GetServers().count(name) == 0) {
        return;
    }
    const LanguageServerEntry& entry = LanguageServerConfig::Get().GetServers().at(name);
    StartServer(entry);
}

void Manager::StartServer(const LanguageServerEntry& entry)
{
    CHECK_COND_RET(!m_shutdown_in_progress);

    if (!entry.IsEnabled()) {
        LOG_IF_TRACE { LSP_TRACE() << "LSP" << entry.GetName() << "is not enabled" << endl; }
        return;
    }

    if (entry.IsBroken() || entry.IsNull()) {
        LOG_IF_DEBUG { LSP_DEBUG() << "LSP" << entry.GetName() << "is broken. Skipped" << endl; }
        return;
    }

    // we can only start "remote" servers that use the "stdio" connection
    if (entry.GetConnectionString() != "stdio" && m_remoteHelper->IsRemoteWorkspaceOpened()) {
        LSP_DEBUG() << "can't start remote LSP server:" << entry.GetName() << ". Not an stdio connection" << endl;
        return;
    }

    LOG_IF_TRACE { LSP_TRACE() << "Connecting to LSP server:" << entry.GetName(); }

    if (entry.IsNull()) {
        LSP_WARNING() << "LSP Server" << entry.GetName()
                      << "is not valid and it will not be started (one of the specified paths do not "
                         "exist)";
        LanguageServerConfig::Get().GetServers()[entry.GetName()].SetEnabled(false);
        LanguageServerConfig::Get().Save();
        return;
    }

    if (m_servers.count(entry.GetName())) {
        LSP_DEBUG() << "LSP" << entry.GetName() << "is already running" << endl;
        return;
    }

    LanguageServerProtocol::Ptr_t lsp(new LanguageServerProtocol(entry.GetName(), entry.GetNetType(), this));
    lsp->SetDisplayDiagnostics(entry.IsDisplayDiagnostics());
    lsp->SetHelper(entry.IsHelper());

    std::optional<RustAnalyzer::Place> rust_place;
    if (entry.GetName() == RustAnalyzer::NAME && !m_remoteHelper->IsRemoteWorkspaceOpened()) {
        rust_place = RustAnalyzer::FindPlace(clGetManager()->GetActiveEditor());
        if (!rust_place) {
            return; // see UpdateRustServer()
        }
        if (!clCargoProject::MayStartTools(rust_place->folder)) {
            clCargoProject::Get().AskTrust(rust_place->folder);
            return;
        }
        m_rustPlace = *rust_place;
    }

    bool is_remote = m_remoteHelper->IsRemoteWorkspaceOpened();
    wxString command;
    wxString working_directory;
    wxString project;
    clEnvList_t env_list;
    // Expand the working directory (which is later used as the rootUri)
    wxArrayString lspCommandArray;
    if (is_remote) {
        // remote workspace
        // read the commands from the codelite-remote.json file (the m_remoteHelper does that for us)
        JSON* root = m_remoteHelper->GetPluginConfig("Language Server Plugin");
        if (!root || !json_get_server_config(root, entry.GetName()).isOk()) {
            LSP_DEBUG() << "No remote entry found for server:" << entry.GetName() << endl;
            return;
        }

        // Try to new way
        lspCommandArray = json_get_server_config_command_array(root, entry.GetName());
        if (lspCommandArray.empty()) {
            command = json_get_server_config_command(root, entry.GetName());
        }
        working_directory = json_get_server_config_working_directory(root, entry.GetName());
        working_directory = m_remoteHelper->ReplaceMacros(working_directory);
        env_list = json_get_server_config_env(root, entry.GetName());
    } else {
        // local workspace
        command = entry.GetCommand();
        if (clCxxWorkspaceST::Get()->IsOpen()) {
            project = clCxxWorkspaceST::Get()->GetActiveProjectName();
        }
        command = MacroManager::Instance()->Expand(command, clGetManager(), project);
        working_directory = entry.GetWorkingDirectory();
        working_directory = MacroManager::Instance()->Expand(working_directory, clGetManager(), project);
    }
    if (rust_place) {
        working_directory = rust_place->folder;
    }

    if (lspCommandArray.empty()) {
        lspCommandArray = StringUtils::BuildCommandArrayFromString(command);
    }

    // Expand any command macro
    for (auto& cmd : lspCommandArray) {
        cmd = MacroManager::Instance()->Expand(cmd, clGetManager(), project);
    }

    if (!is_remote && !lspCommandArray.empty()) {
        wxString mainCommand = StringUtils::StripDoubleQuotes(lspCommandArray[0]);
        if (!wxFileExists(mainCommand)) {
            LSP_WARNING() << "Disabling lsp:" << entry.GetName() << endl;
            LSP_WARNING() << lspCommandArray[0] << ". No such file" << endl;
            LanguageServerConfig::Get().GetServer(entry.GetName()).SetEnabled(false);
            LanguageServerConfig::Get().Save();
            return;
        }
    }

    if (!is_remote && ClangdChecks::IsClangd(lspCommandArray)) {
        ClangdChecks::WriteConfig();
        ClangdChecks::AddConfigToCommand(lspCommandArray);
    }

    LSP_DEBUG() << "Starting lsp:" << endl;
    LSP_DEBUG() << "Connection string:" << entry.GetConnectionString() << endl;

    if (entry.IsAutoRestart()) {
        LSP_DEBUG() << "lspCommand:" << lspCommandArray;
        LSP_DEBUG() << "entry.GetWorkingDirectory():" << working_directory;
    }
    LSP_DEBUG() << "working_directory:" << working_directory;
    LSP_DEBUG() << "entry.GetLanguages():" << entry.GetLanguages();

    size_t flags = 0;
    if (entry.IsAutoRestart()) {
        flags |= LSPStartupInfo::kAutoStart;
    }

    if (is_remote) {
        flags |= LSPStartupInfo::kRemoteLSP;
    }

    LSPStartupInfo startup_info;
    startup_info.SetConnectionString(entry.GetConnectionString());
    startup_info.SetLspServerCommand(lspCommandArray);
    startup_info.SetFlags(flags);
    startup_info.SetWorkingDirectory(working_directory);

    // build the environment
    if (!is_remote && clWorkspaceManager::Get().IsWorkspaceOpened()) {
        env_list = clWorkspaceManager::Get().GetWorkspace()->GetEnvironment();
    }
    if (rust_place) {
        RustAnalyzer::AddEnvironment(env_list);
    }

    LOG_IF_DEBUG
    {
        if (!env_list.empty()) {
            LSP_DEBUG() << "Creating LSP with env:" << endl;
            for (const auto& p : env_list) {
                LSP_DEBUG() << p.first << "=" << p.second << endl;
            }
        }
    }

    const wxString init_options =
        rust_place ? RustAnalyzer::GetInitOptions(*rust_place, entry.GetInitOptions()) : entry.GetInitOptions();
    if (lsp->Start(startup_info, env_list, init_options, working_directory, entry.GetLanguages())) {
        m_servers.insert({entry.GetName(), lsp});
    } else {
        clERROR() << "Failed to start language server:" << entry.GetName() << endl;
        clERROR() << "Language Server:" << entry.GetName() << "has been disabled until the problem is fixed" << endl;
        LanguageServerConfig::Get().GetServer(entry.GetName()).SetEnabled(false);
        LanguageServerConfig::Get().Save();
    }
}

void Manager::OnWorkspaceClosed(clWorkspaceEvent& event)
{
    CHECK_COND_RET(!m_shutdown_in_progress);
    event.Skip();

    // let the helper process this event *before* us
    m_remoteHelper->ProcessEvent(event);

    LSP_DEBUG() << "LSP: workspace CLOSED event" << endl;
    LanguageServerProtocol::workspace_file_type = FileExtManager::TypeOther;
    this->StopAll();
    m_symbols_to_file_cache.clear();
    m_documentLinks.clear();
    m_pendingDocumentLinks.clear();
}

void Manager::OnWorkspaceOpen(clWorkspaceEvent& event)
{
    CHECK_COND_RET(!m_shutdown_in_progress);
    event.Skip();

    // let the helper process this event *before* us
    m_remoteHelper->ProcessEvent(event);

    LSP_DEBUG() << "LSP: workspace OPEN event" << endl;
    this->Reload();
    m_symbols_to_file_cache.clear();
    DiscoverWorkspaceType();
}

void Manager::SetWorkspaceType(FileExtManager::FileType type)
{
    LanguageServerProtocol::workspace_file_type = type;
    LSP_DEBUG() << "*** LSP: workspace type is set to:"
                << std::string{magic_enum::enum_name<FileExtManager::FileType>(
                       LanguageServerProtocol::workspace_file_type)}
                << "***" << endl;
}

void Manager::StopAll(const std::unordered_set<wxString>& languages)
{
    LSP_DEBUG() << "LSP: Stopping all servers" << endl;
    if (languages.empty()) {
        // stop all
        for (const std::unordered_map<wxString, LanguageServerProtocol::Ptr_t>::value_type& vt : m_servers) {
            // stop all current processes
            LanguageServerProtocol::Ptr_t server = vt.second;
            server.reset();
        }
        m_servers.clear();
    } else {
        for (const auto& lang : languages) {
            LSP_DEBUG() << "Stopping server for language:" << lang << endl;
            wxArrayString names;
            for (const auto& [name, server] : m_servers) {
                if (server->IsLanguageSupported(lang)) {
                    names.Add(name);
                }
            }
            for (const auto& name : names) {
                // this will stop and remove the server from the list
                StopServer(name);
            }
        }
    }
    LSP_DEBUG() << "LSP: Success" << endl;

    // Clear all markers. StopServer() did it for the servers of some languages: the other servers keep their problems
    if (languages.empty()) {
        ClearAllDiagnostics();
    }
}

void Manager::StartAll(const std::unordered_set<wxString>& languages)
{
    // create a new list
    if (languages.empty()) {
        ClearAllDiagnostics();
    }

    LSP_DEBUG() << "LSP: Staring all servers..." << endl;
    if (languages.empty()) {
        const LanguageServerEntry::Map_t& servers = LanguageServerConfig::Get().GetServers();
        for (const LanguageServerEntry::Map_t::value_type& vt : servers) {
            const LanguageServerEntry& entry = vt.second;
            StartServer(entry);
        }
    } else {
        for (const wxString& lang : languages) {
            const LanguageServerEntry::Map_t& servers = LanguageServerConfig::Get().GetServers();
            for (const auto& vt : servers) {
                // start all the LSPs for the current language
                if (vt.second.IsEnabled() && vt.second.GetLanguages().Index(lang) != wxNOT_FOUND) {
                    StartServer(vt.second);
                }
            }
        }
    }
    LSP_DEBUG() << "LSP: Success" << endl;
}

void Manager::LSPSignatureHelpToTagEntries(TagEntryPtrVector_t& tags, const LSP::SignatureHelp& sighelp)
{
    if (sighelp.GetSignatures().empty()) {
        return;
    }
    const LSP::SignatureInformation::Vec_t& sigs = sighelp.GetSignatures();
    for (const LSP::SignatureInformation& si : sigs) {
        TagEntryPtr tag(new TagEntry());
        wxString sig = si.GetLabel().BeforeFirst('-');
        sig.Trim().Trim(false);
        wxString returnValue = si.GetLabel().AfterFirst('-');
        if (!returnValue.IsEmpty()) {
            returnValue.Remove(0, 1); // remove ">"
            returnValue.Trim().Trim(false);
        }

        tag->SetSignature(sig);
        tag->SetTypename(returnValue);
        tag->SetKind("function");
        tag->SetFlags(TagEntry::Tag_No_Signature_Format);
        tags.push_back(tag);
    }
}

void Manager::OnCompileCommandsGenerated(clCommandEvent& event)
{
    event.Skip();
    clGetManager()->SetStatusMessage(_("Restarting Language Servers..."));
    this->Reload({"c", "cpp"}); // restart c/c++ the servers
    m_clangdConfig.Reset();     // do not restart it again for the same change
    clGetManager()->SetStatusMessage(_("Ready"));
}

void Manager::OnOulineViewSymbols(LSPEvent& event)
{
    event.Skip();
    // we use it for outline + editor bar
    if (m_symbols_to_file_cache.count(event.GetFileName())) {
        m_symbols_to_file_cache.erase(event.GetFileName());
    }
    m_symbols_to_file_cache.insert({event.GetFileName(), event.GetSymbolsInformation()});
    LSP_DEBUG() << "LSP: cached symbols for file" << event.GetFileName() << endl;
    UpdateNavigationBar();
}

void Manager::ShowQuickOutlineDialog(const LSPEvent& event)
{
    if (m_quick_outline_dlg && m_quick_outline_dlg->IsShown()) {
        return;
    }

    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);
    if (editor != FindEditor(event.GetFileName())) {
        return;
    }
    if (event.GetSymbolsInformation().empty()) {
        clGetManager()->SetStatusMessage(_("No symbols found"), 3);
        return;
    }
    // It shows itself and destroys itself when done
    m_quick_outline_dlg =
        new LSPOutlineViewDlg(editor->GetCtrl(), event.GetSymbolsInformation(), editor->GetCurrentLine());
}

void Manager::OnShowQuickOutlineDlg(LSPEvent& event) { ShowQuickOutlineDialog(event); }

void Manager::OnSetDiagnostics(LSPEvent& event)
{
    event.Skip();
    IEditor* editor = FindEditor(event);
    if (editor) {
        LSP_DEBUG() << "Setting diagnostics for file:" << editor->GetRemotePathOrLocal() << endl;
        m_diagnostics[editor->GetRemotePathOrLocal()] = event.GetDiagnostics();
        RedrawMarkers(editor);
        m_bulbs.new_problems.insert(editor->GetRemotePathOrLocal());
        // The server parsed the file: the types may be different now
        RequestInlayHints(editor);
    } else {
        LSP_DEBUG() << "Setting diagnostics: could not locate editor for file:" << event.GetFileName() << endl;
    }
}

void Manager::RedrawMarkers(IEditor* editor)
{
    // always clear old markers
    editor->DelAllCompilerMarkers();
    ShowUnusedCode(editor);
    UnderlineProblems(editor);

    // The lines with an error of the last build. A message of the server for the same line wins
    for (const auto& [range, problem] : GetBuildProblems(editor)) {
        const ProblemCard& card = problem->card;
        wxString text = wxString::FromUTF8(ErrorText::LineAndColumn(card.place.line, card.place.column));
        text << "\n\n" << card.message;
        CompilerMessage cm{text, nullptr};
        const int line = card.place.line - 1;
        if (card.is_error) {
            editor->SetErrorMarker(line, std::move(cm));
        } else {
            editor->SetWarningMarker(line, std::move(cm));
        }
    }

    // The editor keeps one message for each line: the last one. So the errors come last
    const auto iter = m_diagnostics.find(editor->GetRemotePathOrLocal());
    if (iter == m_diagnostics.end()) {
        return;
    }
    std::vector<LSP::Diagnostic> diagnostics = iter->second;
    std::ranges::stable_sort(diagnostics, std::ranges::greater{}, [](const LSP::Diagnostic& d) {
        return static_cast<int>(d.GetSeverity());
    });
    for (const LSP::Diagnostic& d : diagnostics) {
        if (d.IsUnnecessary() && d.GetSeverity() == LSP::DiagnosticSeverity::Hint) {
            // The grey text is enough
            continue;
        }
        if (IsNote(d)) {
            continue;
        }
        // LSP uses 1 based line numbers
        wxString text = wxString::FromUTF8(ErrorText::LineAndColumn(
            d.GetRange().GetStart().GetLine() + 1, d.GetRange().GetStart().GetCharacter() + 1));
        text << "\n\n" << wxString::FromUTF8(ErrorText::CleanMessage(d.GetMessage().ToStdString(wxConvUTF8)));
        if (!d.GetNote().empty()) {
            text << "\n" << d.GetNote();
        }
        CompilerMessage cm{text, std::make_unique<DiagnosticsData>(d)};
        switch (d.GetSeverity()) {
        case LSP::DiagnosticSeverity::Error:
            editor->SetErrorMarker(d.GetRange().GetStart().GetLine(), std::move(cm));
            break;
        case LSP::DiagnosticSeverity::Warning:
        case LSP::DiagnosticSeverity::Information:
        case LSP::DiagnosticSeverity::Hint:
            editor->SetWarningMarker(d.GetRange().GetStart().GetLine(), std::move(cm));
            break;
        }
    }
}

void Manager::OnClearDiagnostics(LSPEvent& event)
{
    event.Skip();
    if (event.GetFileName().empty()) {
        // All the files. An old event with problems can have arrived after ClearAllDiagnostics()
        ClearEditorsDiagnostics();
        return;
    }
    IEditor* editor = FindEditor(event);
    if (editor) {
        editor->DelAllCompilerMarkers();
        m_diagnostics.erase(editor->GetRemotePathOrLocal());
        m_bulbs.new_problems.insert(editor->GetRemotePathOrLocal());
        RequestInlayHints(editor);
        ShowUnusedCode(editor);
        UnderlineProblems(editor);
    }
}

void Manager::ClearEditorsDiagnostics()
{
    m_diagnostics.clear();
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        editor->DelAllCompilerMarkers();
        m_bulbs.new_problems.insert(editor->GetRemotePathOrLocal());
        ShowUnusedCode(editor);
        UnderlineProblems(editor);
    }
}

void Manager::ClearAllDiagnostics()
{
    m_serverDiagnostics.clear();
    ClearEditorsDiagnostics();

    // Tell the "Problems" tab. No file name: all the files
    LSPEvent event{wxEVT_LSP_CLEAR_DIAGNOSTICS};
    EventNotifier::Get()->AddPendingEvent(event);
}

void Manager::ShowUnusedCode(IEditor* editor)
{
    auto ctrl = editor->GetCtrl();
    ctrl->SetIndicatorCurrent(INDICATOR_UNUSED_CODE);
    ctrl->IndicatorClearRange(0, ctrl->GetLength());

    auto iter = m_diagnostics.find(editor->GetRemotePathOrLocal());
    if (iter == m_diagnostics.end() || !clConfig::Get().Read(kConfigGreyUnusedCode, true)) {
        return;
    }
    for (const LSP::Diagnostic& diagnostic : iter->second) {
        if (!diagnostic.IsUnnecessary()) {
            continue;
        }
        const int start = clSTCHelper::PositionFromLSP(ctrl, diagnostic.GetRange().GetStart());
        const int end = clSTCHelper::PositionFromLSP(ctrl, diagnostic.GetRange().GetEnd());
        if (end > start) {
            ctrl->IndicatorFillRange(start, end - start);
        }
    }
}

void Manager::UnderlineProblems(IEditor* editor)
{
    auto ctrl = editor->GetCtrl();
    for (int indicator : {INDICATOR_PROBLEM_WARNING, INDICATOR_PROBLEM_ERROR, INDICATOR_PROBLEM_FIXABLE}) {
        ctrl->SetIndicatorCurrent(indicator);
        ctrl->IndicatorClearRange(0, ctrl->GetLength());
    }

    for (const auto& [range, _] : GetBuildProblems(editor)) {
        ctrl->SetIndicatorCurrent(INDICATOR_PROBLEM_ERROR);
        ctrl->IndicatorFillRange(range.first, range.second - range.first);
    }

    auto iter = m_diagnostics.find(editor->GetRemotePathOrLocal());
    if (iter == m_diagnostics.end()) {
        return;
    }
    for (const LSP::Diagnostic& diagnostic : iter->second) {
        if (diagnostic.GetSeverity() == LSP::DiagnosticSeverity::Hint || IsNote(diagnostic)) {
            continue;
        }
        const auto [start, end] = GetProblemRange(ctrl, diagnostic);
        int indicator = INDICATOR_PROBLEM_WARNING;
        if (diagnostic.GetSeverity() == LSP::DiagnosticSeverity::Error) {
            const auto fixable = m_fixable.find(editor->GetRemotePathOrLocal());
            indicator = fixable != m_fixable.end() && fixable->second.contains(GetProblemKey(diagnostic))
                            ? INDICATOR_PROBLEM_FIXABLE
                            : INDICATOR_PROBLEM_ERROR;
        }
        ctrl->SetIndicatorCurrent(indicator);
        ctrl->IndicatorFillRange(start, end - start);
    }
}

std::vector<std::pair<std::pair<int, int>, const Manager::BuildProblem*>>
Manager::GetBuildProblems(IEditor* editor) const
{
    std::vector<std::pair<std::pair<int, int>, const BuildProblem*>> result;
    if (m_buildProblems.empty() || editor->IsRemoteFile()) {
        return result;
    }
    const auto iter = m_buildProblems.find(FileUtils::RealPath(editor->GetFileName().GetFullPath()));
    if (iter == m_buildProblems.end()) {
        return result;
    }
    auto ctrl = editor->GetCtrl();
    for (const BuildProblem& problem : iter->second) {
        const int line = problem.card.place.line - 1;
        if (line < 0 || line >= ctrl->GetLineCount() || ctrl->GetLine(line).Trim().Trim(false) != problem.line_text) {
            continue;
        }
        const int start = ctrl->GetLineIndentPosition(line);
        const int end = ctrl->GetLineEndPosition(line);
        if (end > start) {
            result.push_back({{start, end}, &problem});
        }
    }
    return result;
}

void Manager::SetBuildProblems(std::map<wxString, std::vector<BuildProblem>> problems)
{
    m_buildProblems = std::move(problems);
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        RedrawMarkers(editor);
    }
}

std::pair<int, int> Manager::GetProblemRange(wxStyledTextCtrl* ctrl, const LSP::Diagnostic& diagnostic)
{
    int start = clSTCHelper::PositionFromLSP(ctrl, diagnostic.GetRange().GetStart());
    int end = clSTCHelper::PositionFromLSP(ctrl, diagnostic.GetRange().GetEnd());
    if (end <= start) {
        // Only a place: take the word there, or the character before it, for example at the end of a line
        end = ctrl->WordEndPosition(start, true);
        if (end <= start) {
            end = start;
            start = ctrl->PositionBefore(start);
        }
    }
    return {start, end};
}

ProblemCard Manager::MakeProblemCard(IEditor* editor, const LSP::Diagnostic& diagnostic)
{
    const wxString path = editor->GetRemotePathOrLocal();
    const auto& start = diagnostic.GetRange().GetStart();
    const auto clean = [](const wxString& text) {
        return wxString::FromUTF8(ErrorText::CleanMessage(text.ToStdString(wxConvUTF8)));
    };

    ProblemCard card;
    card.is_error = diagnostic.GetSeverity() == LSP::DiagnosticSeverity::Error;
    card.place.path = path;
    card.place.line = start.GetLine() + 1;
    card.place.column = start.GetCharacter() + 1;
    card.message = clean(diagnostic.GetMessage());
    card.hint = wxString::FromUTF8(ErrorText::PlainHint(
        diagnostic.GetCode().ToStdString(wxConvUTF8), diagnostic.GetMessage().ToStdString(wxConvUTF8), {}));
    card.note = diagnostic.GetNote();
    card.start_here = diagnostic.IsStartHere();

    std::map<wxString, wxArrayString> files; // the lines of the files that are not open
    const auto line_of = [&files](const wxString& file, int line) {
        if (auto* open = clGetManager()->FindEditor(file)) {
            return line < open->GetCtrl()->GetLineCount() ? open->GetCtrl()->GetLine(line) : wxString();
        }
        auto [iter, is_new] = files.try_emplace(file);
        if (is_new && wxFileName::FileExists(file) && wxFileName::GetSize(file) < 1024 * 1024) {
            wxString content;
            if (FileUtils::ReadFileContent(file, content)) {
                iter->second = ::wxStringTokenize(content, "\n", wxTOKEN_RET_EMPTY_ALL);
            }
        }
        return line < static_cast<int>(iter->second.size()) ? iter->second[line] : wxString();
    };

    wxString full = diagnostic.GetMessage();
    for (const auto& related : diagnostic.GetPlaces()) {
        ProblemPlace place;
        place.path = related.location.GetPath();
        const auto& at = related.location.GetRange().GetStart();
        place.line = at.GetLine() + 1;
        place.column = at.GetCharacter() + 1;
        place.text = clean(related.message);
        if (!ErrorText::IsSystemFile(place.path.ToStdString(wxConvUTF8))) {
            place.code = line_of(place.path, at.GetLine());
        }
        full << "\n" << place.path << ":" << place.line << ":" << place.column << ": note: " << related.message;
        card.steps.push_back(std::move(place));
    }
    // Nothing is hidden when the message is short and has no other places
    if (!card.steps.empty() || card.message.length() + 20 < diagnostic.GetMessage().length()) {
        card.full = full;
    }
    return card;
}

bool Manager::ShowProblemTip(IEditor* editor)
{
    const int pos = editor->GetPosAtMousePointer();
    if (pos == wxNOT_FOUND) {
        return false;
    }

    auto ctrl = editor->GetCtrl();
    std::vector<ProblemCard> cards;
    int fix_line = wxNOT_FOUND;
    const auto iter = m_diagnostics.find(editor->GetRemotePathOrLocal());
    if (iter != m_diagnostics.end()) {
        for (const LSP::Diagnostic& diagnostic : iter->second) {
            if (diagnostic.GetSeverity() == LSP::DiagnosticSeverity::Hint || IsNote(diagnostic)) {
                continue;
            }
            const auto [start, end] = GetProblemRange(ctrl, diagnostic);
            if (pos < start || pos >= end) {
                continue;
            }
            cards.push_back(MakeProblemCard(editor, diagnostic));
            const int line = diagnostic.GetRange().GetStart().GetLine();
            const auto fixable = m_fixable.find(editor->GetRemotePathOrLocal());
            if ((m_bulbs.path == editor->GetRemotePathOrLocal() && m_bulbs.lines.contains(line)) ||
                (fixable != m_fixable.end() && fixable->second.contains(GetProblemKey(diagnostic)))) {
                fix_line = line;
            }
        }
    }
    // The errors first, and the cause before what follows from it
    std::ranges::stable_sort(
        cards, std::greater<>{}, [](const ProblemCard& card) { return std::pair{card.start_here, card.is_error}; });
    for (const auto& [range, problem] : GetBuildProblems(editor)) {
        if (pos >= range.first && pos < range.second) {
            cards.push_back(problem->card);
        }
    }
    if (cards.empty()) {
        return false;
    }
    editor->ShowProblemTip(cards, fix_line);
    return true;
}

void Manager::OnEditorConfigChanged(wxCommandEvent& event)
{
    event.Skip();
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        ShowUnusedCode(editor);
        m_bulbs.new_problems.insert(editor->GetRemotePathOrLocal());
    }
    m_bulbs.caret_path.clear();

    // The checks were switched on or off
    if (m_shutdown_in_progress || m_remoteHelper->IsRemoteWorkspaceOpened() || !ClangdChecks::WriteConfig()) {
        return;
    }
    std::vector<wxString> names;
    for (const auto& [name, _] : m_servers) {
        const auto& servers = LanguageServerConfig::Get().GetServers();
        auto iter = servers.find(name);
        if (iter != servers.end() &&
            ClangdChecks::IsClangd(StringUtils::BuildCommandArrayFromString(iter->second.GetCommand()))) {
            names.push_back(name);
        }
    }
    for (const wxString& name : names) {
        RestartServer(name);
    }
}

void Manager::ClearRestartCounters()
{
    m_restartCounters.clear();
    m_brokenServers.clear();
}

void Manager::OnBuildEnded(clBuildEvent& event) { event.Skip(); }

void Manager::StopServer(const wxString& name)
{
    LanguageServerProtocol::Ptr_t server = GetServerByName(name);
    if (!server) {
        return;
    }

    LSP_DEBUG() << "Stopping LSP server:" << name << endl;
    server->Stop();
    // Remove the old instance
    m_servers.erase(name);
    ClearServerDiagnostics(name);
}

void Manager::DeleteServer(const wxString& name)
{
    StopServer(name); // stop any server that goes by that name
    // Delete it's configuration entry
    LanguageServerConfig::Get().RemoveServer(name);
    LanguageServerConfig::Get().Save();
}

IEditor* Manager::FindEditor(const LSPEvent& event) const { return FindEditor(event.GetLocation().GetPath()); }

IEditor* Manager::FindEditor(const wxString& path) const
{
    if (path.empty()) {
        // A local file has an empty remote path
        return nullptr;
    }
    IEditor::List_t all_editors;
    clGetManager()->GetAllEditors(all_editors);
    for (IEditor* editor : all_editors) {
        if (compare_file_name(editor->GetFileName().GetFullPath(), path) ||
            compare_file_name(editor->GetRemotePath(), path)) {
            return editor;
        }
    }
    return nullptr;
}

LanguageServerProtocol::Ptr_t Manager::GetServerForLanguage(const wxString& lang)
{
    for (const auto& vt : m_servers) {
        const auto& s = vt.second;
        if (!s->IsHelper() && s->IsRunning() && s->IsLanguageSupported(lang)) {
            return s;
        }
    }
    return nullptr;
}

LanguageServerProtocol::Ptr_t Manager::GetServerForFileType(FileExtManager::FileType file_type)
{
    auto lang = LanguageServerProtocol::GetLanguageId(file_type);
    if (lang.empty()) {
        return nullptr;
    }
    return GetServerForLanguage(lang);
}

void Manager::OnDocumentSymbolsForHighlight(LSPEvent& event)
{
    LSP_DEBUG() << "LanguageServerCluster::OnDocumentSymbolsForHighlight called for file:" << event.GetFileName()
                << endl;
    IEditor* editor = FindEditor(event.GetFileName());
    if (!editor) {
        LSP_WARNING() << "Unable to colour editor:" << event.GetFileName() << endl;
        LSP_WARNING() << "Could not locate file" << endl;
    }
    CHECK_PTR_RET(editor);

    const auto& symbols = event.GetSymbolsInformation();
    wxString classes, variables, methods, others;
    for (const auto& si : symbols) {
        switch (si.GetKind()) {
        case LSP::kSK_Module:
        case LSP::kSK_Namespace:
        case LSP::kSK_Package:
        case LSP::kSK_Class:
        case LSP::kSK_Enum:
        case LSP::kSK_Interface:
        case LSP::kSK_Struct:
        case LSP::kSK_Object:
            classes << si.GetName() << " ";
            break;
        case LSP::kSK_Method:
        case LSP::kSK_Function:
            methods << si.GetName() << " ";
            break;
        case LSP::kSK_TypeParameter:
            others << si.GetName() << " ";
            break;
        case LSP::kSK_EnumMember:
        case LSP::kSK_Property:
        case LSP::kSK_Field:
        case LSP::kSK_Variable:
        case LSP::kSK_Constant:
            variables << si.GetName() << " ";
        default:
            break;
        }
    }
    LSP_DEBUG() << "Setting semantic highlight (using DocumentSymbolsRequest):" << endl;
    LSP_DEBUG() << "Classes  :" << classes << endl;
    LSP_DEBUG() << "Variables:" << variables << endl;
    LSP_DEBUG() << "Methods:" << methods << endl;
    editor->SetSemanticTokens(classes, variables, methods, others);
}

void Manager::OnOpenResourceShowing(clOpenResourceEvent& event)
{
    event.Skip();
    DiscoverWorkspaceType();
}

void Manager::DiscoverWorkspaceType()
{
    if (LanguageServerProtocol::workspace_file_type != FileExtManager::TypeOther) {
        return;
    }

    wxArrayString files;
    CHECK_PTR_RET(clWorkspaceManager::Get().GetWorkspace());

    clWorkspaceManager::Get().GetWorkspace()->GetWorkspaceFiles(files);
    if (files.empty()) {
        LSP_WARNING() << "Workspace contains no files" << endl;
        return;
    }

    // try to determine the workspace type by checking
    // for common files
    wxStringSet_t S;
    S.reserve(files.size());

    for (const auto& str : files) {
        wxFileName fn(str);
        S.insert(fn.GetFullName());
    }

    if (S.count("Cargo.toml")) {
        LanguageServerProtocol::workspace_file_type = FileExtManager::TypeRust;
        LSP_DEBUG() << "*** LSP: workspace type is set to Rust (found Cargo.toml)" << endl;

    } else if (S.count("Rakefile")) {
        LanguageServerProtocol::workspace_file_type = FileExtManager::TypeRuby;
        LSP_DEBUG() << "*** LSP: workspace type is set to Ruby (found Rakefile)" << endl;

    } else if (S.count("CMakeLists.txt")) {
        LanguageServerProtocol::workspace_file_type = FileExtManager::TypeSourceCpp;
        LSP_DEBUG() << "*** LSP: workspace type is set to C++ (found CMakeLists.txt)" << endl;
    }

    if (LanguageServerProtocol::workspace_file_type != FileExtManager::TypeOther) {
        return;
    }

    std::thread thr(
        [=](const wxArrayString& files, wxEvtHandler* owner) {
            // create a table for all the known file types
            int table[FileExtManager::TypeLast + 1];
            memset(table, 0, sizeof(table));

            // holds the index to the biggest file type found so far
            int cur_max = wxNOT_FOUND;
            FileExtManager::FileType cur_type = FileExtManager::TypeOther;

            std::unordered_set<int> acceptable_file_types = {
                FileExtManager::TypeSQL,
                FileExtManager::TypeShellScript,
                FileExtManager::TypeSourceC,
                FileExtManager::TypeSourceCpp,
                FileExtManager::TypeCSS,
                FileExtManager::TypeHeader,
                FileExtManager::TypeHtml,
                FileExtManager::TypeJS,
                FileExtManager::TypeJava,
                FileExtManager::TypeLua,
                FileExtManager::TypeRuby,
                FileExtManager::TypeRust,
                FileExtManager::TypePython,
                FileExtManager::TypeDart,
                FileExtManager::TypeTypeScript,
            };
            for (const wxString& file : files) {
                auto file_type = FileExtManager::GetType(file);
                if (file_type != FileExtManager::TypeOther &&
                    acceptable_file_types.count(file_type)) { // TypeOther is -1
                    table[file_type]++;
                    if (table[file_type] > cur_max) {
                        cur_type = file_type;
                        // update the current max
                        cur_max = table[file_type];
                    }
                }
            }
            owner->CallAfter(&Manager::SetWorkspaceType, cur_type);
        },
        files,
        this);
    thr.detach();
}

void Manager::OnEditorClosed(clCommandEvent& event)
{
    event.Skip();
    // clear the cache for the closed file
    m_symbols_to_file_cache.erase(event.GetFileName());
    m_diagnostics.erase(event.GetFileName());
    m_serverDiagnostics.erase(event.GetFileName());
    m_sentFiles.erase(event.GetFileName());
    m_bulbs.new_problems.erase(event.GetFileName());
    m_documentLinks.erase(event.GetFileName());
    m_pendingDocumentLinks.erase(event.GetFileName());
}

void Manager::OnAllEditorsClosed(wxCommandEvent& event)
{
    event.Skip();
    m_documentLinks.clear();
    m_pendingDocumentLinks.clear();
}

void Manager::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    UpdateNavigationBar();
    UpdateRustServer();
    StartServersForEditor(clGetManager()->GetActiveEditor());
    ShowBrokenServer(clGetManager()->GetActiveEditor());
    CheckFilesOnDisk();
    // keep the document links up to date for the editor context menu and Ctrl-click
    GetDocumentLinks(clGetManager()->GetActiveEditor());
}

void Manager::UpdateRustServer()
{
    if (m_shutdown_in_progress || !LanguageServerConfig::Get().IsEnabled() ||
        m_remoteHelper->IsRemoteWorkspaceOpened()) {
        return;
    }
    const auto& servers = LanguageServerConfig::Get().GetServers();
    const auto entry = servers.find(RustAnalyzer::NAME);
    const auto place = RustAnalyzer::FindPlace(clGetManager()->GetActiveEditor());
    if (entry == servers.end() || !place) {
        return;
    }
    if (!m_servers.contains(RustAnalyzer::NAME)) {
        StartServer(entry->second);
    } else if (*place != m_rustPlace) {
        RestartServer(RustAnalyzer::NAME);
    }
}

void Manager::OnCargoTrusted(clCommandEvent& event)
{
    event.Skip();
    UpdateRustServer();
    if (clPython::IsProject(event.GetFileName())) {
        // The server must learn the Python of the environment now
        clLanguageServerEvent restart(wxEVT_LSP_RESTART);
        restart.SetLspName(PythonTools::BASEDPYRIGHT);
        EventNotifier::Get()->AddPendingEvent(restart);
    }
}

void Manager::OnCargoSetupDone(clCommandEvent& event)
{
    event.Skip();
    RustAnalyzer::Configure(true);
    ClearRestartCounters();
    StopServer(RustAnalyzer::NAME);
    UpdateRustServer();
}

void Manager::OnRefreshNeeded(const wxString& server_name)
{
    auto server = GetServerByName(server_name);
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (server && editor && server->IsLanguageSupported(LanguageServerProtocol::GetLanguageId(*editor))) {
        // The other editors ask when they are shown
        RequestInlayHints(editor);
        server->SendSemanticTokensRequest(*editor);
    }
}

void Manager::StartServersForEditor(IEditor* editor)
{
    CHECK_COND_RET(!m_shutdown_in_progress);
    // The servers of a workspace are started when the workspace is opened
    if (editor == nullptr || clWorkspaceManager::Get().IsWorkspaceOpened() ||
        !LanguageServerConfig::Get().IsEnabled() || GetServerForEditor(*editor)) {
        return;
    }

    const wxString language = LanguageServerProtocol::GetLanguageId(*editor);
    for (const auto& [name, entry] : LanguageServerConfig::Get().GetServers()) {
        // A server that is in the list already was stopped by the user, or it is broken
        if (!m_servers.contains(name) && entry.GetLanguages().Index(language) != wxNOT_FOUND) {
            StartServer(entry);
        }
    }
}

void Manager::UpdateNavigationBar()
{
    auto editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    wxString fullpath = editor->GetRemotePathOrLocal();
    if (m_symbols_to_file_cache.count(fullpath) == 0) {
        return;
    }

    const auto& symbols = m_symbols_to_file_cache.find(fullpath)->second;
    clGetManager()->GetNavigationBar()->UpdateScopesForCurrentEditor(symbols);
}

void Manager::OnWorkspaceScanCompleted(clWorkspaceEvent& event)
{
    event.Skip();
    LSP_DEBUG() << "==> LanguageServerCluster: workspace file scanned completed." << endl;
    if (event.IsRemote()) {
        LSP_DEBUG() << "==> LanguageServerCluster: remote workspace. nothing to be done here" << endl;
        return;
    }
    LanguageServerProtocol::workspace_file_type = FileExtManager::TypeOther;
    DiscoverWorkspaceType();
    Reload();
}

void Manager::OnMarginClicked(clEditorEvent& event)
{
    auto cd = dynamic_cast<DiagnosticsData*>(event.GetUserData());
    if (cd == nullptr) {
        // not ours
        event.Skip();
        return;
    }

    CHECK_PTR_RET(clGetManager());
    auto editor = clGetManager()->GetActiveEditor();

    CHECK_PTR_RET(editor);
    // only offer fixes for the clicked line, not refactorings
    wxArrayString only;
    only.Add("quickfix");
    RequestActionsInLine(editor, event.GetLineNumber(), only);
}

void Manager::OnCodeActions(wxCommandEvent& event)
{
    wxUnusedVar(event);
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);
    editor->GetCtrl()->EnsureCaretVisible();
    RequestActionsAtCaret(editor);
}

void Manager::RequestActionsInLine(IEditor* editor, int line, const wxArrayString& only)
{
    auto ctrl = editor->GetCtrl();
    if (ctrl->GetCurrentLine() != line) {
        int pos = ctrl->GetLineIndentPosition(line);
        const auto iter = m_diagnostics.find(editor->GetRemotePathOrLocal());
        if (iter != m_diagnostics.end()) {
            int column = -1;
            for (const auto& diag : iter->second) {
                const auto& start = diag.GetRange().GetStart();
                if (start.GetLine() == line && (column == -1 || start.GetCharacter() < column)) {
                    column = start.GetCharacter();
                }
            }
            if (column != -1) {
                pos = std::min(ctrl->PositionRelativeCodeUnits(ctrl->PositionFromLine(line), column),
                               ctrl->GetLineEndPosition(line));
            }
        }
        ctrl->GotoPos(pos);
    }
    editor->SetActive();
    RequestActionsAtCaret(editor, only);
}

void Manager::RequestActionsAtCaret(IEditor* editor, const wxArrayString& only)
{
    // the selection, or the caret position when nothing is selected
    auto ctrl = editor->GetCtrl();
    int start_pos = ctrl->GetSelectionStart();
    int end_pos = ctrl->GetSelectionEnd();
    LSP::Range range{
        LSP::Position{ctrl->LineFromPosition(start_pos), editor->GetColumnInChars(start_pos)},
        LSP::Position{ctrl->LineFromPosition(end_pos), editor->GetColumnInChars(end_pos)},
    };

    // send the diagnostics that overlap the range, so the server can offer fixes for them
    std::vector<LSP::Diagnostic> diags;
    std::vector<LSP::Diagnostic> others; // the other problems of the line
    auto iter = m_diagnostics.find(editor->GetRemotePathOrLocal());
    if (iter != m_diagnostics.end()) {
        for (const auto& diag : iter->second) {
            if (diag.GetRange().GetStart() <= range.GetEnd() && range.GetStart() <= diag.GetRange().GetEnd()) {
                diags.push_back(diag);
            } else if (start_pos == end_pos && diag.GetRange().GetStart().GetLine() == range.GetStart().GetLine()) {
                others.push_back(diag);
            }
        }
    }
    RequestCodeActions(editor, range, diags, only, others);
}

std::vector<LSP::Range> Manager::GetRelatedRanges(const LSP::Diagnostic& diagnostic, const wxString& path)
{
    std::vector<LSP::Range> ranges;
    const nlohmann::json json = diagnostic.ToJSON();
    const auto places = json.find("relatedInformation");
    if (places == json.end() || !places->is_array()) {
        return ranges;
    }
    JSON root(wxString::FromUTF8(places->dump()));
    const JSONItem items = root.toElement();
    for (int i = 0; i < items.arraySize(); ++i) {
        LSP::Location location;
        location.FromJSON(items.arrayItem(i).namedObject("location"));
        if (location.GetPath() == path) {
            ranges.push_back(location.GetRange());
        }
    }
    return ranges;
}

void Manager::RequestCodeActions(IEditor* editor,
                                 const LSP::Range& range,
                                 const std::vector<LSP::Diagnostic>& diags,
                                 const wxArrayString& only,
                                 const std::vector<LSP::Diagnostic>& others)
{
    constexpr int kTimeoutMs = 3000;
    constexpr size_t kMaxOthers = 8;
    m_codeActionsTimer.Stop(); // it belongs to the last request
    m_pendingCodeActions = {};
    m_pendingCodeActions.path = editor->GetRemotePathOrLocal();
    m_pendingCodeActions.modification_count = editor->GetModificationCount();
    for (const auto* problems : {&diags, &others}) {
        for (const auto& diagnostic : *problems) {
            if (!m_pendingCodeActions.missing_header.empty()) {
                break;
            }
            m_pendingCodeActions.missing_header = GetMissingHeader(diagnostic);
            if (m_pendingCodeActions.missing_header.empty()) {
                m_pendingCodeActions.missing_header = GetMissingCrate(diagnostic);
                m_pendingCodeActions.is_crate = !m_pendingCodeActions.missing_header.empty();
            }
            if (m_pendingCodeActions.missing_header.empty()) {
                m_pendingCodeActions.missing_header = GetMissingModule(diagnostic);
                m_pendingCodeActions.is_python = !m_pendingCodeActions.missing_header.empty();
            }
        }
    }
    for (const auto* problems : {&diags, &others}) {
        for (const auto& diagnostic : *problems) {
            for (const wxString& header : FindProjectIncludes(editor, diagnostic)) {
                auto& includes = m_pendingCodeActions.includes;
                if (std::ranges::find(includes, header) == includes.end()) {
                    includes.push_back(header);
                }
            }
        }
    }
    wxArrayString only_fixes;
    only_fixes.Add("quickfix");
    for (const auto& server : GetServersForEditor(*editor)) {
        if (server->IsInitialized() && server->IsCodeActionSupported()) {
            m_pendingCodeActions.servers.insert(server->GetName());
            server->SendCodeActionRequest(*editor, range, diags, only);
            for (size_t i = 0; i < std::min(others.size(), kMaxOthers); ++i) {
                m_pendingCodeActions.servers.insert(server->GetName());
                server->SendCodeActionRequest(*editor, others[i].GetRange(), {others[i]}, only_fixes);
            }
            if (server->GetName() != RustAnalyzer::NAME) {
                continue;
            }
            // The compiler of Rust says "`x` is not mutable" where x is changed, and has the fix where x is declared
            for (const auto* problems : {&diags, &others}) {
                for (const auto& diagnostic : *problems) {
                    for (const auto& related : GetRelatedRanges(diagnostic, m_pendingCodeActions.path)) {
                        m_pendingCodeActions.servers.insert(server->GetName());
                        server->SendCodeActionRequest(*editor, related, {}, only_fixes);
                    }
                }
            }
        }
    }
    if (m_pendingCodeActions.servers.empty()) {
        ShowCodeActions();
        return;
    }
    // do not wait forever for a server that hangs
    m_codeActionsTimer.StartOnce(m_pendingCodeActions.servers.size() > 1 ? kTimeoutMs : 3 * kTimeoutMs);
}

void Manager::OnCodeActionAvailable(LSPEvent& event)
{
    event.Skip();
    if (event.GetInt() != 0) {
        OnLightBulbActions(event);
        return;
    }
    const auto waiting = m_pendingCodeActions.servers.find(event.GetServerName());
    if (event.GetFileName() != m_pendingCodeActions.path || waiting == m_pendingCodeActions.servers.end()) {
        return; // too late, or the reply to an older request
    }
    m_pendingCodeActions.servers.erase(waiting);

    for (const auto& action : event.GetCodeActions()) {
        // disabled actions can not be applied
        if (action.IsDisabled()) {
            LSP_DEBUG() << "Skipping disabled code action:" << action.GetTitle() << "-" << action.GetDisabledReason()
                        << endl;
            continue;
        }
        // Two requests to one server can have the same answer
        const bool is_known = std::ranges::any_of(m_pendingCodeActions.actions, [&](const auto& p) {
            return p.first == event.GetServerName() && p.second.GetTitle() == action.GetTitle();
        });
        if (!is_known) {
            m_pendingCodeActions.actions.emplace_back(event.GetServerName(), action);
        }
    }

    if (m_pendingCodeActions.servers.empty()) {
        ShowCodeActions();
    }
}

void Manager::OnCodeActionsTimeout(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (!m_pendingCodeActions.servers.empty()) {
        ShowCodeActions();
    }
}

bool Manager::IsTextUnchanged(const wxString& path, wxUint64 modification_count) const
{
    const IEditor* editor = FindEditor(path);
    if (editor && editor->GetModificationCount() == modification_count) {
        return true;
    }
    clGetManager()->SetStatusMessage(_("The text was changed in the meantime, nothing was done. Try again"), 5);
    return false;
}

namespace
{
enum class ActionGroup {
    kFix,      // for a problem at the caret
    kRefactor, // everything that changes the code at the caret
    kFile,     // for the whole file
    kHide,     // comments that hide a problem
};

ActionGroup GetActionGroup(const LSP::CodeAction& action)
{
    const wxString& title = action.GetTitle();
    // "add parentheses around the assignment to silence this warning" changes nothing that the program does
    if (title.Contains("# pyright: ignore") || title.EndsWith("Disable for this line") ||
        title.Contains(" to silence ")) {
        return ActionGroup::kHide;
    }
    const wxString& kind = action.GetKind();
    return kind.StartsWith("source.") ? ActionGroup::kFile
                                      : (kind.StartsWith("quickfix") ? ActionGroup::kFix : ActionGroup::kRefactor);
}
} // namespace

int Manager::ChooseCodeAction(IEditor* editor, const PendingCodeActions& pending)
{
    constexpr int kMaxLength = 90;
    struct Group {
        wxString title;
        const char* bitmap;
    };
    const std::map<ActionGroup, Group> groups = {{ActionGroup::kFix, {_("Quick Fix"), "lightbulb"}},
                                                 {ActionGroup::kRefactor, {_("Refactor"), "wand"}},
                                                 {ActionGroup::kFile, {_("Whole File"), "mime-txt"}},
                                                 {ActionGroup::kHide, {_("Hide the Problem"), "minus"}}};
    wxMenu menu;
    const auto add = [&menu](int id, const wxString& title, const wxString& bitmap) {
        const wxString text =
            static_cast<int>(title.length()) > kMaxLength ? title.Left(kMaxLength) + wxUniChar(0x2026) : title;
        auto* item = new wxMenuItem(&menu, id, wxControl::EscapeMnemonics(text));
        item->SetBitmap(clGetManager()->GetStdIcons()->LoadBitmap(bitmap));
        menu.Append(item);
    };
    const auto add_title = [&menu](const wxString& title) {
        if (menu.GetMenuItemCount() > 0) {
            menu.AppendSeparator();
        }
        menu.Append(wxID_ANY, title)->Enable(false);
    };

    // The ids are not the indexes: 0 is also "nothing chosen"
    constexpr int kFirstId = 1;
    const int count = static_cast<int>(pending.actions.size());
    if (!pending.missing_header.empty()) {
        add_title(_("Library"));
        add(kFirstId + count,
            wxString::Format(pending.is_crate || pending.is_python ? _("Add the library \"%s\"...")
                                                                   : _("Add the library for <%s>..."),
                             pending.missing_header),
            "download");
    }
    if (!pending.includes.empty()) {
        add_title(_("Project Header"));
        for (size_t i = 0; i < pending.includes.size(); ++i) {
            add(kFirstId + count + 1 + static_cast<int>(i),
                wxString::Format(_("Include \"%s\""), pending.includes[i]),
                "lightbulb");
        }
    }
    std::optional<ActionGroup> last;
    for (int i = 0; i < count; ++i) {
        const auto& action = pending.actions[i].second;
        const auto group = GetActionGroup(action);
        if (group != last) {
            add_title(groups.at(group).title);
            last = group;
        }
        add(kFirstId + i, action.GetTitle(), groups.at(group).bitmap);
    }

    // Below the line of the caret, so that the code stays visible
    auto ctrl = editor->GetCtrl();
    wxPoint pt = ctrl->PointFromPosition(ctrl->GetCurrentPos());
    pt.x = std::clamp(pt.x, 0, ctrl->GetClientSize().x);
    pt.y = std::clamp(pt.y + ctrl->TextHeight(ctrl->GetCurrentLine()), 0, ctrl->GetClientSize().y);
#ifdef __WXGTK__
    // Enter takes the first one
    wxTheApp->CallAfter([shell = GTK_MENU_SHELL(g_object_ref(menu.m_menu))] {
        gtk_menu_shell_select_first(shell, TRUE);
        g_object_unref(shell);
    });
#endif
    const int id = ctrl->GetPopupMenuSelectionFromUser(menu, pt);
    return id == wxID_NONE ? wxNOT_FOUND : id - kFirstId;
}

void Manager::ShowCodeActions()
{
    m_codeActionsTimer.Stop();
    PendingCodeActions pending;
    std::swap(pending, m_pendingCodeActions);

    auto& actions = pending.actions;
    // Not an action of a server, so it is not in the list of actions
    const bool can_add_library = !pending.missing_header.empty();
    // A server that offers the same header is enough
    std::erase_if(pending.includes, [&actions](const wxString& header) {
        return std::ranges::any_of(actions, [&header](const auto& p) {
            const wxString& title = p.second.GetTitle();
            return title.Contains("nclude \"" + header + "\"") || title.Contains("/" + header + "\"");
        });
    });
    if (actions.empty() && !can_add_library && pending.includes.empty()) {
        clGetManager()->SetStatusMessage(_("No code actions available"), 3);
        return;
    }

    // The edits are for the text that was sent to the servers
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (!editor || editor->GetRemotePathOrLocal() != pending.path) {
        return; // the user went to another file in the meantime
    }
    if (!IsTextUnchanged(pending.path, pending.modification_count)) {
        return;
    }

    std::ranges::stable_sort(actions, std::less<>{}, [](const auto& p) {
        return std::pair{GetActionGroup(p.second), !p.second.IsPreferred()};
    });
    const int selected = ChooseCodeAction(editor, pending);
    if (selected == wxNOT_FOUND) {
        return;
    }
    if (selected > static_cast<int>(actions.size())) {
        if (IsTextUnchanged(pending.path, pending.modification_count)) {
            AddInclude(editor, pending.includes[selected - actions.size() - 1]);
        }
        return;
    }
    if (selected == static_cast<int>(actions.size())) {
        AddLibrary(pending.missing_header, pending.is_crate, pending.is_python);
        return;
    }

    // The file can be loaded again from the disk while the menu is open
    if (!IsTextUnchanged(pending.path, pending.modification_count)) {
        return;
    }

    const auto& [server_name, action] = actions[selected];
    if (action.NeedsResolve()) {
        auto server = GetServerByName(server_name);
        CHECK_PTR_RET(server);

        if (server->IsCodeActionResolveSupported()) {
            // the edit is applied when the resolved action arrives, see OnCodeActionResolved
            m_resolvedCodeAction = {pending.path, pending.modification_count};
            server->SendCodeActionResolveRequest(pending.path, action);
            return;
        }
        LSP_WARNING() << "Code action has no edit and the server does not support codeAction/resolve:"
                      << action.GetTitle() << endl;
    }

    ApplyCodeAction(server_name, pending.path, action);
}

void Manager::AddLibrary(const wxString& header, bool is_crate, bool is_python)
{
    wxCommandEvent event{wxEVT_MENU,
                         is_crate    ? XRCID("add_crate")
                         : is_python ? XRCID("add_pypi")
                                     : XRCID("add_library")};
    event.SetString(header);
    EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
}

void Manager::OnCodeActionResolved(LSPEvent& event)
{
    event.Skip();
    if (event.GetCodeActions().empty() || event.GetFileName() != m_resolvedCodeAction.first ||
        !IsTextUnchanged(m_resolvedCodeAction.first, m_resolvedCodeAction.second)) {
        return;
    }
    ApplyCodeAction(event.GetServerName(), event.GetFileName(), event.GetCodeActions()[0]);
}

void Manager::ApplyCodeAction(const wxString& server_name, const wxString& filepath, const LSP::CodeAction& action)
{
    // apply the edit first, then run the command
    if (!action.GetEdit().empty()) {
        LSPEvent edit_event{wxEVT_LSP_EDIT_FILES};
        edit_event.SetChanges(action.GetEdit());
        edit_event.SetAnswer(false); // Do not prompt the user
        ProcessEvent(edit_event);
    }

    if (!action.GetCommand().has_value()) {
        return;
    }

    auto server = GetServerByName(server_name);
    CHECK_PTR_RET(server);

    server->SendWorkspaceExecuteCommand(filepath, *action.GetCommand());
}

namespace
{
bool IsRemoteWorkspace()
{
    return clWorkspaceManager::Get().IsWorkspaceOpened() && clWorkspaceManager::Get().GetWorkspace()->IsRemote();
}

IEditor* OpenEditor(const wxString& filepath)
{
#if USE_SFTP
    if (IsRemoteWorkspace()) {
        return clSFTPManager::Get().OpenFile(filepath, clWorkspaceManager::Get().GetWorkspace()->GetSshAccount());
    }
#endif
    return clGetManager()->OpenFile(filepath);
}

/// Return `path` as it is after `old_path` was renamed to `new_path`. `old_path` can be a file or a folder
wxString MapRenamedPath(const wxString& path, const wxString& old_path, const wxString& new_path)
{
    if (path == old_path) {
        return new_path;
    }
    wxString rest;
    if (path.StartsWith(old_path + wxFILE_SEP_PATH, &rest)) {
        return new_path + wxFILE_SEP_PATH + rest;
    }
    return path;
}

bool ApplyTextEdits(const LSP::WorkspaceEditChange& change, wxString* error)
{
    if (change.edits.empty()) {
        return true;
    }

    IEditor* editor = OpenEditor(change.path);
    if (!editor) {
        *error = wxString::Format(_("Could not open file: %s"), change.path);
        return false;
    }

    editor->ApplyTextEdits(change.edits);
    editor->Save();
    return true;
}

/// Create an empty file. The text edits that follow fill it
bool ApplyCreateFile(const LSP::WorkspaceEditChange& change, wxString* error)
{
    wxFileName fn{change.path};
    if (wxFileName::Exists(change.path)) {
        if (!change.overwrite) {
            if (change.ignore_if_exists) {
                return true;
            }
            *error = wxString::Format(_("File already exists: %s"), change.path);
            return false;
        }

        // An open editor would keep the old content
        IEditor* editor = clGetManager()->FindEditor(change.path);
        if (editor) {
            editor->SetEditorText(wxEmptyString);
            if (!editor->Save()) {
                *error = wxString::Format(_("Could not write file: %s"), change.path);
                return false;
            }
            return true;
        }
    }

    if (!wxFileName::Mkdir(fn.GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL) ||
        !FileUtils::WriteFileContent(fn, wxEmptyString)) {
        *error = wxString::Format(_("Could not create file: %s"), change.path);
        return false;
    }

    clFileSystemEvent created_event(wxEVT_FILE_CREATED);
    created_event.SetPath(change.path);
    created_event.SetFileName(fn.GetFullName());
    created_event.GetPaths().Add(change.path);
    EventNotifier::Get()->AddPendingEvent(created_event);
    return true;
}

/// Rename a file or a folder. The editors of the files that move are closed and opened again with the new path, so
/// the editor and the language server use the new path
bool ApplyRenameFile(const LSP::WorkspaceEditChange& change, wxString* error)
{
    const wxString& old_path = change.path;
    const wxString& new_path = change.new_path;
    bool is_folder = wxFileName::DirExists(old_path);
    if (!is_folder && !wxFileName::FileExists(old_path)) {
        *error = wxString::Format(_("Can not rename %s: it does not exist"), old_path);
        return false;
    }

    bool replace = false;
    if (wxFileName::Exists(new_path)) {
        if (!change.overwrite) {
            if (change.ignore_if_exists) {
                return true;
            }
            *error = wxString::Format(_("Can not rename %s: %s already exists"), old_path, new_path);
            return false;
        }
        if (is_folder) {
            *error = wxString::Format(_("Can not rename %s: folder %s already exists"), old_path, new_path);
            return false;
        }
        replace = true;
    }

    // Save and close the editors of the moving files, and the editor of a file that is replaced
    std::vector<std::pair<wxString, wxString>> moved_editors; // old path, new path
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        wxString path = editor->GetFileName().GetFullPath();
        if (replace && path == new_path) {
            clGetManager()->CloseEditor(editor, false);
            continue;
        }

        wxString moved_path = MapRenamedPath(path, old_path, new_path);
        if (moved_path == path) {
            continue;
        }
        if (editor->IsEditorModified() && !editor->Save()) {
            *error = wxString::Format(_("Can not rename %s: could not save %s"), old_path, path);
            return false;
        }
        moved_editors.push_back({path, moved_path});
        clGetManager()->CloseEditor(editor, false);
    }

    bool renamed = false;
    if (wxFileName::Mkdir(wxFileName{new_path}.GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) {
        // Let plugins do the rename (for example, a source control plugin)
        clFileSystemEvent rename_event(wxEVT_FILE_RENAMED);
        rename_event.SetPath(old_path);
        rename_event.SetNewpath(new_path);
        if (!EventNotifier::Get()->ProcessEvent(rename_event)) {
            renamed = ::wxRenameFile(old_path, new_path, replace);
        } else {
            renamed = wxFileName::Exists(new_path);
        }
    }

    // Open the closed editors again
    for (const auto& [editor_old_path, editor_new_path] : moved_editors) {
        clGetManager()->OpenFile(renamed ? editor_new_path : editor_old_path);
    }

    if (!renamed) {
        *error = wxString::Format(_("Could not rename %s to %s"), old_path, new_path);
        return false;
    }
    return true;
}
} // namespace

void Manager::OnApplyEdits(LSPEvent& event)
{
    // The reply to "Rename Symbol" has the file and its version
    if (!event.GetFileName().empty() && !IsTextUnchanged(event.GetFileName(), event.GetModificationCount())) {
        return;
    }

    wxString failure_reason;
    bool applied = ApplyEdits(event.GetChanges(), event.IsAnswer(), &failure_reason);

    if (!event.GetRequestId().has_value()) {
        return;
    }

    // the edit came from a `workspace/applyEdit` request, tell the server whether it was applied
    auto server = GetServerByName(event.GetServerName());
    CHECK_PTR_RET(server);
    server->SendApplyEditResult(*event.GetRequestId(), applied, failure_reason);
}

void Manager::OnTypeFormatted(LSPEvent& event)
{
    event.Skip();
    auto where = m_pendingDocBlocks.find(event.GetFileName());
    if (where == m_pendingDocBlocks.end()) {
        return;
    }
    size_t sent_text_hash = where->second;
    m_pendingDocBlocks.erase(where);

    IEditor* editor = FindEditor(event.GetFileName());
    CHECK_PTR_RET(editor);

    // the edits are for the text that was sent to the server. Drop them if the user typed on
    if (std::hash<wxString>{}(editor->GetEditorText()) != sent_text_hash) {
        return;
    }

    if (event.GetChanges().empty() || event.GetChanges().front().edits.empty()) {
        return;
    }
    const auto& edits = event.GetChanges().front().edits;

    // The docblock is the edit that covers the caret line. Edits above it (for example a `use` statement for a
    // `@throws` tag) move it down
    auto ctrl = editor->GetCtrl();
    int caret_line = ctrl->GetCurrentLine();
    std::optional<int> block_line;
    for (const auto& edit : edits) {
        const auto& range = edit.GetRange();
        if (range.GetStart().GetLine() <= caret_line && caret_line <= range.GetEnd().GetLine()) {
            block_line = range.GetStart().GetLine();
            break;
        }
    }

    // Use the EOL of the editor, and count the lines that are added above the docblock
    int lines_added_above = 0;
    std::vector<LSP::TextEdit> editor_edits = edits;
    for (auto& edit : editor_edits) {
        const auto& range = edit.GetRange();
        wxString text = edit.GetNewText();
        text.Replace("\r\n", "\n");
        auto lines = ::wxStringTokenize(text, "\n", wxTOKEN_RET_EMPTY_ALL);
        if (block_line.has_value() && range.GetEnd().GetLine() < *block_line) {
            lines_added_above +=
                static_cast<int>(lines.size()) - 1 - (range.GetEnd().GetLine() - range.GetStart().GetLine());
        }
        edit.SetNewText(StringUtils::clJoinLinesWithEOL(lines, editor->GetEOL()));
    }
    editor->ApplyTextEdits(editor_edits);
    editor->NotifyTextUpdated();

    if (!block_line.has_value()) {
        return;
    }

    // Put the caret on the empty description line, or at the end of the `/**` line when there is none
    int line = *block_line + lines_added_above;
    wxString next_line = ctrl->GetLine(line + 1);
    next_line.Trim().Trim(false);
    if (next_line == "*") {
        ++line;
    }
    editor->SetCaretAt(ctrl->GetLineEndPosition(line));
    ctrl->ChooseCaretX();
}

bool Manager::ApplyEdits(const LSP::WorkspaceEditChangeList& changes, bool prompt, wxString* failure_reason)
{
    wxBusyCursor bc;
    if (changes.empty()) {
        LSP_WARNING() << "Apply Edits event was called with 0 changes" << endl;
        return true;
    }

    wxStringSet_t files;
    bool has_resource_operations = false;
    for (const auto& change : changes) {
        files.insert(change.path);
        if (change.kind != LSP::WorkspaceEditChange::Kind::kEdit) {
            has_resource_operations = true;
        }
    }

    if (has_resource_operations && IsRemoteWorkspace()) {
        *failure_reason = _("This change creates or renames files. This is not supported in a remote workspace");
        ::wxMessageBox(*failure_reason, "CodeLite", wxICON_WARNING | wxOK | wxCENTER);
        return false;
    }

    // confirm with the user
    if (prompt && ::wxMessageBox(wxString::Format(wxPLURAL("This will update %zu file. Continue?",
                                                           "This will update %zu files. Continue?",
                                                           files.size()),
                                                  files.size()),
                                 "CodeLite",
                                 wxICON_QUESTION | wxCANCEL | wxYES_NO | wxYES_DEFAULT) != wxYES) {
        *failure_reason = "Cancelled by the user";
        return false;
    }

    bool applied = true;

    // A rename closes and opens editors again, so the active editor can only be restored by its path
    IEditor* active_editor = clGetManager()->GetActiveEditor();
    wxString active_path = active_editor ? active_editor->GetRemotePathOrLocal() : wxString{};
    int active_position = active_editor ? active_editor->GetCurrentPosition() : wxNOT_FOUND;

    {
        // lock the book
        wxWindowUpdateLocker book_locker{clGetManager()->GetMainNotebook()};

        // capture and restore the current editor state. Both lockers keep a pointer to the active editor, which
        // a rename may close
        std::optional<clEditorStateLocker> state_locker;
        std::optional<clEditorActiveLocker> active_locker;
        if (!has_resource_operations) {
            state_locker.emplace();
            active_locker.emplace();
        }

        for (const auto& change : changes) {
            wxString error;
            bool ok = true;
            switch (change.kind) {
            case LSP::WorkspaceEditChange::Kind::kEdit:
                ok = ApplyTextEdits(change, &error);
                break;
            case LSP::WorkspaceEditChange::Kind::kCreate:
                ok = ApplyCreateFile(change, &error);
                break;
            case LSP::WorkspaceEditChange::Kind::kRename:
                ok = ApplyRenameFile(change, &error);
                if (ok) {
                    active_path = MapRenamedPath(active_path, change.path, change.new_path);
                }
                break;
            case LSP::WorkspaceEditChange::Kind::kDelete:
                ok = false;
                error = wxString::Format(_("Deleting files is not supported: %s"), change.path);
                break;
            }

            if (!ok) {
                // the changes that follow may depend on this one (for example, edits to a renamed file), stop here
                LSP_ERROR() << error << endl;
                ::wxMessageBox(error + "\n" + _("The remaining changes were not applied"),
                               "CodeLite",
                               wxICON_ERROR | wxOK | wxCENTER);
                *failure_reason = error;
                applied = false;
                break;
            }
        }
    }

    if (!has_resource_operations) {
        return applied;
    }

    // restore the active editor
    if (!active_path.empty()) {
        IEditor* editor = OpenEditor(active_path);
        if (editor) {
            editor->SetCaretAt(std::min<long>(active_position, editor->GetCtrl()->GetLastPosition()));
            editor->GetCtrl()->EnsureCaretVisible();
        }
    }

    // the workspace has to see the new and the renamed files
    if (clFileSystemWorkspace::Get().IsOpen()) {
        if (clFileSystemWorkspace::Get().GetView()) {
            clFileSystemWorkspace::Get().GetView()->RefreshTree();
        }
        clFileSystemWorkspace::Get().FileSystemUpdated();
    }
    return applied;
}

void Manager::OnFileSaved(clCommandEvent& event)
{
    if (m_shutdown_in_progress) {
        return;
    }

    // always skipped
    event.Skip();

    // keep the document links up to date for the editor context menu and Ctrl-click
    GetDocumentLinks(FindEditor(event.GetFileName()));
}

void Manager::OnGoinDown(clCommandEvent& event)
{
    m_shutdown_in_progress = true;
    event.Skip();
    m_clangdTimer.reset();
    StopAll();
    if (m_quick_outline_dlg) {
        m_quick_outline_dlg->Destroy();
        m_quick_outline_dlg = nullptr;
    }
    m_remoteHelper.reset();
}

void Manager::OnRenameSymbol(wxCommandEvent& event)
{
    wxUnusedVar(event);
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    auto server = LSP::Manager::GetInstance().GetServerForEditor(*editor);
    CHECK_PTR_RET(server);

    server->RenameSymbol(*editor);
}

void Manager::OnFindReferences(wxCommandEvent& event)
{
    wxUnusedVar(event);
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    auto server = GetServerForEditor(*editor);
    CHECK_PTR_RET(server);

    server->FindReferences(*editor);
}
} // namespace LSP
