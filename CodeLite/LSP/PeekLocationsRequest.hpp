#pragma once

#include "LSP/Request.h"

namespace LSP
{

/// Ask the server for the definition or for the references of the symbol at a position, to show them in the peek view.
/// The reply always fires `wxEVT_LSP_PEEK_LOCATIONS`, also when nothing was found. Unlike the other requests for these
/// methods, the reply does not open a file and does not fill the "References" tab
class WXDLLIMPEXP_CL PeekLocationsRequest : public Request
{
public:
    enum class Kind {
        Definition,
        References,
    };

    PeekLocationsRequest(Kind kind, const wxString& filepath, const LSP::Position& position);
    ~PeekLocationsRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;
    void HandleError(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;

private:
    LSPEvent SendEvent(const std::vector<LSP::Location>& locations, wxEvtHandler* owner) const;

    Kind m_kind;
    wxString m_filepath;
    LSP::Position m_position;
};

} // namespace LSP
