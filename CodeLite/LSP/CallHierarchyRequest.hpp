#pragma once

#include "LSP/CallHierarchyItem.hpp"
#include "LSP/Request.h"

namespace LSP
{

/// The requests of the call hierarchy. The reply always fires `wxEVT_LSP_CALL_HIERARCHY_ITEMS`, also when there are no
/// items. The event has the token of the request, so the receiver knows which request it is for
class WXDLLIMPEXP_CL CallHierarchyRequestBase : public Request
{
public:
    explicit CallHierarchyRequestBase(size_t token)
        : m_token(token)
    {
    }
    ~CallHierarchyRequestBase() override = default;

    void HandleError(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;

protected:
    LSPEvent SendEvent(const std::vector<LSP::CallHierarchyItem>& items, const wxString& error) const;

private:
    size_t m_token = 0;
};

/// Find the function at a position (`textDocument/prepareCallHierarchy`)
class WXDLLIMPEXP_CL PrepareCallHierarchyRequest : public CallHierarchyRequestBase
{
public:
    PrepareCallHierarchyRequest(const wxString& filepath, const LSP::Position& position, size_t token);
    ~PrepareCallHierarchyRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;
};

/// Find the functions that call a function, or the functions that it calls (`callHierarchy/incomingCalls` and
/// `callHierarchy/outgoingCalls`)
class WXDLLIMPEXP_CL CallHierarchyCallsRequest : public CallHierarchyRequestBase
{
public:
    CallHierarchyCallsRequest(const LSP::CallHierarchyItem& item, LSP::CallHierarchyDirection direction, size_t token);
    ~CallHierarchyCallsRequest() override = default;

    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;

private:
    LSP::CallHierarchyDirection m_direction;
};

} // namespace LSP
