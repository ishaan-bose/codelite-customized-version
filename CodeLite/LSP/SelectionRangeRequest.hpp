#pragma once

#include "LSP/Request.h"

namespace LSP
{

/// Ask the server for the parts of the code around a position: expression, statement, block, function...
/// (`textDocument/selectionRange`). The reply fires `wxEVT_LSP_SELECTION_RANGES`
class WXDLLIMPEXP_CL SelectionRangeRequest : public Request
{
public:
    /// @param modificationCount the editor modification count of the text that was sent, returned in the event
    SelectionRangeRequest(const wxString& filepath, const LSP::Position& position, wxUint64 modificationCount);
    ~SelectionRangeRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;

private:
    wxString m_filepath;
    wxUint64 m_modificationCount = 0;
};

} // namespace LSP
