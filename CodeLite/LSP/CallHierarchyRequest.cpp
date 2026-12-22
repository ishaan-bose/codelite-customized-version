#include "CallHierarchyRequest.hpp"

#include "LSP/LSPEvent.h"
#include "LSP/ResponseError.h"
#include "event_notifier.h"

namespace
{
class CallHierarchyCallsParams : public LSP::Params
{
public:
    explicit CallHierarchyCallsParams(const LSP::CallHierarchyItem& item)
        : m_item(item)
    {
    }

    nlohmann::json ToJSON() const override { return nlohmann::json{{"item", m_item.ToJSON()}}; }
    void FromJSON(const JSONItem& json) override { m_item.FromJSON(json["item"]); }

private:
    LSP::CallHierarchyItem m_item;
};
} // namespace

LSPEvent LSP::CallHierarchyRequestBase::SendEvent(const std::vector<LSP::CallHierarchyItem>& items,
                                                  const wxString& error) const
{
    LSPEvent event{wxEVT_LSP_CALL_HIERARCHY_ITEMS};
    event.SetServerName(GetServerName());
    event.SetRequestId(m_token);
    event.SetCallHierarchyItems(items);
    event.SetMessage(error);
    EventNotifier::Get()->AddPendingEvent(event);
    return event;
}

void LSP::CallHierarchyRequestBase::HandleError(const LSP::ResponseMessage& response, wxEvtHandler* owner)
{
    wxUnusedVar(owner);
    wxString message = LSP::ResponseError(response.ToString()).GetMessage();
    if (message.empty()) {
        message = _("The language server returned an error");
    }
    SendEvent({}, message);
}

LSP::PrepareCallHierarchyRequest::PrepareCallHierarchyRequest(const wxString& filepath,
                                                              const LSP::Position& position,
                                                              size_t token)
    : CallHierarchyRequestBase(token)
{
    SetMethod("textDocument/prepareCallHierarchy");
    m_params.reset(new TextDocumentPositionParams());
    m_params->As<TextDocumentPositionParams>()->SetTextDocument(TextDocumentIdentifier(filepath));
    m_params->As<TextDocumentPositionParams>()->SetPosition(position);
}

std::optional<LSPEvent> LSP::PrepareCallHierarchyRequest::OnResponse(const LSP::ResponseMessage& response,
                                                                     wxEvtHandler* owner)
{
    wxUnusedVar(owner);
    std::vector<LSP::CallHierarchyItem> items;
    auto result = response.Get("result");
    const int count = result.isArray() ? result.arraySize() : 0;
    items.reserve(count);
    for (int i = 0; i < count; ++i) {
        items.emplace_back().FromJSON(result[i]);
    }
    return SendEvent(items, wxEmptyString);
}

LSP::CallHierarchyCallsRequest::CallHierarchyCallsRequest(const LSP::CallHierarchyItem& item,
                                                          LSP::CallHierarchyDirection direction,
                                                          size_t token)
    : CallHierarchyRequestBase(token)
    , m_direction(direction)
{
    SetMethod(direction == CallHierarchyDirection::Incoming ? "callHierarchy/incomingCalls"
                                                            : "callHierarchy/outgoingCalls");
    m_params.reset(new CallHierarchyCallsParams(item));
}

std::optional<LSPEvent> LSP::CallHierarchyCallsRequest::OnResponse(const LSP::ResponseMessage& response,
                                                                   wxEvtHandler* owner)
{
    wxUnusedVar(owner);
    const wxString item_name = m_direction == CallHierarchyDirection::Incoming ? "from" : "to";
    std::vector<LSP::CallHierarchyItem> items;
    auto result = response.Get("result");
    const int count = result.isArray() ? result.arraySize() : 0;
    items.reserve(count);
    for (int i = 0; i < count; ++i) {
        auto call = result[i];
        std::vector<LSP::Range> ranges;
        auto json_ranges = call["fromRanges"];
        const int ranges_count = json_ranges.isArray() ? json_ranges.arraySize() : 0;
        ranges.reserve(ranges_count);
        for (int j = 0; j < ranges_count; ++j) {
            ranges.emplace_back().FromJSON(json_ranges[j]);
        }
        auto& item = items.emplace_back();
        item.FromJSON(call[item_name]);
        item.SetCalls(ranges);
    }
    return SendEvent(items, wxEmptyString);
}
