#include "AgentDescription.hpp"

#include "Platform/Platform.hpp"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "file_logger.h"

#include <algorithm>
#include <fstream>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/utils.h>

using json = nlohmann::json;

namespace
{
wxString ToText(const json& value) { return wxString::FromUTF8(value.get<std::string>()); }

wxArrayString GetList(const json& object, const char* name)
{
    wxArrayString list;
    for (const json& value : object.value(name, json::array())) {
        list.Add(ToText(value));
    }
    return list;
}

std::map<wxString, wxString> GetTexts(const json& object, const char* name)
{
    std::map<wxString, wxString> texts;
    const json group = object.value(name, json::object()); // it must live as long as the loop
    for (const auto& [key, value] : group.items()) {
        texts[wxString::FromUTF8(key)] = ToText(value);
    }
    return texts;
}

std::map<wxString, json> GetFiles(const json& object, const char* name)
{
    std::map<wxString, json> files;
    const json group = object.value(name, json::object()); // it must live as long as the loop
    for (const auto& [key, value] : group.items()) {
        files[wxString::FromUTF8(key)] = value;
    }
    return files;
}

wxString GetString(const json& object, const char* name)
{
    return wxString::FromUTF8(object.value(name, std::string()));
}

AgentDescription Parse(const json& object)
{
    AgentDescription agent;
    agent.id = ToText(object.at("id"));
    agent.name = ToText(object.at("name"));
    agent.icon = GetString(object, "icon");
    agent.program = ToText(object.at("program"));
    agent.args = GetList(object, "args");
    agent.continue_args = GetList(object, "continue_args");
    agent.prompt_args = GetList(object, "prompt_args");
    agent.env = GetTexts(object, "env");
    agent.text_files = GetTexts(object, "text_files");
    agent.json_files = GetFiles(object, "json_files");
    agent.json_defaults = GetFiles(object, "json_defaults");
    agent.login_file = GetString(object, "login_file");
    agent.login_args = GetList(object, "login_args");
    agent.program_folders = GetList(object, "program_folders");
    agent.manual_redirect = GetString(object, "manual_redirect");
    for (const json& entry : object.at("providers")) {
        AgentProvider provider;
        provider.id = GetString(entry, "id");
        provider.name = ToText(entry.at("name"));
        provider.hosts = GetList(entry, "hosts");
        provider.env = GetTexts(entry, "env");
        provider.args = GetList(entry, "args");
        provider.json_files = GetFiles(entry, "json_files");
        agent.providers.push_back(std::move(provider));
    }
    if (agent.providers.empty()) {
        throw std::runtime_error("no providers");
    }
    return agent;
}
} // namespace

wxString GetAgentResources() { return clStandardPaths::Get().GetDataDir() + "/agent"; }

const std::vector<AgentDescription>& AgentDescription::GetAll()
{
    static const std::vector<AgentDescription> agents = [] {
        std::vector<AgentDescription> result;
        // An own file of the user with the same name replaces ours
        for (const wxString& folder :
             {clStandardPaths::Get().GetUserDataDir() + "/agent/agents", GetAgentResources() + "/agents"}) {
            wxArrayString files;
            if (wxDir::Exists(folder)) {
                wxDir::GetAllFiles(folder, &files, "*.json", wxDIR_FILES);
            }
            files.Sort();
            for (const wxString& file : files) {
                try {
                    std::ifstream in(file.ToStdString(wxConvUTF8));
                    AgentDescription agent = Parse(json::parse(in));
                    if (std::ranges::find(result, agent.id, &AgentDescription::id) == result.end()) {
                        result.push_back(std::move(agent));
                    }
                } catch (const std::exception& e) {
                    clERROR() << "AI agent: this file is damaged:" << file << e.what() << endl;
                }
            }
        }
        return result;
    }();
    return agents;
}

const AgentDescription* AgentDescription::Find(const wxString& id)
{
    const auto& agents = GetAll();
    const auto where = std::ranges::find(agents, id, &AgentDescription::id);
    return where == agents.end() ? nullptr : &*where;
}

namespace
{
bool IsProgram(const wxString& path) { return wxFileName::FileExists(path) && wxFileName::IsFileExecutable(path); }

/// The folder that `npm install -g` uses, if the user changed it in ~/.npmrc
wxString GetNpmPrefix()
{
    std::ifstream in((wxGetHomeDir() + "/.npmrc").ToStdString(wxConvUTF8));
    for (std::string line; std::getline(in, line);) {
        wxString value;
        if (wxString::FromUTF8(line).Trim(false).StartsWith("prefix", &value) && value.Trim(false).StartsWith("=")) {
            value = value.Mid(1).Trim().Trim(false);
            value.Replace("\"", "");
            value.Replace("${HOME}", wxGetHomeDir());
            return value;
        }
    }
    return {};
}
} // namespace

wxString AgentDescription::FindInstalledProgram() const
{
    if (const auto found = ThePlatform->Which(program)) {
        return *found;
    }
    wxArrayString folders = program_folders;
    for (const char* folder : {"~/.local/bin",
                               "~/bin",
                               "~/.npm-global/bin",
                               "~/.npm-packages/bin",
                               "~/.volta/bin",
                               "~/.bun/bin",
                               "~/.local/share/pnpm",
                               "~/.cargo/bin",
                               "/usr/local/bin",
                               "/snap/bin",
                               "/home/linuxbrew/.linuxbrew/bin"}) {
        folders.Add(folder);
    }
    if (const wxString prefix = GetNpmPrefix(); !prefix.empty()) {
        folders.Add(prefix + "/bin");
    }
    for (wxString folder : folders) {
        if (folder.StartsWith("~/")) {
            folder = wxGetHomeDir() + folder.Mid(1);
        }
        if (IsProgram(folder + "/" + program)) {
            return folder + "/" + program;
        }
    }

    // nvm has a folder for each version of Node.js: take the newest one that has the program
    wxString newest;
    const wxString versions = wxGetHomeDir() + "/.nvm/versions/node";
    if (wxDir dir; wxDir::Exists(versions) && dir.Open(versions)) {
        wxString name;
        wxString newest_name;
        for (bool more = dir.GetFirst(&name, "v*", wxDIR_DIRS); more; more = dir.GetNext(&name)) {
            const wxString path = versions + "/" + name + "/bin/" + program;
            if (IsProgram(path) && (newest.empty() || wxCmpNatural(newest_name, name) < 0)) {
                newest = path;
                newest_name = name;
            }
        }
    }
    return newest;
}

wxString AgentDescription::FindProgram() const
{
    const wxString chosen = clConfig::Get().Read(Key("executable"), wxString());
    return !chosen.empty() && IsProgram(chosen) ? chosen : FindInstalledProgram();
}

const AgentProvider& AgentDescription::GetProvider(const wxString& id) const
{
    const auto where = std::ranges::find(providers, id, &AgentProvider::id);
    return where == providers.end() ? providers.front() : *where;
}

const AgentProvider& AgentDescription::GetChosenProvider() const
{
    return GetProvider(clConfig::Get().Read(Key("provider"), wxString()));
}
