#include "RenameRequest.hpp"

#include "LSP/LSPEvent.h"
#include "LSP/ResponseError.h"

#include <wx/app.h>
#include <wx/msgdlg.h>

LSP::RenameRequest::RenameRequest(
    const wxString& new_name, const wxString& filename, size_t line, size_t column, wxUint64 modificationCount)
    : m_filename(filename)
    , m_modificationCount(modificationCount)
{
    SetMethod("textDocument/rename");
    m_params.reset(new RenameParams());
    m_params->As<RenameParams>()->SetTextDocument(TextDocumentIdentifier(filename));
    m_params->As<RenameParams>()->SetPosition(Position(line, column));
    m_params->As<RenameParams>()->SetNewName(new_name);
}

std::optional<LSPEvent> LSP::RenameRequest::OnResponse(const LSP::ResponseMessage& response, wxEvtHandler* owner)
{
    LOG_IF_TRACE { LSP_TRACE() << "RenameRequest::OnResponse() is called" << endl; }
    wxUnusedVar(owner);
    JSONItem result = response.Get("result");
    if (!result.isOk()) {
        if (m_quiet) {
            LSPEvent event{wxEVT_LSP_EDIT_FILES};
            event.SetMessage("This cannot be renamed");
            return event;
        }
        return std::nullopt;
    }
    LOG_IF_TRACE { LSP_TRACE() << result.format(false) << endl; }

    LSP::WorkspaceEditChangeList modifications = ParseWorkspaceEdit(result);

    LSPEvent event_edit_files{wxEVT_LSP_EDIT_FILES};
    event_edit_files.SetAnswer(true); // Prompt the user
    // The edits are only good for the text that was sent
    event_edit_files.SetFileName(m_filename);
    event_edit_files.SetModificationCount(m_modificationCount);
    event_edit_files.SetChanges(modifications);
    if (m_quiet) {
        return event_edit_files;
    }
    owner->AddPendingEvent(event_edit_files);

    LOG_IF_DEBUG
    {
        LSP_DEBUG() << "Applying" << modifications.size() << "changes:" << endl;
        for (const auto& change : modifications) {
            if (change.kind == LSP::WorkspaceEditChange::Kind::kRename) {
                LSP_DEBUG() << "  rename" << change.path << "->" << change.new_path << endl;
                continue;
            }
            LSP_DEBUG() << "  " << change.path << change.edits.size() << "edits:" << endl;
            for (const auto& edit : change.edits) {
                LSP_DEBUG() << "    " << wxString::FromUTF8(edit.ToJSON().dump(0)) << endl;
            }
        }
    }
    return event_edit_files;
}

void LSP::RenameRequest::HandleError(const LSP::ResponseMessage& response, wxEvtHandler* owner)
{
    wxUnusedVar(owner);
    // an example for such an error:
    // {"error":{"code":-32001,"message":"invalid name: conflict with the symbol in
    // C:/msys64/home/eran/devl/test_cpp/main.cpp:9:17"},"id":111,"jsonrpc":"2.0"}
    LSP::ResponseError errMsg(response.ToString());
    if (m_quiet) {
        LSPEvent event{wxEVT_LSP_EDIT_FILES};
        event.SetMessage(errMsg.GetMessage());
        InvokeResponseCallback(event);
        return;
    }
    // Not here: the server object called us, and it can be deleted while the message is open
    wxTheApp->CallAfter([message = wxString::Format(_("Rename symbol error:\n%s"), errMsg.GetMessage())]() {
        wxMessageBox(message, "CodeLite", wxICON_ERROR | wxCENTER);
    });
}
