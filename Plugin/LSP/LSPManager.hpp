#pragma once

#include "ClangdConfigWatcher.hpp"
#include "CodeLiteRemoteHelper.hpp"
#include "LSP/LSPEvent.h"
#include "LSP/LanguageServerProtocol.h"
#include "LSP/RustAnalyzer.hpp"
#include "LSP/basic_types.h"
#include "LanguageServerEntry.h"
#include "Problems/ProblemCard.hpp"
#include "clWorkspaceEvent.hpp"
#include "cl_command_event.h"
#include "codelite_exports.h"
#include "database/entry.h"

#include <map>
#include <memory>
#include <set>
#include <unordered_set>
#include <vector>
#include <wx/event.h>
#include <wx/timer.h>
#include <wx/utils.h>
#include <wx/weakref.h>
#include <wx/window.h>

class wxStyledTextCtrl;

namespace LSP
{
class WXDLLIMPEXP_SDK Manager : public wxEvtHandler
{
public:
    using Ptr_t = std::shared_ptr<Manager>;
    enum class LogLevel {
        Error = 1,
        Warning = 2,
        Info = 3,
    };

    static LogLevel LogLevelFromInt(int level)
    {
        switch (level) {
        case 1:
            return LogLevel::Error;
        case 2:
            return LogLevel::Warning;
        default:
            return LogLevel::Info;
        }
    }

    void StartServer(const LanguageServerEntry& entry);
    void RestartServer(const wxString& name);

    void StopServer(const wxString& entry);
    void DeleteServer(const wxString& name);

    void StopAll(const std::unordered_set<wxString>& languages = {});
    void StartAll(const std::unordered_set<wxString>& languages = {});
    /**
     * @brief start the servers for the language of a file that is open without a workspace. Does nothing when a
     * workspace is open: it has its own servers
     */
    void StartServersForEditor(IEditor* editor);

    /// Start rust-analyzer when there is a Rust project or file, and start it again when it is for another project
    void UpdateRustServer();

    /// The server knows more than before, for example because it read the whole project: ask again for what it gives
    /// without an action of the user
    void OnRefreshNeeded(const wxString& server_name);

    void RestartAll(const std::unordered_set<wxString>& languages = {})
    {
        wxBusyCursor bc{};
        StopAll(languages);
        StartAll(languages);
    }

    void ClearAllDiagnostics();
    void SetWorkspaceType(FileExtManager::FileType type);

    /**
     * @brief convert LSP::SignatureHelp class to TagEntryPtrVector_t
     */
    void LSPSignatureHelpToTagEntries(TagEntryPtrVector_t& tags, const LSP::SignatureHelp& sighelp);
    /**
     * @brief restart language servers associated with a given languages
     */
    void Reload(const std::unordered_set<wxString>& languages = {});
    /// Return the main server for the file. Helper servers are never returned, see LanguageServerEntry::IsHelper()
    LanguageServerProtocol::Ptr_t GetServerForEditor(const IEditor& editor);
    /// Return every server for the file, the main one first
    std::vector<LanguageServerProtocol::Ptr_t> GetServersForEditor(const IEditor& editor);
    /// Return the server that formats this type of file: a helper wins over the main server
    LanguageServerProtocol::Ptr_t GetFormattingServer(FileExtManager::FileType file_type);
    /// Send the text of the editor to the helper servers
    void SyncHelpers(IEditor& editor);

    /**
     * @brief a server received this file. A server that starts later receives it too, see OnLSPInitialized()
     */
    void FileSent(const wxString& path) { m_sentFiles.insert(path); }
    /// Remember the diagnostics of one server for a file, and return the ones of all the servers together
    std::vector<LSP::Diagnostic> MergeDiagnostics(const wxString& server_name,
                                                  const wxString& path,
                                                  const std::vector<LSP::Diagnostic>& diagnostics);
    /// The server was stopped: remove its problems from the editors and from the "Problems" tab
    void ClearServerDiagnostics(const wxString& server_name);
    LanguageServerProtocol::Ptr_t GetServerByName(const wxString& name);
    LanguageServerProtocol::Ptr_t GetServerForLanguage(const wxString& lang);
    LanguageServerProtocol::Ptr_t GetServerForFileType(FileExtManager::FileType file_type);
    void ClearRestartCounters();
    static Manager& GetInstance();

    /// The header that is missing in this line of the file (counted from 0), for example "fmt/core.h". Can be empty
    wxString GetMissingHeader(const wxString& filepath, int line) const;
    /// The header or the Rust library that this problem is about. Can be empty
    struct MissingLibrary {
        wxString name; // a header like "fmt/core.h", a crate like "serde", or a module of Python
        bool is_crate = false;
        bool is_python = false;
        int line = 0;
    };
    std::vector<MissingLibrary> GetMissingLibraries(const wxString& filepath) const;
    /// The name of the Rust library that is not in the project, if the problem is about that. It is as in the code:
    /// "actix_web" can be "actix-web" on crates.io
    static wxString GetMissingCrate(const LSP::Diagnostic& diagnostic);
    /// The module of an "import" of Python that was not found, only the first part: "cv2", "google"
    static wxString GetMissingModule(const LSP::Diagnostic& diagnostic);
    void Initialise();

    //----------------------------
    // Completion API.
    //----------------------------

    /**
     * @brief Shows an outline view for the specified editor using the LSP server.
     *
     * Retrieves the LSP server associated with @c editor. If the server exists and
     * supports document symbols, it requests the symbols for both quick‑outline and
     * outline‑view contexts and displays the result via @c ShowQuickOutlineDialog.
     *
     * If no server is available or document symbols are unsupported, a
     * @c wxEVT_CC_SHOW_QUICK_OUTLINE event is queued so that other components can
     * handle the request.
     *
     * @param editor Pointer to the editor for which the outline view should be displayed.
     */
    void ShowOutlineView(IEditor* editor);

    /**
     * @brief ask the server to fill in the empty docblock at the caret (`textDocument/onTypeFormatting` with a
     * newline). The edits are applied when the reply arrives, unless the editor was changed meanwhile
     * @return false when the request was not sent (no server, or it does not format on a newline)
     */
    bool GenerateDocBlock(IEditor* editor);

    /**
     * @brief Attempts to locate the definition of the symbol under the caret in the given editor.
     *
     * The function first validates the @a editor pointer, then retrieves the appropriate LSP
     * server for the editor. If no server is available or the server does not support the
     * Document Symbols capability, the lookup is delegated to the traditional code‑completion
     * mechanism by posting a @c wxEVT_CC_FIND_SYMBOL event containing the word at the caret,
     * its position, and the file name.
     *
     * If a suitable server is found, the request is forwarded to the server via
     * @c server->FindDefinition(*editor). When the caret is on a document link (for example the file of an
     * @c include statement), the link is opened instead.
     *
     * @param editor Pointer to the editor instance where the symbol lookup should be performed.
     */
    void FindSymbol(IEditor* editor);

    /**
     * @brief return the document link at `pos` in the editor, from the links of the last reply
     * When the editor text changed since then, new links are requested and nothing is returned. The next call
     * after the reply arrives finds them
     */
    std::optional<LSP::DocumentLink> GetDocumentLinkAt(IEditor* editor, int pos);

    /**
     * @brief open the target of a document link: a file in an editor, a web page in the browser
     */
    void OpenDocumentLink(const LSP::DocumentLink& link);

    /**
     * @brief open the location in an editor, and update the navigation (back / forward)
     */
    void OpenLocation(const LSP::Location& location);

    /**
     * @brief show the definition, or the references, of the symbol at the caret below its line. The view is shown when
     * the reply of the server arrives, unless the caret moved to another line meanwhile
     */
    void Peek(IEditor* editor, LSP::PeekLocationsRequest::Kind kind);

    /**
     * @brief Finds the declaration of a symbol in the given editor.
     *
     * This function attempts to find the declaration of a symbol at the current
     * cursor position in the specified editor. If no language server is available
     * for the editor, it fires a code completion event to handle the request
     * through alternative means.
     *
     * @param editor The editor instance to search for declarations in
     */
    void FindDeclaration(IEditor* editor);
    /// Without a server that knows implementations, this goes to the definition
    void FindImplementation(IEditor* editor);

    /**
     * @brief Initiates code completion for the specified editor.
     *
     * Attempts to obtain an LSP server for the given editor and request code
     * completion. If no server is available or the cursor is inside a comment,
     * a fallback simple word‑completion event is triggered. The method also
     * ensures the editor's control currently has focus before delegating to the
     * server.
     *
     * @param editor Pointer to the editor where completion is requested. Must not be nullptr.
     * @param kind   The trigger kind indicating how the completion was invoked (e.g., user‑initiated).
     */
    void CodeComplete(IEditor* editor, LSP::CompletionItem::eTriggerKind kind);

    /// Ask for the documentation of a completion item, see LSP::CompletionItem::GetResolveJson()
    void ResolveCompletion(IEditor* editor, const wxString& item);

    /**
     * @brief send the changes of the editor to its servers, so the diagnostics match the text
     */
    void SendChanges(IEditor* editor);

    /**
     * @brief highlight every use of the symbol at the caret. The highlight is drawn when the reply of the server
     * arrives, unless the caret or the text changed meanwhile. Without a server, the same word is highlighted
     */
    void HighlightSymbolAtCaret(IEditor* editor);

    /**
     * @brief remove the highlight of the symbol
     */
    void ClearSymbolHighlight(IEditor* editor);

    /**
     * @brief select the next bigger part of the code around the selection: word, expression, statement, block...
     */
    void ExpandSelection(IEditor* editor);

    /**
     * @brief go back to the selection before the last ExpandSelection()
     */
    void ShrinkSelection(IEditor* editor);

    /**
     * @brief get new inlay hints for the editor. They are drawn when the reply of the server arrives, unless the text
     * changed meanwhile. Does nothing when the hints are disabled
     */
    void RequestInlayHints(IEditor* editor);

    /**
     * @brief Displays a function call tip (parameter hint) for the specified editor.
     *
     * The method obtains the appropriate language server for the editor. If a server
     * is available and the caret is not within a comment, the request is forwarded to
     * the server via `server->FunctionHelp(*editor)`. Otherwise, it falls back to the
     * legacy code‑completion system by emitting a `clCodeCompletionEvent` containing
     * the word at the caret, the current cursor position, and the file name.
     *
     * @param editor Pointer to the `IEditor` instance for which the call tip is requested.
     *               Must be non‑null; the function returns immediately if the pointer is invalid.
     */
    void FunctionCalltip(IEditor* editor);

    /**
     * @brief Shows a hover tooltip (type information tip) for the given editor.
     *
     * This function checks the validity of the provided @c IEditor pointer and ensures
     * that the current cursor position is not inside a comment. It then attempts to
     * obtain a code‑completion server associated with the editor. If a server is
     * available, the request is delegated to the server's @c HoverTip method.
     * Otherwise, a @c clCodeCompletionEvent of type @c wxEVT_CC_TYPEINFO_TIP is
     * created and queued, providing basic type‑info tooltip data.
     *
     * @param editor Pointer to the @c IEditor instance for which the hover tip
     *               should be displayed. Must not be @c nullptr.
     *
     * @note The function performs early returns if the editor pointer is invalid
     *       or if the cursor is currently inside a comment block.
     *
     * @return void
     */
    void HoverTip(IEditor* editor);

    /**
     * @brief Requests semantic token information for the given editor.
     *
     * This function retrieves the language server associated with the provided editor.
     * If no server is available, it dispatches a semantic highlighting event as a fallback.
     * Otherwise, it opens the editor on the server and sends a request to obtain semantic tokens.
     *
     * @param editor Pointer to the editor instance for which semantic tokens are requested.
     *
     * @note *Semantic tokens* are a standardized way for a language server to convey **fine‑grained, language‑aware
     * syntax‑highlighting information** to an editor (the LSP client).
     */
    void SemanticTokens(IEditor* editor);

    /// An error of the last build that has a place in the user's code. It is underlined in the editor
    struct BuildProblem {
        ProblemCard card;
        wxString line_text; // trimmed. Another text in this line means that the problem is old
    };
    /// Replace the errors of the last build, by file
    void SetBuildProblems(std::map<wxString, std::vector<BuildProblem>> problems);

    /**
     * @brief apply a workspace edit, in order. Stops at the first change that fails
     * @param prompt ask the user before changing the files
     * @param failure_reason set when the edit was not (fully) applied
     * @return true when every change was applied
     */
    bool ApplyEdits(const LSP::WorkspaceEditChangeList& changes, bool prompt, wxString* failure_reason);

    /**
     * @brief Sends a workspace symbols request to the appropriate language server.
     *
     * Retrieves the language server handling workspace files, verifies its existence,
     * and forwards a workspace symbols request using the provided filter string.
     *
     * @param filter The filter string used to constrain the workspace symbols search.
     */
    void WorkspaceSymbols(const wxString& filter);

    /// The same, but nothing is shown: `cb` gets the event `wxEVT_LSP_WORKSPACE_SYMBOLS`. Uses the server of any open
    /// file. False: no server can do it now
    bool FindSymbols(const wxString& filter, LSP::ResponseCallback cb);

    /**
     * @brief Initiates a lookup for the header file of the symbol under the caret in the given editor.
     *
     * The function first validates that {@code editor} is not {@code nullptr}. It then attempts to
     * retrieve a language server associated with the editor via {@code GetServerForEditor}. If a
     * server is available, the request is delegated to {@code server->FindDeclaration(*editor, true)}.
     * Otherwise, a {@code clCodeCompletionEvent} of type {@code wxEVT_CC_FIND_HEADER_FILE} is
     * constructed, populated with the word at the caret and the editor's file path, and dispatched
     * through {@code EventNotifier::Get()->ProcessEvent}. This allows other components to handle
     * the header search.
     *
     * @param editor Pointer to the {@link IEditor} instance used to obtain the current word and file
     *               path. Must be a valid (non‑null) pointer.
     */
    void FindHeaderFile(IEditor* editor);
    /**
     * @brief Requests document symbols from the LSP server for the given editor.
     *
     * This method validates the editor pointer, obtains the associated LSP server,
     * ensures that the server supports the Document Symbols capability, and then
     * sends a DocumentSymbols request for the outline view. A status message is
     * shown while the request is in progress.
     *
     * @param editor Pointer to the editor for which symbols are requested. Must not be `nullptr`.
     * @param cb Callback function that will be invoked with an `LSPEvent` containing the result of the request.
     *
     * @return `true` if the request was successfully dispatched, `false` if any of the
     *         pre‑conditions failed (e.g., `editor` is `nullptr`, no server is
     *         available, or the server does not support document symbols).
     */
    bool RequestSymbolsForEditor(IEditor* editor, LSP::ResponseCallback cb);

    /**
     * @brief Logs a message through the configured log sink.
     *
     * Forwards the supplied server name, message, and log level to the active
     * log sink if one is installed. If no log sink is configured, the function
     * returns immediately and does nothing.
     *
     * @param server_name const wxString& The name of the server associated with the log entry.
     * @param message const wxString& The log message to record.
     * @param level Manager::LogLevel The severity or category of the log message.
     *
     * @return void This function does not return a value.
     */
    void LogMessage(const wxString& server_name, const wxString& message, Manager::LogLevel level)
    {
        if (!m_logsink) {
            return;
        }
        m_logsink(server_name, message, level);
    }

    void SetLogSink(std::function<void(const wxString, const wxString&, Manager::LogLevel)> logsink)
    {
        m_logsink = std::move(logsink);
    }

protected:
    void OnSignatureHelp(LSPEvent& event);
    void OnHover(LSPEvent& event);
    void OnSymbolFound(LSPEvent& event);
    void OnCompletionReady(LSPEvent& event);
    void OnReparseNeeded(LSPEvent& event);
    void OnRestartNeeded(LSPEvent& event);
    void OnLSPInitialized(LSPEvent& event);
    void OnMethodNotFound(LSPEvent& event);
    void OnWorkspaceClosed(clWorkspaceEvent& event);
    void OnFileSaved(clCommandEvent& event);
    void OnWorkspaceOpen(clWorkspaceEvent& event);
    void OnCompileCommandsGenerated(clCommandEvent& event);
    void OnSetDiagnostics(LSPEvent& event);
    void OnClearDiagnostics(LSPEvent& event);
    void OnEditorConfigChanged(wxCommandEvent& event);
    /// Draw the unused names of the editor in grey
    void ShowUnusedCode(IEditor* editor);
    /// Draw a wavy line under the errors and warnings of the editor
    void UnderlineProblems(IEditor* editor);
    /// The margin marks and underlines of the server and of the last build
    void RedrawMarkers(IEditor* editor);
    void OnShowQuickOutlineDlg(LSPEvent& event);
    void OnOulineViewSymbols(LSPEvent& event);
    void OnSemanticTokens(LSPEvent& event);
    void OnDocumentSymbolsForHighlight(LSPEvent& event);
    void OnBuildEnded(clBuildEvent& event);
    void OnOpenResourceShowing(clOpenResourceEvent& event);
    void OnEditorClosed(clCommandEvent& event);
    /// Tell the user that a server for the language of this editor crashed too often
    void ShowBrokenServer(IEditor* editor);
    /// A file or a folder has a new path: it was renamed, moved or saved with another name
    void OnFileMoved(clFileSystemEvent& event);
    /// Send the open files at this path (a file or a folder) to the servers
    void OpenMovedFiles(const wxString& new_path);
    /// Remove the problems from the editors
    void ClearEditorsDiagnostics();
    /// Ask clangd to look for changed headers
    void CheckFilesOnDisk();
    /// Is the text of the file still the same? If not, tell the user that the result is not used
    bool IsTextUnchanged(const wxString& path, wxUint64 modification_count) const;
    void OnAllEditorsClosed(wxCommandEvent& event);
    void OnActiveEditorChanged(wxCommandEvent& event);
    void OnCargoTrusted(clCommandEvent& event);
    void OnCargoSetupDone(clCommandEvent& event);
    void OnWorkspaceScanCompleted(clWorkspaceEvent& event);
    void OnMarginClicked(clEditorEvent& event);
    void OnCodeActionAvailable(LSPEvent& event);
    void OnCodeActionsTimeout(wxTimerEvent& event);
    // The light bulbs, see LSPManagerLightBulbs.cpp
    void OnLightBulbTimer(wxTimerEvent& event);
    void OnLightBulbClicked(clEditorEvent& event);
    void OnLightBulbActions(LSPEvent& event);
    void AskForFixes(IEditor* editor);
    /// The other places in `path`, the file of this problem, that the server names for it
    static std::vector<LSP::Range> GetRelatedRanges(const LSP::Diagnostic& diagnostic, const wxString& path);
    void AskForCaretActions(IEditor* editor);
    bool HasProblemInLine(const wxString& path, int line) const;
    static bool IsNote(const LSP::Diagnostic& diagnostic);
    static wxString GetProblemKey(const LSP::Diagnostic& diagnostic);
    /// The characters that are underlined for this problem
    static std::pair<int, int> GetProblemRange(wxStyledTextCtrl* ctrl, const LSP::Diagnostic& diagnostic);
    /// The mouse is on an underline: show the messages. False when it is not
    bool ShowProblemTip(IEditor* editor);
    static ProblemCard MakeProblemCard(IEditor* editor, const LSP::Diagnostic& diagnostic);
    /// The errors of the build that still fit the text, with the characters to underline
    std::vector<std::pair<std::pair<int, int>, const BuildProblem*>> GetBuildProblems(IEditor* editor) const;
    std::map<wxString, std::vector<BuildProblem>> m_buildProblems; // by real path
    void ShowFixBulbs();
    bool HasCodeActions(IEditor* editor) const;
    void OnCodeActionResolved(LSPEvent& event);
    void OnApplyEdits(LSPEvent& event);
    void OnTypeFormatted(LSPEvent& event);
    void OnDocumentLinks(LSPEvent& event);
    void OnDocumentHighlights(LSPEvent& event);
    void ShowSymbolHighlight(IEditor* editor, const std::vector<LSP::DocumentHighlight>& highlights);
    bool HasErrors(IEditor* editor) const;
    void OnSelectionRanges(LSPEvent& event);
    void OnInlayHints(LSPEvent& event);
    void OnPeekLocations(LSPEvent& event);
    void OnGoinDown(clCommandEvent& event);

    void OnRenameSymbol(wxCommandEvent& event);
    void OnFindReferences(wxCommandEvent& event);
    void OnCodeActions(wxCommandEvent& event);
    void OnOpenDocumentLink(wxCommandEvent& event);
    void OnExpandSelection(wxCommandEvent& event);
    void OnShrinkSelection(wxCommandEvent& event);
    void OnToggleInlayHints(wxCommandEvent& event);
    void OnToggleInlayHintsUI(wxUpdateUIEvent& event);

    /// Look for changes on the disk that clangd does not see by itself
    void OnClangdTimer(wxTimerEvent& event);
    void OnAppActivated(wxActivateEvent& event);
    bool HasMissingInclude() const;
    /// The header of a "file not found" problem, or an empty text
    static wxString GetMissingHeader(const LSP::Diagnostic& diagnostic);
    void OnPeek(wxCommandEvent& event);

    /**
     * @brief ask for the document links of the editor
     * @param openAt open the link at this position when the reply arrives, else go to the definition
     * @return false when the request was not sent
     */
    bool RequestDocumentLinks(IEditor* editor, const std::optional<LSP::Position>& openAt = std::nullopt);

    /**
     * @brief return the document links of the editor, or nullptr when they are out of date (the editor text
     * changed since the last reply). Out of date links are requested again
     */
    const std::vector<LSP::DocumentLink>* GetDocumentLinks(IEditor* editor);

    void ShowQuickOutlineDialog(const LSPEvent& event);

    /**
     * @brief can the expand / shrink steps be used? Not when the text or the selection changed since the last step
     */
    bool IsSelectionStepsValid(IEditor* editor) const;

    /**
     * @brief build the steps from the current selection to the whole file, and select the first one that is bigger
     * @param ranges the parts of the code, from the server (may be empty)
     */
    void StartSelectionSteps(IEditor* editor, const std::vector<LSP::Range>& ranges);

    /// The code actions that arrived, and the servers that did not reply yet
    struct PendingCodeActions {
        wxString path;
        wxUint64 modification_count = 0;                           // of the text that was sent
        std::multiset<wxString> servers;                           // one entry for each reply that did not arrive yet
        std::vector<std::pair<wxString, LSP::CodeAction>> actions; // server name, action
        wxString missing_header;                                   // CodeLite can add its library
        bool is_crate = false;                                     // missing_header is the name of a Rust library
        bool is_python = false;                                    // missing_header is a module of Python
        std::vector<wxString> includes; // headers of the project that CodeLite found by itself
    };

    /**
     * @brief apply the edit of a code action, then send its command to the server
     */
    void ApplyCodeAction(const wxString& server_name, const wxString& filepath, const LSP::CodeAction& action);

    /**
     * @brief ask every server of the file for code actions. They are shown in one list when all the replies are here
     */
    void RequestCodeActions(IEditor* editor,
                            const LSP::Range& range,
                            const std::vector<LSP::Diagnostic>& diags,
                            const wxArrayString& only = {},
                            const std::vector<LSP::Diagnostic>& others = {});
    void ShowCodeActions();
    /// Show the actions as a menu at the caret. Returns the index of the chosen one, the number of actions for "Add
    /// Library", or wxNOT_FOUND
    int ChooseCodeAction(IEditor* editor, const PendingCodeActions& pending);
    /// Ask for everything that can be done at the caret, and for the fixes of the other problems in its line
    void RequestActionsAtCaret(IEditor* editor, const wxArrayString& only = {});
    /// The same for another line: the caret goes to its first problem
    void RequestActionsInLine(IEditor* editor, int line, const wxArrayString& only = {});
    /// Headers of the project that declare the unknown name of this problem of a C or C++ file
    std::vector<wxString> FindProjectIncludes(IEditor* editor, const LSP::Diagnostic& diagnostic) const;
    /// Add `#include "header"` to the file
    void AddInclude(IEditor* editor, const wxString& header);
    /// Open the "Add Library" window for this header
    void AddLibrary(const wxString& header, bool is_crate, bool is_python);

    /**
     * @brief find an editor either by local or remote path
     */
    IEditor* FindEditor(const wxString& path) const;
    IEditor* FindEditor(const LSPEvent& event) const;

    void DiscoverWorkspaceType();
    void UpdateNavigationBar();

    Manager();
    ~Manager() override;

    struct CrashInfo {
        size_t times{0};
        time_t last_crash{0};
    };

    std::unordered_map<wxString, LanguageServerProtocol::Ptr_t> m_servers;
    std::unordered_map<wxString, CrashInfo> m_restartCounters;
    /// Servers that crashed too often, and the user does not know it yet
    wxStringSet_t m_brokenServers;
    std::unordered_map<wxString, std::vector<LSP::SymbolInformation>> m_symbols_to_file_cache;
    /// the last diagnostics per file (remote or local path). The editor keeps only one per line
    std::unordered_map<wxString, std::vector<LSP::Diagnostic>> m_diagnostics;
    /// the last diagnostics per file and per server
    std::unordered_map<wxString, std::map<wxString, std::vector<LSP::Diagnostic>>> m_serverDiagnostics;
    PendingCodeActions m_pendingCodeActions;
    /// The file of the code action that waits for its edit, and the modification count of its text
    std::pair<wxString, wxUint64> m_resolvedCodeAction;
    wxTimer m_codeActionsTimer;
    struct LightBulbs {
        wxTimer timer;
        int last_id = 0;                           // 0 is for the actions that the user asked for
        std::unordered_set<wxString> new_problems; // files that need new bulbs
        // The questions about the problems of one file
        wxString path;
        wxUint64 modification_count = 0;
        std::unordered_map<int, std::pair<int, LSP::Diagnostic>> questions; // id -> line and problem
        std::unordered_set<wxString> fixable;   // errors with a fix that can be trusted, see GetProblemKey()
        int ticks = 0;                          // since the questions were sent
        std::set<int> lines;                    // with a fix
        // The caret, and the questions about it
        wxString caret_path;
        wxUint64 caret_modification_count = 0;
        std::pair<int, int> caret{wxNOT_FOUND, wxNOT_FOUND}; // the selection
        int caret_line = wxNOT_FOUND;
        bool is_caret_asked = false;
        bool has_caret_actions = false;
        std::unordered_set<int> caret_questions;
    };
    LightBulbs m_bulbs;
    /// The same for every file that was asked about
    std::unordered_map<wxString, std::unordered_set<wxString>> m_fixable;
    /// files that wait for a docblock (remote or local path), with the hash of the text that was sent
    std::unordered_map<wxString, size_t> m_pendingDocBlocks;
    struct DocumentLinks {
        wxUint64 modification_count = 0;
        std::vector<LSP::DocumentLink> links;
    };
    /// the document links per file (remote or local path), with the editor modification count they are for
    std::unordered_map<wxString, DocumentLinks> m_documentLinks;
    /// files with a document link request in flight (remote or local path), with the editor modification count that
    /// was sent
    std::unordered_map<wxString, wxUint64> m_pendingDocumentLinks;
    /// The steps of ExpandSelection() and ShrinkSelection()
    struct SelectionSteps {
        wxString path; // remote or local path
        wxUint64 modification_count = 0;
        std::vector<std::pair<int, int>> ranges; // positions in the editor, the smallest one first
        size_t current = 0;
    };
    SelectionSteps m_selectionSteps;
    /// The quick outline dialog, while it is open (it destroys itself)
    wxWeakRef<wxWindow> m_quick_outline_dlg;
    /// The peek view, while it is open (it destroys itself)
    wxWeakRef<wxWindow> m_peek_view;
    std::unique_ptr<CodeLiteRemoteHelper> m_remoteHelper;
    /// the files of the open tabs that a server knows (remote or local path)
    std::unordered_set<wxString> m_sentFiles;
    ClangdConfigWatcher m_clangdConfig;
    std::unique_ptr<wxTimer> m_clangdTimer;
    int m_clangdTicks{0};
    RustAnalyzer::Place m_rustPlace; // where rust-analyzer runs
    bool m_shutdown_in_progress{false};
    std::function<void(const wxString, const wxString&, Manager::LogLevel)> m_logsink{nullptr};
};
} // namespace LSP