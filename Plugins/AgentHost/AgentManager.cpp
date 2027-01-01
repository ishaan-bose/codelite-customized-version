#include "AgentManager.hpp"

#include "../../AgentGuard/Rules.hpp"
#include "AgentDialogs.hpp"
#include "AgentFiles.hpp"
#include "AgentTools.hpp"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "LSP/PythonTools.hpp"
#include "Platform/Platform.hpp"
#include "Python/clPython.hpp"
#include "Rust/clCargo.hpp"
#include "StringUtils.h"
#include "Xmake/clXmake.hpp"
#include "clWindowsTools.hpp"
#include "clWorkspaceManager.h"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"
#include "macromanager.h"
#include "project.h"
#include "workspace.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#ifdef __WXMSW__
#include "../../AgentGuard/windows/WinUtil.hpp"

#include <tlhelp32.h>
#else
#include <dirent.h>
#endif
#include <fstream>
#include <sstream>
#include <wx/filename.h>
#include <wx/frame.h>
#include <wx/utils.h>
#include <wx/xrc/xmlres.h>

wxDEFINE_EVENT(wxEVT_AGENT_ACTIVITY, clCommandEvent);
wxDEFINE_EVENT(wxEVT_AGENT_STOPPED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_AGENT_PROJECT_CHANGED, clCommandEvent);

using json = nlohmann::json;

namespace
{
AgentManager* g_manager = nullptr;

const wxString kAiOn = "ai/enabled";
constexpr int kTimerMs = 1000;
/// Also without a sign that a new task begins: the user can always go back some minutes
constexpr int kTicksBetweenPoints = 180;

std::string ToPath(const wxString& text) { return text.ToStdString(wxConvUTF8); }

void AddOnce(wxArrayString& list, const wxString& text)
{
    if (!text.empty() && list.Index(text) == wxNOT_FOUND) {
        list.Add(text);
    }
}

wxString Fill(wxString text, const wxString& key, const wxString& model, const wxString& start_text)
{
    text.Replace("{start-text}", start_text);
    text.Replace("{model}", model);
    text.Replace("{key}", key);
    return text;
}

/// The same in all texts of `value`. A part whose model or key is empty is left out
json Fill(const json& value, const wxString& key, const wxString& model, const wxString& start_text)
{
    if (value.is_string()) {
        const wxString text = wxString::FromUTF8(value.get<std::string>());
        return Fill(text, key, model, start_text).ToStdString(wxConvUTF8);
    }
    if (value.is_object()) {
        json result = json::object();
        for (const auto& [name, part] : value.items()) {
            if (part.is_string() && model.empty() && part.get<std::string>().find("{model}") != std::string::npos) {
                continue;
            }
            result[name] = Fill(part, key, model, start_text);
        }
        return result;
    }
    if (value.is_array()) {
        json result = json::array();
        for (const json& part : value) {
            result.push_back(Fill(part, key, model, start_text));
        }
        return result;
    }
    return value;
}

/// The arguments, without those for a model when no model is chosen ("-m", "{model}")
void AddArguments(wxArrayString& command, const wxArrayString& args, const wxString& key, const wxString& model)
{
    for (size_t i = 0; i < args.size(); ++i) {
        const bool model_next = i + 1 < args.size() && args[i + 1] == "{model}";
        if (model.empty() && (model_next || args[i].Contains("{model}"))) {
            continue;
        }
        command.Add(Fill(args[i], key, model, {}));
    }
}
} // namespace

AgentManager* AgentManager::Get() { return g_manager; }

AgentManager::AgentManager()
    : m_aiOn(clConfig::Get().Read(kAiOn, false))
    , m_timer(this)
{
    g_manager = this;
    wxEnvVariableHashMap environment;
    ::wxGetEnvMap(&environment);
    for (const auto& [name, value] : environment) {
        m_startEnvironment[name] = value;
    }
    clProcessLock::Set(this);
    Bind(wxEVT_TIMER, &AgentManager::OnTimer, this, m_timer.GetId());
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_LOADED, &AgentManager::OnWorkspaceLoaded, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_CLOSED, &AgentManager::OnWorkspaceClosed, this);
    EventNotifier::Get()->Bind(wxEVT_AGENT_LOCK_STARTED, &AgentManager::OnLockStarted, this);
    EventNotifier::Get()->Bind(wxEVT_AGENT_LOCK_ENDED, &AgentManager::OnLockEnded, this);
    EventNotifier::Get()->Bind(wxEVT_AGENT_POINT_SAVED, &AgentManager::OnPointSaved, this);
    LoadProject();
}

AgentManager::~AgentManager()
{
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_LOADED, &AgentManager::OnWorkspaceLoaded, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_CLOSED, &AgentManager::OnWorkspaceClosed, this);
    EventNotifier::Get()->Unbind(wxEVT_AGENT_LOCK_STARTED, &AgentManager::OnLockStarted, this);
    EventNotifier::Get()->Unbind(wxEVT_AGENT_LOCK_ENDED, &AgentManager::OnLockEnded, this);
    EventNotifier::Get()->Unbind(wxEVT_AGENT_POINT_SAVED, &AgentManager::OnPointSaved, this);
    m_doors.clear();
    AgentLocks::Get().StopAll();
    clProcessLock::Set(nullptr);
    g_manager = nullptr;
}

// ---------------------------------------------------------------------------
// The project
// ---------------------------------------------------------------------------

bool AgentManager::CanUse(wxString& why) const
{
    const auto* workspace = clWorkspaceManager::Get().GetWorkspace();
    if (workspace == nullptr) {
        why = _("Open a workspace first. An AI agent works in one project.");
        return false;
    }
    if (workspace->IsRemote()) {
        why = _("AI agents are not available for projects on another computer yet.");
        return false;
    }
    return true;
}

void AgentManager::LoadProject()
{
    wxString why;
    m_project = CanUse(why) ? AgentProject::Load(clWorkspaceManager::Get().GetWorkspace()->GetDir()) : AgentProject();
}

bool AgentManager::IsAgentRunning() const
{
    return std::ranges::any_of(AgentLocks::Get().GetRunning(), &AgentLocks::Lock::is_agent);
}

void AgentManager::SetAiOn(bool on)
{
    if (on == m_aiOn) {
        return;
    }
    if (!on && IsAgentRunning()) {
        StopAll();
    }
    m_aiOn = on;
    clConfig::Get().Write(kAiOn, on);
    if (m_project.enabled) {
        RestartLanguageServers(); // in the lock, or without it
    }
    clCommandEvent event{wxEVT_AGENT_PROJECT_CHANGED};
    EventNotifier::Get()->AddPendingEvent(event);
}

void AgentManager::SetProject(const AgentProject& project)
{
    const bool ends_agents = IsOn() && !project.enabled && IsAgentRunning();
    const bool ended = ends_agents && EndLocks();
    const bool lock_changed = project.enabled != m_project.enabled || project.folders != m_project.folders ||
                              project.shared != m_project.shared;
    m_project = project;
    if (!m_project.enabled) {
        // As if there had never been an agent
        m_project.worked = false;
        m_project.unchecked = false;
        m_project.run_allowed = false;
        m_project.start_mode = AgentProject::StartMode::kAsk;
        m_project.start_command.clear();
        m_project.warnings.clear();
    }
    m_project.Save();
    if (lock_changed) {
        RestartLanguageServers();
    }
    if (ends_agents) {
        SendStopped(ended);
    }
    clCommandEvent event{wxEVT_AGENT_PROJECT_CHANGED};
    EventNotifier::Get()->AddPendingEvent(event);
}

void AgentManager::OnWorkspaceLoaded(clWorkspaceEvent& event)
{
    event.Skip();
    LoadProject();
    clCommandEvent changed{wxEVT_AGENT_PROJECT_CHANGED};
    EventNotifier::Get()->AddPendingEvent(changed);
}

void AgentManager::OnWorkspaceClosed(clWorkspaceEvent& event)
{
    event.Skip();
    // The agents belong to the project. Their conversation can go on when it is opened again
    m_doors.clear();
    AgentLocks::Get().StopAll();
    m_project = AgentProject();
    clCommandEvent changed{wxEVT_AGENT_PROJECT_CHANGED};
    EventNotifier::Get()->AddPendingEvent(changed);
}

void AgentManager::RestartLanguageServers()
{
    wxCommandEvent event{wxEVT_MENU, XRCID("language-server-restart")};
    wxTheApp->AddPendingEvent(event);
}

bool AgentManager::ResolveInside(const wxString& path, const wxString& folder, wxString& real) const
{
    std::vector<std::filesystem::path> folders;
    std::string why;
    for (const wxString& permitted : m_project.folders) {
        if (const auto checked =
                AgentRules::CheckFolder(ToPath(permitted), ToPath(wxGetHomeDir()), AgentRules::Share::kWritable, why)) {
            folders.push_back(*checked);
        }
    }
#ifdef __WXMSW__
    const bool is_full = wxFileName(path).IsAbsolute();
#else
    const bool is_full = path.StartsWith("/");
#endif
    const wxString full = is_full || folder.empty() ? path : folder + "/" + path;
    const auto result = folders.empty() ? std::nullopt : AgentRules::ResolveInside(ToPath(full), folders);
    if (!result) {
        return false;
    }
    real = wxString::FromUTF8(result->string());
    return true;
}

wxString AgentManager::HideSecrets(wxString text) const
{
    for (const wxString& name : m_project.secrets) {
        const wxString value = AgentSecrets::Load(AgentProject::GetKey(m_project.folder), name);
        if (value.length() >= 4) { // a shorter one would also hide normal words
            text.Replace(value, "***");
        }
    }
    return text;
}

// ---------------------------------------------------------------------------
// Starting
// ---------------------------------------------------------------------------

#ifdef __WXMSW__
wxArrayString AgentManager::GetProgramFolders(const wxString& program)
{
    wxArrayString folders;
    const auto real = WinUtil::RealPath(program.ToStdWstring());
    const auto home = WinUtil::RealPath(wxGetHomeDir().ToStdWstring());
    if (!real || !home) {
        return folders;
    }
    // A compiler needs more than its "bin" folder. Not the whole MSYS2: it has a home folder of the user
    const wxString msys = clWindowsTools::GetMsysRoot();
    if (const auto root = WinUtil::RealPath(msys.ToStdWstring());
        !msys.empty() && root && AgentRules::IsInside(*real, *root)) {
        for (const wchar_t* part : {L"ucrt64", L"mingw64", L"clang64", L"usr", L"etc"}) {
            std::error_code ec;
            if (std::filesystem::is_directory(*root / part, ec)) {
                folders.Add(wxString((*root / part).wstring()));
            }
        }
        return folders;
    }
    if (AgentRules::IsInside(*real, *home)) {
        folders.Add(wxString(real->parent_path().wstring()));
        return folders;
    }
    // Windows and "Program Files" are always visible in a lock. A tool elsewhere (for example C:\msys64) is not
    for (const char* name : {"SystemRoot", "ProgramFiles", "ProgramFiles(x86)"}) {
        wxString system;
        if (::wxGetEnv(name, &system) && AgentRules::IsInside(*real, system.ToStdWstring())) {
            return folders;
        }
    }
    std::filesystem::path root = real->parent_path();
    for (const wchar_t* part : {L"bin", L"usr", L"clang64", L"ucrt64", L"mingw64"}) {
        if (_wcsicmp(root.filename().c_str(), part) == 0 && root.parent_path() != root.root_path()) {
            root = root.parent_path();
        }
    }
    folders.Add(wxString(root.wstring()));
    return folders;
}
#else
wxArrayString AgentManager::GetProgramFolders(const wxString& program)
{
    wxArrayString folders;
    const wxString home = wxGetHomeDir();
    char* resolved = realpath(ToPath(program).c_str(), nullptr);
    if (resolved == nullptr) {
        return folders;
    }
    const wxString real = wxString::FromUTF8(resolved);
    free(resolved);
    if (!real.StartsWith(home + "/") && !program.StartsWith(home + "/")) {
        return folders; // a program of the system: always visible
    }
    // Installed with npm: <prefix>/bin/<name> and <prefix>/lib/node_modules/..., and node itself is often there too
    const int modules = real.Find("/lib/node_modules/");
    const wxString prefix = modules == wxNOT_FOUND ? wxString() : real.Left(modules);
    if (prefix.StartsWith(home + "/") && prefix != home + "/.local") {
        folders.Add(prefix);
    } else {
        AddOnce(folders, modules == wxNOT_FOUND ? real : prefix + "/lib/node_modules");
        if (program.StartsWith(home + "/")) {
            AddOnce(folders, program);
        }
    }
    return folders;
}
#endif

#ifdef __WXMSW__
wxArrayString AgentManager::GetToolPrograms() const
{
    wxArrayString programs;
    // The compiler of CodeLite, or the one of the user
    const wxString mingw = clWindowsTools::GetMingwRoot();
    if (!mingw.empty()) {
        programs.Add(mingw + "\\bin\\g++.exe");
    }
    wxString python = clPython::IsProject(m_project.folder) ? PythonTools::FindInterpreter(m_project.folder)
                                                            : PythonTools::FindSystemPython();
    if (!python.empty()) {
        programs.Add(python);
    }
    // "node" starts the agents that were installed with npm
    for (const char* name : {"g++", "cmake", "node"}) {
        if (const auto found = ThePlatform->Which(name)) {
            AddOnce(programs, *found);
        }
    }
    return programs;
}

void AgentManager::ShareToolFolders(wxArrayString& shared) const
{
    for (const wxString& program : GetToolPrograms()) {
        for (const wxString& folder : GetProgramFolders(program)) {
            // A folder that the rules refuse would stop the whole lock, so leave it out
            std::string why;
            if (AgentRules::CheckFolder(ToPath(folder), ToPath(wxGetHomeDir()), AgentRules::Share::kReadOnly, why)) {
                AddOnce(shared, folder);
            }
        }
    }
}
#endif

std::map<wxString, wxString> AgentManager::GetRunEnvironment() const
{
    static const std::array kNames = {"PATH",        "CC",         "CXX",       "CFLAGS",          "CXXFLAGS",
                                      "CPPFLAGS",    "LDFLAGS",    "CPATH",     "LIBRARY_PATH",    "LD_LIBRARY_PATH",
                                      "VIRTUAL_ENV", "PYTHONPATH", "JAVA_HOME", "PKG_CONFIG_PATH", "GOPATH",
                                      "CARGO_HOME",  "MAKEFLAGS",  "NODE_PATH", "RUSTUP_HOME",     "CMAKE_PREFIX_PATH"};
    std::map<wxString, wxString> result;
    wxEnvVariableHashMap environment;
    ::wxGetEnvMap(&environment);
    for (const auto& [name, value] : environment) {
        const auto before = m_startEnvironment.find(name);
        const bool is_new = before == m_startEnvironment.end() || before->second != value;
        const auto known = std::ranges::find_if(kNames, [&name = name](const char* known_name) {
#ifdef __WXMSW__
            return name.CmpNoCase(known_name) == 0; // Windows writes "Path"
#else
            return name == known_name;
#endif
        });
        if (known != kNames.end()) {
            result[*known] = value;
        } else if (is_new) {
            result[name] = value;
        }
    }
    return result;
}

wxString AgentManager::GetRunHome() const
{
    return AgentProject::MakeDataFolder("homes") + "/run-" + AgentProject::GetKey(m_project.folder);
}

wxString AgentManager::GetHomeOfBuilds() const
{
    return IsOn() && !m_project.folders.empty() && m_project.build_in_lock ? GetRunHome() : wxString();
}

wxArrayString AgentManager::GetRustFolders()
{
    // Not the complete ~/.cargo: it can have the login of crates.io and the settings of the user. Outside of the lock
    // only the user downloads libraries, see clCrateInstaller
    wxArrayString folders;
    const wxString cargo = clCargo::GetCargoHome();
    for (const wxString& folder : {cargo + "/bin", cargo + "/registry", cargo + "/git", clCargo::GetRustupHome()}) {
        std::string why;
        if (wxDirExists(folder) &&
            AgentRules::CheckFolder(ToPath(folder), ToPath(wxGetHomeDir()), AgentRules::Share::kReadOnly, why)) {
            folders.Add(folder);
        }
    }
    return folders;
}

wxArrayString AgentManager::GetPythonFolders()
{
    // The Pythons that uv downloaded. The .venv of a project can point to one of them
#ifdef __WXMSW__
    const wxString pythons = wxGetHomeDir() + "\\AppData\\Roaming\\uv\\python";
#else
    const wxString pythons = wxGetHomeDir() + "/.local/share/uv/python";
#endif
    wxArrayString folders;
    std::string why;
    if (wxDirExists(pythons) &&
        AgentRules::CheckFolder(ToPath(pythons), ToPath(wxGetHomeDir()), AgentRules::Share::kReadOnly, why)) {
        folders.Add(pythons);
    }
    return folders;
}

wxArrayString AgentManager::GetLibraryFolders() const
{
    if (clPython::IsProject(m_project.folder)) {
        return GetPythonFolders();
    }
    if (clCargo::IsProject(m_project.folder)) {
        wxArrayString folders = GetRustFolders();
        for (const wxString& folder : GetXmakeFolders()) {
            folders.Add(folder);
        }
        return folders;
    }
    return GetXmakeFolders();
}

wxArrayString AgentManager::GetXmakeFolders()
{
    // Outside of the lock only the user installs libraries there, see clXmake::GetInstallCommand()
    wxArrayString folders = clXmake::GetSharedFolders();
    if (const wxString vcpkg = clXmake::FindVcpkg(); !vcpkg.empty()) {
        std::string why;
        if (AgentRules::CheckFolder(ToPath(vcpkg), ToPath(wxGetHomeDir()), AgentRules::Share::kReadOnly, why)) {
            folders.Add(vcpkg);
        }
    }
    return folders;
}

AgentLocks::Spec AgentManager::MakeRunSpec(const wxString& label, const wxString& folder) const
{
    AgentLocks::Spec spec;
    spec.label = label;
    spec.folder = folder.empty() ? m_project.folders[0] : folder;
    spec.writable = m_project.folders;
    spec.shared = m_project.shared;
    if (clCargo::IsProject(m_project.folder)) {
        // The same as for Xmake below: one copy of each library for all projects, and no build can change it
        for (const wxString& path : GetRustFolders()) {
            AddOnce(spec.shared, path);
        }
    }
    if (clPython::IsProject(m_project.folder)) {
        for (const wxString& path : GetPythonFolders()) {
            AddOnce(spec.shared, path);
        }
    }
    if (clXmake::IsProject(m_project.folder)) {
        // Not a part of the list of the user: Xmake can be installed after the AI was switched on
        const wxString program = clXmake::FindProgram();
        for (const wxString& path : GetProgramFolders(program)) {
            AddOnce(spec.shared, path);
        }
        const wxString data = wxFileName(program).GetPath().BeforeLast('/') + "/share/xmake";
        if (data.StartsWith(wxGetHomeDir() + "/") && wxDirExists(data)) {
            AddOnce(spec.shared, data);
        }
        // All projects share one copy of each library. The lock can only read it, so a build can not change the
        // libraries of other projects. Xmake wants to write a note into each library that it uses
        for (const wxString& path : GetXmakeFolders()) {
            AddOnce(spec.own_folders, path);
        }
        spec.own_scratch = clXmake::GetNoteFiles();
        // Xmake asks dpkg for the files of an Ubuntu package like "apt::libcaca-dev". The names of the packages are no
        // secret in the lock: /usr/share/doc shows them too
        for (const wxString path : {"/var/lib/dpkg/info", "/var/lib/dpkg/status"}) {
            if (wxFileName::Exists(path)) {
                AddOnce(spec.shared, path);
            }
        }
    }
    // A home folder that is kept, or each build would fill its caches again
    spec.home = GetRunHome();
    spec.env = GetRunEnvironment();
#ifdef __WXMSW__
    ShareToolFolders(spec.shared);
#endif
    if (const wxString vcpkg = clXmake::FindVcpkg(); spec.own_folders.Index(vcpkg) != wxNOT_FOUND) {
        spec.env["VCPKG_ROOT"] = vcpkg;
    }
    return spec;
}

std::optional<wxArrayString> AgentManager::PrepareRun(const wxString& command,
                                                      const wxString& folder,
                                                      bool internet,
                                                      const wxArrayString& secrets,
                                                      const wxString& label,
                                                      const std::map<wxString, std::string>& frozen,
                                                      wxString& lock_id,
                                                      wxString& why)
{
    AgentLocks::Spec spec = MakeRunSpec(label, folder);
    spec.frozen = frozen;
#ifdef __WXMSW__
    wxString shell;
    ::wxGetEnv("ComSpec", &shell);
    spec.command.Add(shell);
    spec.command.Add("/d");
    spec.command.Add("/s");
    spec.command.Add("/c");
#else
    spec.command.Add("/bin/bash");
    spec.command.Add("-c");
#endif
    spec.command.Add(command);
    spec.network = internet ? AgentLocks::Spec::Network::kPublic : AgentLocks::Spec::Network::kNone;
    for (const wxString& name : secrets) {
        spec.env[name] = AgentSecrets::Load(AgentProject::GetKey(m_project.folder), name);
    }
    return AgentLocks::Get().Prepare(spec, lock_id, why);
}

std::optional<wxArrayString> AgentManager::PrepareAgent(const AgentDescription& agent,
                                                        Conversation conversation,
                                                        const wxString& folder,
                                                        const wxString& prompt,
                                                        wxString& lock_id,
                                                        wxString& why)
{
    if (!IsOn() || m_project.folders.empty()) {
        why = m_aiOn ? _("AI is off for this project. Switch it on: AI > Use AI in This Project.")
                     : _("AI is off. Switch it on: AI > Use AI.");
        return std::nullopt;
    }
    const wxString program = agent.FindProgram();
    if (program.empty()) {
        why =
            wxString::Format(_("%s was not found. Install it, or choose the program in AI > AI Settings."), agent.name);
        return std::nullopt;
    }

    const AgentProvider& provider = agent.GetChosenProvider();
    const wxString model = clConfig::Get().Read(agent.Key("model"), wxString()).Trim().Trim(false);
    wxString key;
    if (!provider.id.empty()) {
        key = AgentSecrets::Load("agents", agent.id + "-" + provider.id);
        if (key.empty()) {
            why = wxString::Format(
                _("There is no key for %s. Enter it in AI > AI Settings, page %s."), provider.name, agent.name);
            return std::nullopt;
        }
    }
    const wxString start_text = GetStartText(m_project);
    const wxString reference = GetReference();

    AgentLocks::Spec spec;
    spec.is_agent = true;
    spec.label = agent.name;
    spec.folder = folder.empty() ? m_project.folders[0] : folder;
    spec.writable = m_project.folders;
    spec.shared = m_project.shared;
    for (const wxString& path : GetProgramFolders(program)) {
        AddOnce(spec.shared, path);
    }
    if (clCargo::IsProject(m_project.folder)) {
        // Rust can be installed after the AI was switched on. The agent reads the code of the libraries there
        for (const wxString& path : GetRustFolders()) {
            AddOnce(spec.shared, path);
        }
        spec.env["CARGO_NET_OFFLINE"] = "true"; // a clear message at once, because the internet is closed
        spec.env["CARGO_HOME"] = clCargo::GetCargoHome();
        spec.env["RUSTUP_HOME"] = clCargo::GetRustupHome();
    }
    spec.own_folders.Add(GetAgentResources());
    // Never the real home folder. The agent logs in here once, for all projects
    spec.home = AgentProject::MakeDataFolder("homes") + "/" + agent.id;
    AgentFiles::MakePrivateFolder(spec.home);
    spec.network = AgentLocks::Spec::Network::kHosts;
    spec.hosts = provider.hosts;
    spec.quiet = false;
    for (const auto* env : {&agent.env, &provider.env}) {
        for (const auto& [name, value] : *env) {
            if (!(model.empty() && value.Contains("{model}"))) {
                spec.env[name] = Fill(value, key, model, start_text);
            }
        }
    }
    spec.env["COLORTERM"] = "truecolor"; // our terminal can show all colours
    // There is no browser in the lock. This one asks CodeLite, and CodeLite asks the user
#ifdef __WXMSW__
    // The guard puts its own folders around these, and MXC sets the variables of the gate
    spec.env["BROWSER"] = "xdg-open";
    spec.env["CLAUDE_CODE_USE_POWERSHELL_TOOL"] = "1"; // Git Bash starts in a lock only from Git 2.98 on
    ShareToolFolders(spec.shared);
    wxArrayString path;
    path.Add(wxFileName(program).GetPath());
    for (const wxString& tool : GetToolPrograms()) {
        AddOnce(path, wxFileName(tool).GetPath());
    }
    if (const wxString msys = clWindowsTools::GetMsysRoot(); !msys.empty()) {
        // After the folders of Windows: the Unix tools have programs with the same names, like "find"
        wxString windows;
        ::wxGetEnv("SystemRoot", &windows);
        AddOnce(path, windows + "\\System32");
        AddOnce(path, windows);
        AddOnce(path, msys + "\\usr\\bin");
    }
    spec.env["PATH"] = wxJoin(path, ';', 0);
    const wxString path_separator = ";";
#else
    spec.env["BROWSER"] = "/run/codelite-bin/xdg-open";
    spec.env["PATH"] = "/run/codelite-bin:" + wxFileName(program).GetPath() +
                       ":/usr/local/bin:/usr/bin:/bin:/usr/local/sbin:/usr/sbin:/sbin";
    const wxString path_separator = ":";
#endif
    if (const wxString cargo = clCargo::FindProgram(); clCargo::IsProject(m_project.folder) && !cargo.empty()) {
        spec.env["PATH"] << path_separator << wxFileName(cargo).GetPath();
    }

    AgentFiles::WriteInside(spec.home, wxFileName(GetReferencePath()).GetFullName(), ToPath(reference));

    // The settings that make sense only in the lock (no questions, no updates) and the start text
    for (const auto& [file, text] : agent.text_files) {
        if (!AgentFiles::WriteInside(spec.home, file, ToPath(Fill(text, key, model, start_text)))) {
            why = _("The settings of the agent could not be written: ") + file;
            return std::nullopt;
        }
    }
    std::map<wxString, json> files = agent.json_files;
    for (const auto& [file, content] : provider.json_files) {
        files[file].merge_patch(content);
    }
    for (const auto& [file, content] : agent.json_defaults) {
        files.try_emplace(file, json::object());
    }
    for (const auto& [file, content] : files) {
        const auto old = AgentFiles::ReadInside(spec.home, file);
        json object = old ? json::parse(*old, nullptr, false) : json::object();
        if (!object.is_object()) {
            object = json::object();
        }
        if (const auto defaults = agent.json_defaults.find(file); defaults != agent.json_defaults.end()) {
            json merged = defaults->second;
            merged.merge_patch(object);
            object = std::move(merged);
        }
        object.merge_patch(Fill(content, key, model, start_text));
        if (!AgentFiles::WriteInside(spec.home, file, object.dump(2, ' ', false, json::error_handler_t::replace))) {
            why = _("The settings of the agent could not be written: ") + file;
            return std::nullopt;
        }
    }

#ifndef __WXMSW__
    // $1 is the number of words of the login command (0: no login), then these words, the number of words of the first
    // try, the first try, and the second one. The first try continues the conversation. It fails when there is none
    const wxString script = "n=$1; shift; if [ $n -gt 0 ]; then \"${@:1:$n}\" || exit; shift $n; clear; fi; "
                            "n=$1; shift; if [ $n -gt 0 ]; then \"${@:1:$n}\" && exit; shift $n; fi; exec \"$@\"";
#endif
    wxArrayString normal;
    normal.Add(program);
    AddArguments(normal, agent.args, key, model);
    AddArguments(normal, provider.args, key, model);
    for (const wxString& arg :
         StringUtils::BuildArgv(clConfig::Get().Read(agent.Key(prompt.empty() ? "args" : "review-args"), wxString()))) {
        normal.Add(arg);
    }
    wxArrayString login;
    if (provider.id.empty() && !agent.login_file.empty() && !AgentFiles::ReadInside(spec.home, agent.login_file)) {
        login.Add(program);
        login.insert(login.end(), agent.login_args.begin(), agent.login_args.end());
    }
    wxArrayString first;
    // Some agents show an error when they shall continue and there is nothing yet
    if (conversation != Conversation::kNew && m_project.agents.Index(agent.id) != wxNOT_FOUND) {
        first = normal;
        first.insert(first.end(), agent.continue_args.begin(), agent.continue_args.end());
        if (conversation == Conversation::kAfterStop) {
            // The same words as in the start text: the program that was running is gone
            for (const wxString& arg : agent.prompt_args) {
                first.Add(arg);
            }
            first.Add("CodeLite: the user stopped you in the middle of your last step. Every program that you had "
                      "started has ended, and a file can be half written. Check the last step, tell the user in one or "
                      "two sentences where you are, and wait for the user's answer.");
        }
    }
    if (!prompt.empty()) {
        for (const wxString& arg : agent.prompt_args) {
            normal.Add(arg);
        }
        normal.Add(prompt);
    }
#ifdef __WXMSW__
    spec.login = login;
    spec.first = first;
    spec.command = normal;
#else
    spec.command.Add("/bin/bash");
    spec.command.Add("-c");
    spec.command.Add(script);
    spec.command.Add("bash");
    spec.command.Add(wxString() << login.size());
    spec.command.insert(spec.command.end(), login.begin(), login.end());
    spec.command.Add(wxString() << first.size());
    spec.command.insert(spec.command.end(), first.begin(), first.end());
    spec.command.insert(spec.command.end(), normal.begin(), normal.end());
#endif

    auto command = AgentLocks::Get().Prepare(spec, lock_id, why);
    if (!command) {
        return std::nullopt;
    }
#ifdef __WXMSW__
    const wxString door_folder = "/door";
#else
    const wxString door_folder = "/in";
#endif
    auto door = std::make_unique<AgentDoor>(this, AgentLocks::Get().Find(lock_id)->runtime + door_folder, lock_id);
    if (!door->IsOk()) {
        why = _("The connection for the agent could not be made.");
        return std::nullopt;
    }
    m_doors[lock_id] = std::move(door);
    if (!m_project.worked || (prompt.empty() && m_project.agents.Index(agent.id) == wxNOT_FOUND)) {
        m_project.worked = true;
        if (m_project.start_command.empty()) {
            // From now on the user is asked when it changes, also before the first start
            m_project.start_command = GetStartCommand();
        }
        if (prompt.empty() && m_project.agents.Index(agent.id) == wxNOT_FOUND) { // not for a review
            m_project.agents.Add(agent.id);
        }
        m_project.Save();
    }
    return command;
}

AgentDoor* AgentManager::GetDoor(const wxString& lock_id)
{
    const auto where = m_doors.find(lock_id);
    return where == m_doors.end() ? nullptr : where->second.get();
}

// ---------------------------------------------------------------------------
// The programs of the user
// ---------------------------------------------------------------------------

namespace
{
/// What the project says about the debugger can start programs too
wxString GetDebuggerText(wxString path, wxString commands)
{
    path.Trim().Trim(false);
    commands.Trim().Trim(false);
    wxString text;
    if (!path.empty()) {
        text << "\n" << _("Debugger: ") << path;
    }
    if (!commands.empty()) {
        text << "\n" << _("Commands for the debugger: ") << commands;
    }
    return text;
}
} // namespace

wxString AgentManager::GetProjectProgram(wxString& folder, bool command_line)
{
    const ProjectPtr project = clCxxWorkspaceST::Get()->GetActiveProject();
    const BuildConfigPtr config = project ? project->GetBuildConfiguration() : nullptr;
    if (!config) {
        return {};
    }
    // Not IManager::GetProjectExecutionCommand(): it opens a terminal window for the program
    const auto expand = [&project](const wxString& text) {
        return MacroManager::Instance()->Expand(text, clGetManager(), project->GetName());
    };
    wxFileName directory(expand(config->GetWorkingDirectory()), "");
    if (directory.IsRelative()) {
        directory.MakeAbsolute(project->GetFileName().GetPath());
    }
    folder = directory.GetPath();
    const wxString command = expand(config->GetCommand()).Trim().Trim(false);
    if (command.empty()) {
        return {};
    }
    wxFileName program(command);
    if (program.IsRelative()) {
        program.MakeAbsolute(folder);
    }
    program.Normalize(wxPATH_NORM_DOTS);
    if (!command_line) {
        return program.GetFullPath();
    }
    return (clProcessLock::Quote(program.GetFullPath()) + " " + expand(config->GetCommandArguments())).Trim();
}

wxString AgentManager::GetStartCommand() const
{
    const auto* workspace = clWorkspaceManager::Get().GetWorkspace();
    if (workspace == nullptr) {
        return {};
    }
    wxString text;
    if (clFileSystemWorkspace::Get().IsOpen()) {
        wxString program;
        wxString args;
        wxString folder;
        clFileSystemWorkspace::Get().GetExecutable(program, args, folder);
        text << _("Program: ") << program << "\n" << _("Arguments: ") << args << "\n" << _("Folder: ") << folder;
        if (const auto config = clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig()) {
            text << "\n" << _("Environment: ") << config->GetEnvironment();
            text << GetDebuggerText(
                config->GetDebuggerPath(), config->GetDebuggerCommands() + "\n" + config->GetDebuggerRemoteCommands());
        }
    } else if (!workspace->GetActiveProjectName().empty()) {
        wxString folder;
        const wxString command = GetProjectProgram(folder);
        text << _("Command: ") << command << "\n" << _("Folder: ") << folder;
        const ProjectPtr project = clCxxWorkspaceST::Get()->GetActiveProject();
        const BuildConfigPtr config = project ? project->GetBuildConfiguration() : nullptr;
        if (config) {
            text << GetDebuggerText(
                config->GetDebuggerPath(),
                config->GetDebuggerStartupCmds() + "\n" + config->GetDebuggerPostRemoteConnectCmds());
        }
    }
    return text.Trim();
}

bool AgentManager::AskAboutStart(Purpose purpose)
{
    const wxString command = GetStartCommand();
    AgentProject project = m_project;
    if (project.start_mode == AgentProject::StartMode::kAsk && purpose == Purpose::kRun) {
        const auto mode = AskHowToStart(project);
        if (mode == AgentProject::StartMode::kAsk) {
            return false;
        }
        project.start_mode = mode;
        project.start_command = command;
    } else if (project.start_command.empty()) {
        project.start_command = command;
    } else if (project.start_command != command) {
        AgentQuestion question;
        question.title = _("The start command changed");
        question.text = _("This is not the same command that you started the last time. You, another program or the AI "
                          "may have changed it. Read it before you go on.");
        question.code = _("Now:") + "\n" + command + "\n\n" + _("Before:") + "\n" + project.start_command;
        question.yes = _("Start it");
        if (!AskAgentQuestion(question)) {
            return false;
        }
        project.start_command = command;
    } else {
        return true;
    }
    SetProject(project);
    return true;
}

bool AgentManager::MayStart(Purpose purpose)
{
    if (!IsOn()) {
        return true;
    }
    if (m_buildOfAgent) {
        return purpose == Purpose::kBuild && !m_project.unchecked;
    }
    if (purpose == Purpose::kLanguageServer) {
        return !m_project.unchecked; // nobody asked for it: no window. SetChecked() starts them again
    }
    if (m_asking) {
        return false; // the window is already open
    }
    m_asking = true;
    bool answer = !m_project.unchecked || ShowAgentChanges(true);
    if (answer && m_project.worked && (purpose == Purpose::kRun || purpose == Purpose::kDebug)) {
        for (const wxString& warning : m_project.warnings) {
            clGetManager()->SetStatusMessage(_("The AI says: ") + warning, 15);
        }
        answer = AskAboutStart(purpose);
    }
    m_asking = false;
    return answer;
}

bool AgentManager::Wrap(wxArrayString& args, const wxString& working_directory, Purpose purpose, wxString& why)
{
    if (!IsOn() || m_project.folders.empty() || args.empty()) {
        return true;
    }
    if (m_project.unchecked) {
        why = _("You stopped the AI, and it may have changed files. First look at the changes: AI > Show Changes.");
        return false;
    }

    AgentLocks::Spec spec = MakeRunSpec(_("Build"), working_directory);
    spec.command = args;
    const wxString own_run_folder = clStandardPaths::Get().GetUserDataDir() + "/run";
    switch (purpose) {
    case Purpose::kBuild:
        if (!m_buildOfAgent && !m_project.build_in_lock) {
            return true;
        }
        spec.network = !m_buildOfAgent || (m_project.run_allowed && m_project.run_internet)
                           ? AgentLocks::Spec::Network::kPublic
                           : AgentLocks::Spec::Network::kNone;
        // The program of a single file that is built without a project
        for (const wxString& arg : args) {
            if (arg.StartsWith(own_run_folder + "/") && !arg.Contains("/../")) {
                spec.own_writable.Add(wxFileName(arg).GetPath());
            }
        }
        break;
    case Purpose::kRun:
        if (m_project.start_mode != AgentProject::StartMode::kInLock) {
            return true;
        }
        spec.label = _("Program");
        spec.network = AgentLocks::Spec::Network::kPublic;
        spec.quiet = false;
        spec.own_folders.Add(own_run_folder);
        for (const wxString& name : m_project.secrets) {
            spec.env[name] = AgentSecrets::Load(AgentProject::GetKey(m_project.folder), name);
        }
        break;
    case Purpose::kDebug:
        // Only a debugger that the AI starts. The one of the user is not changed
        if (!m_project.run_allowed) {
            why = _("The AI may not run this project.");
            return false;
        }
        spec.label = _("Debugger of the AI");
        spec.own_folders.Add(clPython::GetDebuggerFolder());
        spec.network = m_project.run_internet ? AgentLocks::Spec::Network::kPublic : AgentLocks::Spec::Network::kNone;
        for (const wxString& name : m_project.run_secrets) {
            spec.env[name] = AgentSecrets::Load(AgentProject::GetKey(m_project.folder), name);
        }
        break;
    case Purpose::kLanguageServer: {
        spec.label = _("Language server");
        const wxString data = clStandardPaths::Get().GetUserDataDir();
        spec.own_folders.Add(data + "/python-tools");
        spec.own_folders.Add(data + "/clangd-config");
        spec.own_folders.Add(clStandardPaths::Get().GetBinFolder());
        wxString real;
        if (!ResolveInside(working_directory, {}, real)) {
            spec.folder = m_project.folders[0];
        }
        // It can not change the libraries, and Cargo would wait long for an internet that is closed. All the others
        // that use Cargo then wait too
        spec.env["CARGO_NET_OFFLINE"] = "true";
        break;
    }
    }
    for (const wxString& arg : args) {
        if (wxFileName(arg).IsAbsolute() && !arg.StartsWith("~")) {
            for (const wxString& path : GetProgramFolders(arg)) {
                wxString inside;
                // The lock of the program sees these already. Sharing a file of ~/.codelite would be refused
                const bool is_own = std::ranges::any_of(
                    spec.own_folders, [&path](const wxString& folder) { return path.StartsWith(folder + "/"); });
                if (!is_own && !path.StartsWith(own_run_folder) && !ResolveInside(path, {}, inside)) {
                    AddOnce(spec.shared, path);
                }
            }
        }
        if (!arg.Contains("=")) {
            break; // only the program itself: env NAME=VALUE ... /path/to/program
        }
    }

    wxString id;
    const auto command = AgentLocks::Get().Prepare(spec, id, why);
    if (!command) {
        return false;
    }
    args = *command;
    return true;
}

// ---------------------------------------------------------------------------
// Stop, changes, safe points
// ---------------------------------------------------------------------------

bool AgentManager::EndLocks()
{
    m_doors.clear(); // no more requests
    m_buildOfAgent = false;
    return AgentLocks::Get().StopAll();
}

void AgentManager::SendStopped(bool ended)
{
    Log("stop", ended ? _("Everything of the AI has ended") : _("A program of the AI did not end"));
    clCommandEvent event{wxEVT_AGENT_STOPPED};
    event.SetInt(ended ? 1 : 0);
    EventNotifier::Get()->ProcessEvent(event);
}

void AgentManager::StopAll()
{
    const bool ended = EndLocks();
    if (IsOn()) {
        AgentProject project = m_project;
        project.unchecked = project.worked && !project.last_point.empty();
        project.run_allowed = false;
        SetProject(project);
    }
    SendStopped(ended);
}

void AgentManager::SetChecked()
{
    if (!m_project.unchecked) {
        return;
    }
    AgentProject project = m_project;
    project.unchecked = false;
    SetProject(project);
    RestartLanguageServers();
}

void AgentManager::SavePoint(const wxString& label)
{
    if (IsOn()) {
        m_points.Save(m_project.folders, label);
    }
}

void AgentManager::OnTaskStarted() { SavePoint(_("Before a task of the AI")); }

void AgentManager::OnPointSaved(clCommandEvent& event)
{
    event.Skip();
    if (event.GetString().empty()) {
        Log("error", _("A safe point could not be saved"));
    } else if (IsOn() && !m_project.unchecked && m_project.last_point != event.GetString()) {
        m_project.last_point = event.GetString();
        m_project.Save();
    }
}

// ---------------------------------------------------------------------------
// The activity list
// ---------------------------------------------------------------------------

void AgentManager::Log(const wxString& kind, const wxString& text)
{
    clCommandEvent event{wxEVT_AGENT_ACTIVITY};
    event.SetFileName(kind);
    event.SetString(text);
    EventNotifier::Get()->AddPendingEvent(event);
}

void AgentManager::OnLockStarted(clCommandEvent& event)
{
    event.Skip();
    if (const auto* lock = AgentLocks::Get().Find(event.GetString())) {
        Log("start", lock->label);
    }
    if (!m_timer.IsRunning()) {
        m_timer.Start(kTimerMs);
    }
}

void AgentManager::OnLockEnded(clCommandEvent& event)
{
    event.Skip();
    m_doors.erase(event.GetString());
    m_gateLogSize.erase(event.GetString());
    m_programs.erase(event.GetString());
    if (AgentLocks::Get().GetRunning().empty()) {
        m_timer.Stop();
    }
}

void AgentManager::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    bool has_agent = false;
    for (const auto& lock : AgentLocks::Get().GetRunning()) {
        ReadGateLog(lock);
        ReadPrograms(lock);
        has_agent = has_agent || lock.is_agent;
    }
    if (++m_ticks % kTicksBetweenPoints == 0 && has_agent) {
        SavePoint(_("While the AI works"));
    }
}

void AgentManager::ReadGateLog(const AgentLocks::Lock& lock)
{
    std::ifstream in(ToPath(lock.runtime + "/gate.log"));
    size_t& done = m_gateLogSize[lock.id];
    in.seekg(static_cast<std::streamoff>(done));
    std::string line;
    for (int i = 0; i < 200 && std::getline(in, line) && !in.eof(); ++i) {
        done += line.size() + 1;
        const json entry = json::parse(line, nullptr, false);
        if (!entry.is_object() || !entry.contains("requested_host") || !entry.contains("allow")) {
            continue;
        }
        const bool allowed = entry["allow"].is_boolean() && entry["allow"].get<bool>();
        const auto& host = entry["requested_host"];
        const wxString text =
            lock.label + ": " +
            wxString::FromUTF8(AgentRules::MakeVisible(host.is_string() ? host.get<std::string>() : "?", false)) +
            (allowed ? wxString() : " (" + _("refused") + ")");
        // An agent talks to its company all the time: once in a row is enough
        if (m_lastSites[lock.id] != text) {
            m_lastSites[lock.id] = text;
            Log("site", text);
        }
    }
}

void AgentManager::ReadPrograms(const AgentLocks::Lock& lock)
{
    if (lock.label == _("Language server")) {
        return;
    }
#ifdef __WXMSW__
    // All programs below the one that the guard started. Windows tells only their names, not their arguments
    std::map<int, std::vector<std::pair<int, wxString>>> children;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        children[entry.th32ParentProcessID].emplace_back(entry.th32ProcessID, wxString(entry.szExeFile));
    }
    CloseHandle(snapshot);

    std::map<int, wxString> now;
    std::vector<int> todo{lock.pid};
    while (!todo.empty() && now.size() < 2000) {
        const int pid = todo.back();
        todo.pop_back();
        for (const auto& [child, name] : children[pid]) {
            if (!now.count(child)) {
                todo.push_back(child);
                now[child] = wxString::FromUTF8(AgentRules::MakeVisible(name.ToStdString(wxConvUTF8), false));
            }
        }
    }
#else
    // All programs below process 1 of the lock. /proc is read once for all of them
    std::map<int, std::vector<int>> children;
    DIR* proc = opendir("/proc");
    if (proc == nullptr) {
        return;
    }
    while (const dirent* entry = readdir(proc)) {
        const int pid = atoi(entry->d_name);
        if (pid <= 0) {
            continue;
        }
        std::ifstream in("/proc/" + std::to_string(pid) + "/stat");
        std::string text;
        std::getline(in, text);
        const auto end = text.rfind(')');
        if (end != std::string::npos && end + 4 < text.size()) {
            children[atoi(text.c_str() + end + 4)].push_back(pid);
        }
    }
    closedir(proc);

    std::map<int, wxString> now;
    std::vector<int> todo{lock.pid};
    while (!todo.empty()) {
        const int pid = todo.back();
        todo.pop_back();
        for (const int child : children[pid]) {
            todo.push_back(child);
            std::ifstream in("/proc/" + std::to_string(child) + "/cmdline");
            std::stringstream text;
            text << in.rdbuf();
            std::string command = text.str().substr(0, 200);
            std::ranges::replace(command, '\0', ' ');
            now[child] = wxString::FromUTF8(AgentRules::MakeVisible(command, false)).Trim();
        }
    }
#endif
    auto& known = m_programs[lock.id];
    for (const auto& [pid, command] : now) {
        const auto before = known.find(pid);
        if (!command.empty() && (before == known.end() || before->second != command) && !command.StartsWith("socat ") &&
            !command.StartsWith("grep -q :0")) {
            Log("program", lock.label + ": " + command);
        }
    }
    known = now;
}
