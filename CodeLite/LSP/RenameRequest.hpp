#pragma once

#include "LSP/Request.h"
namespace LSP
{

class WXDLLIMPEXP_CL RenameRequest : public Request
{
public:
    /// @param modificationCount the version of the text that the server has. It is in the event with the edits
    RenameRequest(
        const wxString& new_name, const wxString& filename, size_t line, size_t column, wxUint64 modificationCount);
    ~RenameRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;
    void HandleError(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;

private:
    wxString m_filename;
    wxUint64 m_modificationCount = 0;
};

} // namespace LSP
