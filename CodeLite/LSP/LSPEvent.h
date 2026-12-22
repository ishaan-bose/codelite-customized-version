#pragma once

#include "LSP/CallHierarchyItem.hpp"
#include "LSP/CompletionItem.h"
#include "LSP/basic_types.h"
#include "LSP/json_rpc_params.h"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <optional>
#include <vector>

#define LSP_LOG_ERROR 1
#define LSP_LOG_WARNING 2
#define LSP_LOG_INFO 3
#define LSP_LOG_LOG 4

class WXDLLIMPEXP_CL LSPEvent : public clCommandEvent
{
public:
    // https://microsoft.github.io/language-server-protocol/specifications/specification-3-17/#messageType

protected:
    LSP::Location m_location;
    wxString m_serverName;
    LSP::CompletionItem::Vec_t m_completions;
    LSP::SignatureHelp m_signatureHelp;
    LSP::Hover m_hover;
    std::vector<LSP::Diagnostic> m_diagnostics;
    std::vector<LSP::SymbolInformation> m_symbolsInformation;
    std::vector<LSP::SemanticTokenRange> m_semanticTokens;
    std::vector<LSP::Location> m_locations;     // used by wxEVT_LSP_REFERENCES
    std::vector<LSP::CodeAction> m_codeActions; // used by wxEVT_LSP_CODE_ACTIONS and wxEVT_LSP_CODE_ACTION_RESOLVED
    // used by wxEVT_LSP_EDIT_FILES (applied in order) and wxEVT_LSP_DOCUMENT_FORMATTED
    LSP::WorkspaceEditChangeList m_changes;
    std::vector<LSP::CallHierarchyItem> m_callHierarchyItems; // used by wxEVT_LSP_CALL_HIERARCHY_ITEMS
    std::optional<size_t> m_requestId; // used by wxEVT_LSP_EDIT_FILES. Set when the edit is a `workspace/applyEdit`
                                       // request from the server, which must be answered
    LSP::Progress m_progress;          // used by wxEVT_LSP_PROGRESS
    // used by wxEVT_LSP_DOCUMENT_LINKS: the links, the editor modification count they are for, and the position of the
    // link to open (if any)
    std::vector<LSP::DocumentLink> m_documentLinks;
    wxUint64 m_modificationCount = 0;
    std::optional<LSP::Position> m_openAt;
    std::vector<LSP::DocumentHighlight> m_documentHighlights; // used by wxEVT_LSP_DOCUMENT_HIGHLIGHTS
    std::vector<LSP::Range> m_selectionRanges;                // used by wxEVT_LSP_SELECTION_RANGES
    std::vector<LSP::InlayHint> m_inlayHints;                 // used by wxEVT_LSP_INLAY_HINTS
    bool m_incomplete = false; // used by wxEVT_LSP_COMPLETION_READY: more typing may give other completions
    int m_logMessageSeverity = LSP_LOG_INFO;
    LSP::CompletionItem::eTriggerKind m_triggerKind =
        LSP::CompletionItem::kTriggerKindInvoked; // CC response is due to 24x7 cc

public:
    LSPEvent(wxEventType commandType = wxEVT_NULL, int winid = 0);
    LSPEvent(const LSPEvent&) = default;
    LSPEvent& operator=(const LSPEvent&) = delete;
    ~LSPEvent() override = default;

    void SetTriggerKind(LSP::CompletionItem::eTriggerKind triggerKind) { this->m_triggerKind = triggerKind; }
    LSP::CompletionItem::eTriggerKind GetTriggerKind() const { return m_triggerKind; }

    void SetLogMessageSeverity(int sev) { m_logMessageSeverity = sev; }
    int GetLogMessageSeverity() const { return m_logMessageSeverity; }

    void SetProgress(const LSP::Progress& progress) { m_progress = progress; }
    const LSP::Progress& GetProgress() const { return m_progress; }

    void SetMessage(const wxString& message) { SetString(message); }
    wxString GetMessage() const { return GetString(); }

    void SetSemanticTokens(const std::vector<LSP::SemanticTokenRange>& semanticTokens)
    {
        this->m_semanticTokens = semanticTokens;
    }
    const std::vector<LSP::SemanticTokenRange>& GetSemanticTokens() const { return m_semanticTokens; }

    LSPEvent& SetLocation(const LSP::Location& location)
    {
        this->m_location = location;
        return *this;
    }
    const LSP::Location& GetLocation() const { return m_location; }
    LSP::Location& GetLocation() { return m_location; }
    wxEvent* Clone() const override { return new LSPEvent(*this); }
    LSPEvent& SetServerName(const wxString& serverName)
    {
        this->m_serverName = serverName;
        return *this;
    }
    const wxString& GetServerName() const { return m_serverName; }
    LSPEvent& SetCompletions(const LSP::CompletionItem::Vec_t& completions)
    {
        this->m_completions = completions;
        return *this;
    }
    const LSP::CompletionItem::Vec_t& GetCompletions() const { return m_completions; }
    LSPEvent& SetSignatureHelp(const LSP::SignatureHelp& signatureHelp)
    {
        this->m_signatureHelp = signatureHelp;
        return *this;
    }
    const LSP::SignatureHelp& GetSignatureHelp() const { return m_signatureHelp; }
    LSPEvent& SetHover(const LSP::Hover& hover)
    {
        this->m_hover = hover;
        return *this;
    }
    const LSP::Hover& GetHover() const { return m_hover; }
    LSPEvent& SetDiagnostics(const std::vector<LSP::Diagnostic>& diagnostics)
    {
        this->m_diagnostics = diagnostics;
        return *this;
    }
    const std::vector<LSP::Diagnostic>& GetDiagnostics() const { return m_diagnostics; }
    void SetSymbolsInformation(const std::vector<LSP::SymbolInformation>& symbolsInformation)
    {
        this->m_symbolsInformation = symbolsInformation;
    }
    const std::vector<LSP::SymbolInformation>& GetSymbolsInformation() const { return m_symbolsInformation; }
    std::vector<LSP::SymbolInformation>& GetSymbolsInformation() { return m_symbolsInformation; }
    void SetLocations(const std::vector<LSP::Location>& locations) { this->m_locations = locations; }
    const std::vector<LSP::Location>& GetLocations() const { return m_locations; }
    std::vector<LSP::Location>& GetLocations() { return m_locations; }
    void SetCodeActions(const std::vector<LSP::CodeAction>& codeActions) { this->m_codeActions = codeActions; }
    const std::vector<LSP::CodeAction>& GetCodeActions() const { return m_codeActions; }
    std::vector<LSP::CodeAction>& GetCodeActions() { return m_codeActions; }
    void SetChanges(const LSP::WorkspaceEditChangeList& changes) { this->m_changes = changes; }
    const LSP::WorkspaceEditChangeList& GetChanges() const { return m_changes; }
    void SetRequestId(size_t requestId) { this->m_requestId = requestId; }
    const std::optional<size_t>& GetRequestId() const { return m_requestId; }
    void SetDocumentLinks(const std::vector<LSP::DocumentLink>& links) { this->m_documentLinks = links; }
    const std::vector<LSP::DocumentLink>& GetDocumentLinks() const { return m_documentLinks; }
    void SetModificationCount(wxUint64 modificationCount) { this->m_modificationCount = modificationCount; }
    wxUint64 GetModificationCount() const { return m_modificationCount; }
    void SetOpenAt(const std::optional<LSP::Position>& openAt) { this->m_openAt = openAt; }
    const std::optional<LSP::Position>& GetOpenAt() const { return m_openAt; }
    void SetDocumentHighlights(const std::vector<LSP::DocumentHighlight>& highlights)
    {
        this->m_documentHighlights = highlights;
    }
    const std::vector<LSP::DocumentHighlight>& GetDocumentHighlights() const { return m_documentHighlights; }
    void SetSelectionRanges(const std::vector<LSP::Range>& ranges) { this->m_selectionRanges = ranges; }
    const std::vector<LSP::Range>& GetSelectionRanges() const { return m_selectionRanges; }
    void SetInlayHints(const std::vector<LSP::InlayHint>& hints) { this->m_inlayHints = hints; }
    const std::vector<LSP::InlayHint>& GetInlayHints() const { return m_inlayHints; }
    void SetCallHierarchyItems(const std::vector<LSP::CallHierarchyItem>& items) { this->m_callHierarchyItems = items; }
    const std::vector<LSP::CallHierarchyItem>& GetCallHierarchyItems() const { return m_callHierarchyItems; }
    void SetIncomplete(bool incomplete) { this->m_incomplete = incomplete; }
    bool IsIncomplete() const { return m_incomplete; }
};

using LSPEventFunction = void (wxEvtHandler::*)(LSPEvent&);
#define LSPEventHandler(func) wxEVENT_HANDLER_CAST(LSPEventFunction, func)

wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_DEFINITION, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_INITIALIZED, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_COMPLETION_READY, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL,
                         wxEVT_LSP_DOCUMENT_SYMBOLS_QUICK_OUTLINE,
                         LSPEvent); // fired twice: m_owner && EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_DOCUMENT_SYMBOLS_FOR_HIGHLIGHT, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_DOCUMENT_SYMBOLS_OUTLINE_VIEW, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_DOCUMENT_SYMBOLS_LLM, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_RESTART_NEEDED, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_REPARSE_NEEDED, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_METHOD_NOT_FOUND, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_SIGNATURE_HELP, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_HOVER, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_SET_DIAGNOSTICS, LSPEvent);   // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_CLEAR_DIAGNOSTICS, LSPEvent); // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_OPEN_FILE, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_SEMANTICS, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_LOGMESSAGE, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_WORKSPACE_SYMBOLS, LSPEvent);        // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_SYMBOL_DECLARATION_FOUND, LSPEvent); // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_SHOW_QUICK_OUTLINE_DLG, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_REFERENCES, LSPEvent);            // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_REFERENCES_INPROGRESS, LSPEvent); // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_CODE_ACTIONS, LSPEvent);          // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_CODE_ACTION_RESOLVED, LSPEvent);  // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_COMPLETION_RESOLVED, LSPEvent);   // EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_EDIT_FILES, LSPEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_PROGRESS, LSPEvent); // EventNotifier
// The reply to `textDocument/onTypeFormatting`: GetChanges() has one change with the text edits
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_ON_TYPE_FORMATTED, LSPEvent);
// The reply to `textDocument/formatting`: GetChanges() has one change with the text edits. On error, GetMessage()
// is the error and there are no changes
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_DOCUMENT_FORMATTED, LSPEvent); // EventNotifier
// The reply to `textDocument/documentLink`: GetDocumentLinks(), GetModificationCount() and GetOpenAt()
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_DOCUMENT_LINKS, LSPEvent);
// The reply to `textDocument/documentHighlight`: GetDocumentHighlights(), GetModificationCount() and GetLocation() (the
// position that was asked for)
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_DOCUMENT_HIGHLIGHTS, LSPEvent);
// The reply to `textDocument/selectionRange`: GetSelectionRanges() (the smallest one first) and GetModificationCount()
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_SELECTION_RANGES, LSPEvent);
// The reply to `textDocument/inlayHint`: GetInlayHints() and GetModificationCount()
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_INLAY_HINTS, LSPEvent);
// The reply to a request of the peek view: GetLocations(), GetLocation() (the position that was asked for) and GetInt()
// (LSP::PeekLocationsRequest::Kind)
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_PEEK_LOCATIONS, LSPEvent);
// The reply to a request of the call hierarchy: GetCallHierarchyItems() and GetRequestId() (the token of the request).
// On error, GetMessage() is the error and there are no items
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_CL, wxEVT_LSP_CALL_HIERARCHY_ITEMS, LSPEvent); // EventNotifier
