#pragma once

#include "LSP/Request.h"

namespace LSP
{

/// Ask the server for the parameter names and the deduced types of a document (`textDocument/inlayHint`). The reply
/// fires `wxEVT_LSP_INLAY_HINTS`
class WXDLLIMPEXP_CL InlayHintRequest : public Request
{
public:
    /// @param range the part of the document
    /// @param modificationCount the editor modification count of the text that was sent, returned in the event
    InlayHintRequest(const wxString& filepath, const LSP::Range& range, wxUint64 modificationCount);
    ~InlayHintRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;

private:
    wxString m_filepath;
    wxUint64 m_modificationCount = 0;
};

} // namespace LSP
