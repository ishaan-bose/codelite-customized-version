#include "TcpTransport.hpp"

#include "dap/Exception.hpp"

bool dap::TcpTransport::TryConnect(const wxString& connection_string)
{
    try {
        return m_socket.Connect(connection_string);
    } catch (const Exception&) {
        return false;
    }
}

bool dap::TcpTransport::Read(std::string& buffer, int msTimeout)
{
    buffer.clear();
    try {
        if (m_socket.SelectReadMS(msTimeout) == Socket::kTimeout) {
            return true;
        }
        return m_socket.Read(buffer) == Socket::kSuccess;
    } catch (const Exception&) {
        return false;
    }
}

size_t dap::TcpTransport::Send(const std::string& buffer)
{
    try {
        m_socket.Send(buffer);
        return buffer.length();
    } catch (const Exception&) {
        return 0;
    }
}
