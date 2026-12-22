#include "DocumentHighlightRequest.hpp"

#include "LSP/LSPEvent.h"

LSP::DocumentHighlightRequest::DocumentHighlightRequest(const wxString& filepath,
                                                        const LSP::Position& position,
                                                        wxUint64 modificationCount)
    : m_filepath(filepath)
    , m_position(position)
    , m_modificationCount(modificationCount)
{
    SetMethod("textDocument/documentHighlight");
    m_params.reset(new TextDocumentPositionParams());
    m_params->As<TextDocumentPositionParams>()->SetTextDocument(TextDocumentIdentifier(filepath));
    m_params->As<TextDocumentPositionParams>()->SetPosition(position);
}

std::optional<LSPEvent> LSP::DocumentHighlightRequest::OnResponse(const LSP::ResponseMessage& response,
                                                                  wxEvtHandler* owner)
{
    // the result is `DocumentHighlight[]`, or `null` when there is no symbol
    std::vector<LSP::DocumentHighlight> highlights;
    auto result = response.Get("result");
    if (result.isArray()) {
        const int count = result.arraySize();
        highlights.reserve(count);
        for (int i = 0; i < count; ++i) {
            LSP::DocumentHighlight highlight;
            highlight.FromJSON(result[i]);
            if (highlight.IsOk()) {
                highlights.push_back(highlight);
            }
        }
    }

    LSPEvent event{wxEVT_LSP_DOCUMENT_HIGHLIGHTS};
    event.SetFileName(m_filepath);
    event.SetServerName(GetServerName());
    event.SetDocumentHighlights(highlights);
    event.SetModificationCount(m_modificationCount);
    event.GetLocation().SetPath(m_filepath);
    event.GetLocation().SetRange(LSP::Range(m_position, m_position));
    owner->AddPendingEvent(event);
    return event;
}
