#pragma once

#include "LSP/Request.h"

namespace LSP
{

/// Ask the server where the symbol at a position is used in the document (`textDocument/documentHighlight`). The reply
/// fires `wxEVT_LSP_DOCUMENT_HIGHLIGHTS`
class WXDLLIMPEXP_CL DocumentHighlightRequest : public Request
{
public:
    /// @param modificationCount the editor modification count of the text that was sent, returned in the event
    DocumentHighlightRequest(const wxString& filepath, const LSP::Position& position, wxUint64 modificationCount);
    ~DocumentHighlightRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;

private:
    wxString m_filepath;
    LSP::Position m_position;
    wxUint64 m_modificationCount = 0;
};

} // namespace LSP
