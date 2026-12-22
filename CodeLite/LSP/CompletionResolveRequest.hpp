#pragma once

#include "LSP/Request.h"

namespace LSP
{

/// Ask the server for the documentation of a completion item (`completionItem/resolve`). The reply is a
/// wxEVT_LSP_COMPLETION_RESOLVED event with one completion item
class WXDLLIMPEXP_CL CompletionResolveRequest : public Request
{
public:
    /// @param item the completion item (JSON), as it was received from the server
    explicit CompletionResolveRequest(const wxString& item);
    ~CompletionResolveRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;
};

} // namespace LSP
