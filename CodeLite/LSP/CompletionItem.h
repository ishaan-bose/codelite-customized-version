#pragma once

#include "LSP/basic_types.h"

#include <memory>
#include <vector>

namespace LSP
{
class WXDLLIMPEXP_CL CompletionItem
{
public:
    enum eInsertTextFormat {
        kFormatPlainText = 1,
        kFormatSnippet = 2, // the text has fields to fill in, e.g. `${1:name}`
    };

private:
    wxString m_label;
    int m_kind = wxNOT_FOUND;
    wxString m_detail;
    MarkupContent m_documentation;
    wxString m_filterText;
    wxString m_insertText;
    wxString m_sortText;
    wxString m_resolveJson;
    bool m_hasLazyEdits = false;
    wxString m_module;
    eInsertTextFormat m_insertTextFormat = kFormatPlainText;
    std::shared_ptr<LSP::TextEdit> m_textEdit;
    std::vector<std::shared_ptr<TextEdit>> m_vAdditionalText;

public:
    enum eTriggerKind {
        kTriggerUnknown = -1,
        kTriggerKindInvoked = 1,              // Completion was triggered by typing an identifier (24x7 code complete)
        kTriggerCharacter = 2,                // Completion was triggered by a trigger character (e.g. ".")
        kTriggerForIncompleteCompletions = 3, // user internally
        kTriggerUser = 4,                     // manual invocation (e.g Ctrl+Space)
    };

    enum eCompletionItemKind {
        kKindText = 1,
        kKindMethod = 2,
        kKindFunction = 3,
        kKindConstructor = 4,
        kKindField = 5,
        kKindVariable = 6,
        kKindClass = 7,
        kKindInterface = 8,
        kKindModule = 9,
        kKindProperty = 10,
        kKindUnit = 11,
        kKindValue = 12,
        kKindEnum = 13,
        kKindKeyword = 14,
        kKindSnippet = 15,
        kKindColor = 16,
        kKindFile = 17,
        kKindReference = 18,
        kKindFolder = 19,
        kKindEnumMember = 20,
        kKindConstant = 21,
        kKindStruct = 22,
        kKindEvent = 23,
        kKindOperator = 24,
        kKindTypeParameter = 25,
    };

public:
    using Ptr_t = std::shared_ptr<CompletionItem>;
    using Vec_t = std::vector<CompletionItem::Ptr_t>;

public:
    CompletionItem() = default;
    ~CompletionItem() = default;
    void FromJSON(const JSONItem& json);
    void SetDetail(const wxString& detail) { this->m_detail = detail; }
    void SetDocumentation(const MarkupContent& documentation) { this->m_documentation = documentation; }
    void SetFilterText(const wxString& filterText) { this->m_filterText = filterText; }
    void SetInsertText(const wxString& insertText) { this->m_insertText = insertText; }
    void SetKind(int kind) { this->m_kind = kind; }
    void SetLabel(const wxString& label) { this->m_label = label; }
    const wxString& GetDetail() const { return m_detail; }
    const MarkupContent& GetDocumentation() const { return m_documentation; }
    const wxString& GetFilterText() const { return m_filterText; }
    const wxString& GetInsertText() const { return m_insertText; }
    int GetKind() const { return m_kind; }
    const wxString& GetLabel() const { return m_label; }
    std::shared_ptr<LSP::TextEdit> GetTextEdit() { return m_textEdit; }
    bool HasTextEdit() const { return m_textEdit != nullptr; }
    bool IsSnippet() const { return m_insertTextFormat == kFormatSnippet; }
    /// The item as JSON, when the server has more to tell about it: see CompletionResolveRequest. Else empty
    const wxString& GetResolveJson() const { return m_resolveJson; }
    /// GetAdditionalText() is not known yet, it comes with the reply of CompletionResolveRequest
    bool HasLazyEdits() const { return m_hasLazyEdits; }
    /// Where the item comes from, for example "collections". Items with the same label can have different modules
    const wxString& GetModule() const { return m_module; }
    /// The order of the server: entries are compared by this text
    const wxString& GetSortText() const { return m_sortText; }
    const std::vector<std::shared_ptr<TextEdit>>& GetAdditionalText() const { return m_vAdditionalText; }
};

} // namespace LSP
