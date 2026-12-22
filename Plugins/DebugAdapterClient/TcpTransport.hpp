#pragma once

#include "dap/Client.hpp"
#include "dap/SocketClient.hpp"

#include <wx/string.h>

namespace dap
{

/// Like `SocketTransport`, but it does not wait: the caller tries again later while the server is starting
class TcpTransport : public dap::Transport
{
public:
    /// Try to connect once. Return false when the server does not listen yet
    bool TryConnect(const wxString& connection_string);

    bool Read(std::string& buffer, int msTimeout) override;
    size_t Send(const std::string& buffer) override;

private:
    SocketClient m_socket;
};

} // namespace dap
