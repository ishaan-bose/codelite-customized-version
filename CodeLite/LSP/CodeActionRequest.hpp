#pragma once

#include "LSP/Request.h"

namespace LSP
{

class WXDLLIMPEXP_CL CodeActionRequest : public Request
{
public:
    CodeActionRequest(const LSP::TextDocumentIdentifier& textDocument,
                      const LSP::Range& range,
                      const std::vector<LSP::Diagnostic>& diags = {},
                      const wxArrayString& only = {},
                      int id = 0);
    ~CodeActionRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;
    void HandleError(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;

private:
    int m_id = 0; ///< GetInt() of the event with the reply, so that the sender knows which question it answers
};

} // namespace LSP
