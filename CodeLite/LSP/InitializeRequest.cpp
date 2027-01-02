#include "InitializeRequest.h"

LSP::InitializeRequest::InitializeRequest(bool withTokenTypes, const wxString& rootUri)
    : m_withTokenTypes(withTokenTypes)
{
    SetMethod("initialize");
    m_processId = ::wxGetProcessId();
    m_rootUri = rootUri;
}

nlohmann::json LSP::InitializeRequest::ToJSON() const
{
    auto json = Request::ToJSON();

    // add the 'params'
    nlohmann::json params = nlohmann::json::object();
    if (GetProcessId() == wxNOT_FOUND) {
        params["processId"] = nullptr;
    } else {
        params["processId"] = GetProcessId();
    }
    if (!GetRootUri().IsEmpty()) {
        params["rootUri"] = LSP::FileNameToURI(GetRootUri()).ToStdString(wxConvUTF8);
    }

    if (!m_initOptions.empty()) {
        // Parse the JSON string and set it as the 'initializationOptions
        auto initializationOptions =
            nlohmann::ordered_json::parse(m_initOptions.mb_str(wxConvUTF8).data(), nullptr, false);
        if (!initializationOptions.is_discarded()) {
            params["initializationOptions"] = std::move(initializationOptions);
        }
    }

    auto& capabilities = params["capabilities"] = nlohmann::json::object();
    capabilities["window"] = nlohmann::json{{"workDoneProgress", true}};
    capabilities["workspace"]["applyEdit"] = true;
    if (m_configurationSupport) {
        capabilities["workspace"]["configuration"] = true;
    }
    if (m_workspaceFoldersSupport) {
        capabilities["workspace"]["workspaceFolders"] = true;
    }
    if (m_withWorkspaceFolder && !GetRootUri().empty()) {
        capabilities["workspace"]["workspaceFolders"] = true;
        auto folder = nlohmann::json::object();
        folder["uri"] = params["rootUri"];
        folder["name"] = GetRootUri().AfterLast('/').ToStdString(wxConvUTF8);
        params["workspaceFolders"] = nlohmann::json::array();
        params["workspaceFolders"].push_back(std::move(folder));
    }
    // "delete" is not supported: it is not needed by any server we know of
    capabilities["workspace"]["workspaceEdit"] =
        nlohmann::json{{"documentChanges", true}, {"resourceOperations", nlohmann::json::array({"create", "rename"})}};

    auto& textDocumentCapabilities = capabilities["textDocument"];
    textDocumentCapabilities["completion"]["completionItem"]["documentationFormat"] = std::array{"plaintext"};
    textDocumentCapabilities["completion"]["completionItem"]["snippetSupport"] = true;
    // Without this list, a server may only use the kinds of the first version of the protocol: no "struct", no "enum
    // value"
    auto& completionItemKinds = textDocumentCapabilities["completion"]["completionItemKind"]["valueSet"];
    for (int kind = CompletionItem::kKindText; kind <= CompletionItem::kKindTypeParameter; ++kind) {
        completionItemKinds.push_back(kind);
    }
    if (m_withRust) {
        // Offer names that need a new "use" line too. That line comes with completionItem/resolve
        auto& completionItem = textDocumentCapabilities["completion"]["completionItem"];
        completionItem["resolveSupport"]["properties"] = nlohmann::json::array({"additionalTextEdits"});
        completionItem["labelDetailsSupport"] = true;
        // It can answer before it has read the whole project
        capabilities["workspace"]["inlayHint"]["refreshSupport"] = true;
        capabilities["workspace"]["semanticTokens"]["refreshSupport"] = true;
    }
    // A clangd extension: replace the text next to the caret too, for example `.` with `->`
    textDocumentCapabilities["completion"]["editsNearCursor"] = true;
    textDocumentCapabilities["documentHighlight"]["dynamicRegistration"] = false;
    textDocumentCapabilities["selectionRange"]["dynamicRegistration"] = false;
    textDocumentCapabilities["inlayHint"]["dynamicRegistration"] = false;
    textDocumentCapabilities["callHierarchy"]["dynamicRegistration"] = false;
    textDocumentCapabilities["hover"]["contentFormat"] = {"markdown", "plaintext"};
    textDocumentCapabilities["documentSymbol"]["hierarchicalDocumentSymbolSupport"] = true;

    // 1: unnecessary code. Some servers report unused names only when the client knows this tag
    textDocumentCapabilities["publishDiagnostics"]["tagSupport"]["valueSet"] = nlohmann::json::array({1});
    // The "declared here" places come as a list, not glued into the message
    textDocumentCapabilities["publishDiagnostics"]["relatedInformation"] = true;

    auto& codeActionCapabilities = textDocumentCapabilities["codeAction"];
    // Only the kinds that have been tested. Add the other "source.*" kinds once they are tested
    codeActionCapabilities["codeActionLiteralSupport"]["codeActionKind"]["valueSet"] = nlohmann::json::array(
        {"", "quickfix", "refactor.extract", "refactor.inline", "refactor.rewrite", "source.organizeImports"});
    codeActionCapabilities["isPreferredSupport"] = true;
    codeActionCapabilities["disabledSupport"] = true;
    codeActionCapabilities["dataSupport"] = true;
    codeActionCapabilities["resolveSupport"]["properties"] = nlohmann::json::array({"edit"});

    textDocumentCapabilities["onTypeFormatting"]["dynamicRegistration"] = false;
    textDocumentCapabilities["formatting"]["dynamicRegistration"] = false;
    textDocumentCapabilities["rangeFormatting"]["dynamicRegistration"] = false;
    // `documentLink/resolve` is not supported, so links without a target are ignored
    textDocumentCapabilities["documentLink"]["dynamicRegistration"] = false;

    if (m_withTokenTypes) {
        textDocumentCapabilities["semanticTokens"]["tokenTypes"] = {
            "type",     "class",    "enum",       "interface", "struct",   "typeParameter", "parameter",
            "variable", "property", "enumMember", "event",     "function", "method",        "macro",
            "keyword",  "modifier", "comment",    "string",    "number",   "regexp",        "operator"};
        textDocumentCapabilities["semanticTokens"]["tokenModifiers"] = {"declaration",
                                                                        "definition",
                                                                        "readonly",
                                                                        "static",
                                                                        "deprecated",
                                                                        "abstract",
                                                                        "async",
                                                                        "modification",
                                                                        "documentation",
                                                                        "defaultLibrary"};
    }

    json["params"] = std::move(params);
    return json;
}

std::optional<LSPEvent> LSP::InitializeRequest::OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner)
{
    wxUnusedVar(response);
    wxUnusedVar(owner);
    return std::nullopt;
}
