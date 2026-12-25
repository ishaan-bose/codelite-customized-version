#include "PeekLocationsRequest.hpp"

#include "LSP/LSPEvent.h"

LSP::PeekLocationsRequest::PeekLocationsRequest(Kind kind, const wxString& filepath, const LSP::Position& position)
    : m_kind(kind)
    , m_filepath(filepath)
    , m_position(position)
{
    if (kind == Kind::References) {
        SetMethod("textDocument/references");
        m_params.reset(new ReferenceParams(true));
    } else {
        SetMethod("textDocument/definition");
        m_params.reset(new TextDocumentPositionParams());
    }
    m_params->As<TextDocumentPositionParams>()->SetTextDocument(TextDocumentIdentifier(filepath));
    m_params->As<TextDocumentPositionParams>()->SetPosition(position);
}

std::optional<LSPEvent> LSP::PeekLocationsRequest::OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner)
{
    std::vector<LSP::Location> locations;
    auto add_location = [&locations](const JSONItem& item) {
        LSP::Location location;
        location.FromJSON(item);
        if (!location.GetPath().empty()) {
            locations.push_back(location);
        }
    };

    // one location, a list of locations, or null
    auto result = response.Get("result");
    if (result.isArray()) {
        const int count = result.arraySize();
        locations.reserve(count);
        for (int i = 0; i < count; ++i) {
            add_location(result[i]);
        }
    } else if (result.isObject()) {
        add_location(result);
    }
    return SendEvent(locations, owner);
}

void LSP::PeekLocationsRequest::HandleError(const LSP::ResponseMessage& response, wxEvtHandler* owner)
{
    wxUnusedVar(response);
    const LSPEvent event = SendEvent({}, owner);
    if (m_quiet) {
        InvokeResponseCallback(event);
    }
}

LSPEvent LSP::PeekLocationsRequest::SendEvent(const std::vector<LSP::Location>& locations, wxEvtHandler* owner) const
{
    LSPEvent event{wxEVT_LSP_PEEK_LOCATIONS};
    event.SetServerName(GetServerName());
    event.SetFileName(m_filepath);
    event.SetLocation(LSP::Location{m_filepath, LSP::Range{m_position, m_position}});
    event.SetLocations(locations);
    event.SetInt(static_cast<int>(m_kind));
    if (!m_quiet) {
        owner->AddPendingEvent(event);
    }
    return event;
}
