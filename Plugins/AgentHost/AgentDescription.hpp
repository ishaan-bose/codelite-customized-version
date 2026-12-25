#pragma once

#include "json.hpp"

#include <map>
#include <vector>
#include <wx/arrstr.h>
#include <wx/string.h>

/// A way to pay for the AI: with a key of the user, or without one (the login of the agent itself)
struct AgentProvider {
    wxString id; ///< empty: the login of the agent
    wxString name;
    wxArrayString hosts; ///< the internet addresses that the agent can reach
    std::map<wxString, wxString> env;
    wxArrayString args;
    std::map<wxString, nlohmann::json> json_files;
};

/// Everything that is special about one agent. It comes from a small file (resources/agents/<id>.json), so that a new
/// agent needs no new code. In the texts, {key}, {model} and {start-text} are replaced at each start.
struct AgentDescription {
    wxString id;
    wxString name;
    wxString icon;
    wxString program;
    wxArrayString args;
    wxArrayString continue_args;
    wxArrayString prompt_args; ///< before the first message, for example "--prompt"
    std::map<wxString, wxString> env;
    std::map<wxString, wxString> text_files;          ///< files in the home folder of the agent
    std::map<wxString, nlohmann::json> json_files;    ///< the same, merged with what the file already has
    std::map<wxString, nlohmann::json> json_defaults; ///< the same, but what the file already has wins
    wxString login_file;                              ///< when it is missing, login_args are started first
    wxArrayString login_args;
    wxArrayString program_folders; ///< where its installer puts the program, for example "~/.opencode/bin"
    wxString manual_redirect;      ///< see AgentLinks::FixLoginAddress()
    std::vector<AgentProvider> providers;

    /// The program that the user chose in the settings. If there is none (or it is gone), the installed one.
    /// Empty: it is not installed
    wxString FindProgram() const;
    /// The installed one: from PATH, or from one of the usual folders. Programs that are started from the desktop
    /// often do not have the folders of the user in their PATH
    wxString FindInstalledProgram() const;

    const AgentProvider& GetProvider(const wxString& id) const;
    /// The provider that the user chose in the settings
    const AgentProvider& GetChosenProvider() const;
    /// The settings of this agent, for example "claude-code/executable"
    wxString Key(const wxString& name) const { return id + "/" + name; }

    static const std::vector<AgentDescription>& GetAll();
    static const AgentDescription* Find(const wxString& id);
};

/// The folder of the files that belong to the AI agents (descriptions, action list, help texts)
wxString GetAgentResources();
