#include "CompletionResolveRequest.hpp"

#include "LSP/LSPEvent.h"
#include "event_notifier.h"

LSP::CompletionResolveRequest::CompletionResolveRequest(const wxString& item)
{
    SetMethod("completionItem/resolve");
    // these params are plain JSON, as it was received
    m_params.reset(new CodeActionResolveParams(item));
}

std::optional<LSPEvent> LSP::CompletionResolveRequest::OnResponse(const LSP::ResponseMessage& response,
                                                                  [[maybe_unused]] wxEvtHandler* owner)
{
    auto result = response.Get("result");
    if (!result.isObject()) {
        return std::nullopt;
    }

    auto item = std::make_shared<LSP::CompletionItem>();
    item->FromJSON(result);

    LSPEvent event{wxEVT_LSP_COMPLETION_RESOLVED};
    event.SetServerName(GetServerName());
    event.SetCompletions({item});
    EventNotifier::Get()->AddPendingEvent(event);
    return event;
}
