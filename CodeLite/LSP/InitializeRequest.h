#pragma once

#include "LSP/Request.h"
namespace LSP
{

class WXDLLIMPEXP_CL InitializeRequest : public LSP::Request
{
    int m_processId = wxNOT_FOUND;
    wxString m_rootUri;
    wxString m_initOptions;
    bool m_withTokenTypes = false;
    bool m_configurationSupport = false;
    bool m_withRust = false;
    bool m_withWorkspaceFolder = false;
    bool m_workspaceFoldersSupport = false;

public:
    InitializeRequest(bool withTokenTypes, const wxString& rootUri = "");
    ~InitializeRequest() override = default;
    InitializeRequest& SetProcessId(int processId)
    {
        this->m_processId = processId;
        return *this;
    }
    InitializeRequest& SetRootUri(const wxString& rootUri)
    {
        this->m_rootUri = rootUri;
        return *this;
    }
    int GetProcessId() const { return m_processId; }
    const wxString& GetRootUri() const { return m_rootUri; }
    nlohmann::json ToJSON() const override;
    std::optional<LSPEvent> OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner) override;
    bool IsPositionDependentRequest() const override { return false; }
    void SetInitOptions(const wxString& initOptions) { this->m_initOptions = initOptions; }
    const wxString& GetInitOptions() const { return m_initOptions; }
    /// Tell the server that it can ask for its settings with `workspace/configuration`
    void SetConfigurationSupport(bool support) { m_configurationSupport = support; }
    /// Tell the server what we can do for Rust. The other servers get the messages that they were tested with
    void SetWithRust(bool b) { m_withRust = b; }
    /// Send the root folder as a workspace folder too: some servers only look at `workspaceFolders`
    void SetWithWorkspaceFolder(bool b) { m_withWorkspaceFolder = b; }
    /// Tell the server that we can add folders later with `workspace/didChangeWorkspaceFolders`
    void SetWorkspaceFoldersSupport(bool support) { m_workspaceFoldersSupport = support; }
};
} // namespace LSP
