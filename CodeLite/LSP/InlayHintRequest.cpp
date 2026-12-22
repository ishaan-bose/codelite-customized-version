#include "InlayHintRequest.hpp"

#include "LSP/LSPEvent.h"

LSP::InlayHintRequest::InlayHintRequest(const wxString& filepath, const LSP::Range& range, wxUint64 modificationCount)
    : m_filepath(filepath)
    , m_modificationCount(modificationCount)
{
    SetMethod("textDocument/inlayHint");
    m_params.reset(new InlayHintParams());
    m_params->As<InlayHintParams>()->SetTextDocument(TextDocumentIdentifier(filepath));
    m_params->As<InlayHintParams>()->SetRange(range);
}

std::optional<LSPEvent> LSP::InlayHintRequest::OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner)
{
    // the result is `InlayHint[]`, or `null`
    std::vector<LSP::InlayHint> hints;
    auto result = response.Get("result");
    if (result.isArray()) {
        const int count = result.arraySize();
        hints.reserve(count);
        for (int i = 0; i < count; ++i) {
            LSP::InlayHint hint;
            hint.FromJSON(result[i]);
            if (hint.IsOk()) {
                hints.push_back(hint);
            }
        }
    }

    LSPEvent event{wxEVT_LSP_INLAY_HINTS};
    event.SetFileName(m_filepath);
    event.SetServerName(GetServerName());
    event.SetInlayHints(hints);
    event.SetModificationCount(m_modificationCount);
    event.GetLocation().SetPath(m_filepath);
    owner->AddPendingEvent(event);
    return event;
}
