#include "AgentProject.hpp"

#include "AgentFiles.hpp"
#include "AgentPoints.hpp"
#include "cl_standard_paths.h"
#include "json.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#ifdef __WXMSW__
#include <windows.h>

#include <wincred.h> // needs windows.h before it
#endif
#include <wx/filename.h>
#include <wx/utils.h>

using json = nlohmann::json;

namespace
{
json ToJson(const wxArrayString& list)
{
    json result = json::array();
    for (const wxString& text : list) {
        result.push_back(text.ToStdString(wxConvUTF8));
    }
    return result;
}

wxArrayString ToList(const json& object, const char* name)
{
    wxArrayString result;
    for (const auto& text : object.value(name, std::vector<std::string>())) {
        result.Add(wxString::FromUTF8(text));
    }
    return result;
}

wxString ToText(const json& object, const char* name) { return wxString::FromUTF8(object.value(name, std::string())); }
} // namespace

wxString AgentProject::GetKey(const wxString& folder)
{
    // The same on each start, unlike std::hash: FNV-1a
    uint64_t hash = 14695981039346656037ULL;
    for (const char c : folder.ToStdString(wxConvUTF8)) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
    }
    return wxString::Format("%016llx", static_cast<unsigned long long>(hash));
}

wxString AgentProject::GetDataFolder()
{
    const wxString folder = clStandardPaths::Get().GetUserDataDir() + "/agent";
    AgentFiles::MakePrivateFolder(folder);
    return folder;
}

wxString AgentProject::MakeDataFolder(const wxString& name)
{
    const wxString folder = GetDataFolder() + "/" + name;
    wxFileName::Mkdir(folder, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    AgentFiles::MakePrivateFolder(folder);
    return folder;
}

AgentProject AgentProject::Load(const wxString& folder)
{
    AgentProject project;
    project.folder = folder;
    const auto text = AgentFiles::ReadInside(GetDataFolder(), "projects/" + GetKey(folder) + ".json");
    const json object = text ? json::parse(*text, nullptr, false) : json();
    if (!object.is_object() || ToText(object, "folder") != folder) {
        return project;
    }
    try {
        project.enabled = object.value("enabled", false);
        project.risk_accepted = object.value("risk_accepted", false);
        project.folders = ToList(object, "folders");
        project.shared = ToList(object, "shared");
        project.build_in_lock = object.value("build_in_lock", true);
        project.run_allowed = object.value("run_allowed", false);
        project.run_internet = object.value("run_internet", false);
        project.run_secrets = ToList(object, "run_secrets");
        project.secrets = ToList(object, "secrets");
        const std::string mode = object.value("start_mode", std::string());
        project.start_mode = mode == "normal" ? StartMode::kNormal
                             : mode == "lock" ? StartMode::kInLock
                                              : StartMode::kAsk;
        project.start_command = ToText(object, "start_command");
        project.worked = object.value("worked", false);
        project.agents = ToList(object, "agents");
        project.unchecked = object.value("unchecked", false);
        project.last_point = ToText(object, "last_point");
        for (const wxString& warning : ToList(object, "warnings")) {
            project.warnings.push_back(warning);
        }
    } catch (const json::exception&) {
        // Damaged: as if nothing was ever allowed
        project = AgentProject();
        project.folder = folder;
    }
    return project;
}

bool AgentProject::Save() const
{
    json object;
    object["folder"] = folder.ToStdString(wxConvUTF8);
    object["enabled"] = enabled;
    object["risk_accepted"] = risk_accepted;
    object["folders"] = ToJson(folders);
    object["shared"] = ToJson(shared);
    object["build_in_lock"] = build_in_lock;
    object["run_allowed"] = run_allowed;
    object["run_internet"] = run_internet;
    object["run_secrets"] = ToJson(run_secrets);
    object["secrets"] = ToJson(secrets);
    object["start_mode"] = start_mode == StartMode::kNormal   ? "normal"
                           : start_mode == StartMode::kInLock ? "lock"
                                                              : "ask";
    object["start_command"] = start_command.ToStdString(wxConvUTF8);
    object["worked"] = worked;
    object["agents"] = ToJson(agents);
    object["unchecked"] = unchecked;
    object["last_point"] = last_point.ToStdString(wxConvUTF8);
    wxArrayString texts;
    for (const wxString& warning : warnings) {
        texts.Add(warning);
    }
    object["warnings"] = ToJson(texts);
    return AgentFiles::WriteInside(GetDataFolder(), "projects/" + GetKey(folder) + ".json", object.dump(2));
}

wxArrayString AgentProject::FindSharedFolders(const wxString& folder)
{
    struct Tool {
        const char* sign;   // a file in the project that shows that it is used. Empty: always
        const char* folder; // in the home folder
    };
    static constexpr std::array kTools = {
        Tool{"Cargo.toml", ".cargo/bin"},
        Tool{"Cargo.toml", ".cargo/registry"},
        Tool{"Cargo.toml", ".rustup"},
        Tool{"package.json", ".nvm/versions"},
        Tool{"go.mod", "go/pkg/mod"},
        Tool{"vcpkg.json", "vcpkg"},
        Tool{"environment.yml", "miniconda3"},
        Tool{"environment.yml", "anaconda3"},
        Tool{"pyproject.toml", ".pyenv/versions"},
        Tool{"requirements.txt", ".pyenv/versions"},
    };
    wxArrayString found;
    const wxString home = wxGetHomeDir();
    for (const Tool& tool : kTools) {
        const wxString path = home + "/" + tool.folder;
        if (wxFileName::Exists(folder + "/" + tool.sign) && wxDirExists(path) && found.Index(path) == wxNOT_FOUND) {
            found.Add(path);
        }
    }
#ifndef __WXMSW__
    // The Python environment of the project points to the Python that it was made with
    for (const char* name : {".venv", "venv", "env"}) {
        wxFileName python(folder + "/" + name + "/bin/python3");
        if (!python.FileExists()) {
            continue;
        }
        char* real = realpath(python.GetFullPath().ToStdString(wxConvUTF8).c_str(), nullptr);
        if (real == nullptr) {
            continue;
        }
        wxFileName program(wxString::FromUTF8(real));
        free(real);
        if (program.GetFullPath().StartsWith(home + "/") && !program.GetFullPath().StartsWith(folder + "/")) {
            program.RemoveLastDir(); // the folder above "bin"
            if (found.Index(program.GetPath()) == wxNOT_FOUND) {
                found.Add(program.GetPath());
            }
        }
    }
#endif
    return found;
}

// ---------------------------------------------------------------------------
// Secrets
// ---------------------------------------------------------------------------

namespace
{
/// Until CodeLite is closed
std::map<wxString, wxString>& GetMemory()
{
    static std::map<wxString, wxString> memory;
    return memory;
}

#ifdef __WXMSW__
/// The same as secret-tool, in the Credential Manager of Windows
AgentCommandResult
RunSecretTool(const char* action, const wxString& group, const wxString& name, const std::string& value = {})
{
    const std::wstring target = L"codelite-agent/" + group.ToStdWstring() + L"/" + name.ToStdWstring();
    AgentCommandResult result;
    if (std::string(action) == "store") {
        CREDENTIALW credential{};
        credential.Type = CRED_TYPE_GENERIC;
        credential.TargetName = const_cast<wchar_t*>(target.c_str());
        credential.CredentialBlobSize = static_cast<DWORD>(value.size());
        credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(value.data()));
        credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
        result.code = CredWriteW(&credential, 0) ? 0 : 1;
    } else if (std::string(action) == "lookup") {
        PCREDENTIALW credential = nullptr;
        result.code = 1;
        if (CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &credential)) {
            result.output.assign(
                reinterpret_cast<const char*>(credential->CredentialBlob), credential->CredentialBlobSize);
            result.code = 0;
            CredFree(credential);
        }
    } else {
        result.code = CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) ? 0 : 1;
    }
    return result;
}
#else
/// Run secret-tool. The user may have to unlock the password store first, so give it some time
AgentCommandResult
RunSecretTool(const char* action, const wxString& group, const wxString& name, const std::string& value = {})
{
    std::vector<std::string> args{"timeout", "60", "secret-tool", action};
    if (!value.empty()) {
        args.push_back("--label=CodeLite: " + name.ToStdString());
    }
    args.insert(
        args.end(), {"application", "codelite-agent", "group", group.ToStdString(), "name", name.ToStdString()});
    return RunAgentCommand(args, value);
}
#endif
} // namespace

bool AgentSecrets::IsValidName(const wxString& name)
{
    return !name.empty() && name.length() <= 100 && std::all_of(name.begin(), name.end(), [](wxUniChar c) {
        return c.IsAscii() && (wxIsalnum(c) || c == '_' || c == '-');
    });
}

bool AgentSecrets::Store(const wxString& group, const wxString& name, const wxString& value)
{
    if (!IsValidName(group) || !IsValidName(name) || value.empty()) {
        return false;
    }
    GetMemory()[group + "/" + name] = value;
    return RunSecretTool("store", group, name, value.ToStdString(wxConvUTF8)).code == 0;
}

wxString AgentSecrets::Load(const wxString& group, const wxString& name)
{
    if (!IsValidName(group) || !IsValidName(name)) {
        return {};
    }
    wxString& value = GetMemory()[group + "/" + name];
    if (value.empty()) {
        value = wxString::FromUTF8(RunSecretTool("lookup", group, name).output);
    }
    return value;
}

void AgentSecrets::Forget(const wxString& group, const wxString& name)
{
    if (IsValidName(group) && IsValidName(name)) {
        GetMemory().erase(group + "/" + name);
        RunSecretTool("clear", group, name);
    }
}
