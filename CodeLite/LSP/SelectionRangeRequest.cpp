#include "SelectionRangeRequest.hpp"

#include "LSP/LSPEvent.h"

LSP::SelectionRangeRequest::SelectionRangeRequest(const wxString& filepath,
                                                  const LSP::Position& position,
                                                  wxUint64 modificationCount)
    : m_filepath(filepath)
    , m_modificationCount(modificationCount)
{
    SetMethod("textDocument/selectionRange");
    m_params.reset(new SelectionRangeParams());
    m_params->As<SelectionRangeParams>()->SetTextDocument(TextDocumentIdentifier(filepath));
    m_params->As<SelectionRangeParams>()->SetPosition(position);
}

std::optional<LSPEvent> LSP::SelectionRangeRequest::OnResponse(const LSP::ResponseMessage& response,
                                                               wxEvtHandler* owner)
{
    // the result has one item for each position (we send one): the smallest range, with its parents
    std::vector<LSP::Range> ranges;
    auto result = response.Get("result");
    if (result.isArray() && result.arraySize() > 0) {
        for (JSONItem item = result[0]; item.isObject(); item = item["parent"]) {
            LSP::Range range;
            range.FromJSON(item["range"]);
            if (range.IsOk()) {
                ranges.push_back(range);
            }
        }
    }

    LSPEvent event{wxEVT_LSP_SELECTION_RANGES};
    event.SetFileName(m_filepath);
    event.SetServerName(GetServerName());
    event.SetSelectionRanges(ranges);
    event.SetModificationCount(m_modificationCount);
    owner->AddPendingEvent(event);
    return event;
}
