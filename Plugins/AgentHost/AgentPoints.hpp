#pragma once

#include "cl_command_event.h"

#include <future>
#include <optional>
#include <string>
#include <vector>
#include <wx/arrstr.h>
#include <wx/datetime.h>
#include <wx/event.h>

/// A safe point is ready. GetString() is its id (empty: it did not work)
wxDECLARE_EVENT(wxEVT_AGENT_POINT_SAVED, clCommandEvent);

/// Run a small program and wait for it. The locks of running agents get their sign of life meanwhile
struct AgentCommandResult {
    int code = -1;
    std::string output;
};
AgentCommandResult RunAgentCommand(const std::vector<std::string>& args, const std::string& input = {});

/// Safe points: copies of the permitted folders, kept outside of them. codelite-agent-guard makes them with git
class AgentPoints : public wxEvtHandler
{
public:
    struct Point {
        wxString id;
        wxString label;
        wxDateTime time;
    };
    struct FileChange {
        wxString folder;
        wxString file;  ///< relative to `folder`
        wxString state; ///< "A" new, "M" changed, "D" deleted
    };

    /// In the background: large projects take some time. wxEVT_AGENT_POINT_SAVED is sent to EventNotifier at the end
    void Save(const wxArrayString& folders, const wxString& label);
    bool IsSaving() const;

    /// The newest first. Each has a copy of every folder
    static std::vector<Point> List(const wxArrayString& folders);
    /// nullopt: the changes could not be read. That is not the same as "no changes"
    static std::optional<std::vector<FileChange>> GetChanges(const wxArrayString& folders, const wxString& id);
    static wxString GetDiff(const wxArrayString& folders, const FileChange& change, const wxString& id);
    /// Bring all files back. The current files are kept in a safe point first. Returns the folders that failed
    static wxArrayString Restore(const wxArrayString& folders, const wxString& id);

private:
    std::future<void> m_work;
};
