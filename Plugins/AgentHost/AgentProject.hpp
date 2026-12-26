#pragma once

#include <map>
#include <vector>
#include <wx/arrstr.h>
#include <wx/string.h>

/// What the user allowed for one project. Only windows of CodeLite change it, never an agent: the file is outside of
/// all permitted folders
class AgentProject
{
public:
    enum class StartMode { kAsk, kNormal, kInLock };

    wxString folder;            ///< the folder of the workspace. It identifies the project
    bool enabled = false;       ///< AI is on
    bool risk_accepted = false; ///< the user saw the warning about the risk
    wxArrayString folders;      ///< permitted folders. The first one is where agents start
    wxArrayString shared;       ///< other folders, read-only

    bool build_in_lock = true; ///< the builds of the user. Builds of the AI are always in the lock
    bool run_allowed = false;  ///< the AI may run the program
    bool run_internet = false;
    wxArrayString run_secrets;

    wxArrayString secrets; ///< only the names. The values are in the password store of the desktop

    StartMode start_mode = StartMode::kAsk; ///< how Run starts the program of the user
    wxString start_command;                 ///< what Run started when the user agreed the last time

    bool worked = false;            ///< an agent worked here since AI was switched on
    wxArrayString agents;           ///< the ids of the agents that were started here: they can continue
    bool unchecked = false;         ///< the user pressed Force Stop and did not look at the changes yet
    wxString last_point;            ///< the safe point of the last task
    std::vector<wxString> warnings; ///< from the AI, about its changes

    static AgentProject Load(const wxString& folder);
    bool Save() const;

    /// A short text without special characters that is different for each project
    static wxString GetKey(const wxString& folder);
    /// The folder for all the data about AI agents. Only the user can read it
    static wxString GetDataFolder();
    static wxString MakeDataFolder(const wxString& name);

    /// Folders outside of the project that its programs probably need, for example the Rust tools in the home folder
    static wxArrayString FindSharedFolders(const wxString& folder);
};

/// Passwords and keys. They are kept in the password store of the desktop (through the program secret-tool). Without
/// it, they are remembered until CodeLite is closed
namespace AgentSecrets
{
bool IsValidName(const wxString& name);
/// False: it will be forgotten when CodeLite is closed
bool Store(const wxString& group, const wxString& name, const wxString& value);
wxString Load(const wxString& group, const wxString& name);
void Forget(const wxString& group, const wxString& name);
} // namespace AgentSecrets
