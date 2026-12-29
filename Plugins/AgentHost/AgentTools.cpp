#include "AgentTools.hpp"

#include "../../AgentGuard/Rules.hpp"
#include "AgentDialogs.hpp"
#include "AgentFiles.hpp"
#include "AgentLinks.hpp"
#include "AsyncProcess/processreaderthread.h"
#include "Debugger/debuggermanager.h"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "Keyboard/clCommandRunner.hpp"
#include "Keyboard/clKeyboardManager.h"
#include "LSP/LSPEvent.h"
#include "Problems/RunErrors.hpp"
#include "Rust/clCargoProject.hpp"
#include "StringUtils.h"
#include "Xmake/clXmakeProject.hpp"
#include "build_settings_config.h"
#include "clProcessLock.hpp"
#include "clSettingsAccess.hpp"
#include "clWorkspaceManager.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"
#include "workspace.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <ranges>
#include <sstream>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/frame.h>
#include <wx/menu.h>
#include <wx/regex.h>
#include <wx/tokenzr.h>
#include <wx/xrc/xmlres.h>

using json = nlohmann::json;

namespace
{
constexpr long long kAnswerMs = 90 * 1000; ///< the tools of the agents end a command after about two minutes
constexpr long long kBuildStartMs = 10 * 1000;
constexpr long long kQuietMs = 10 * 60 * 1000;
constexpr size_t kMaxOutput = 200 * 1000;
constexpr int kMaxNoes = 3;
constexpr size_t kMaxWindows = 5; ///< that an agent can open in kQuietMs
constexpr size_t kMaxWarnings = 10;

long long Now() { return wxGetUTCTimeMillis().GetValue(); }

/// The user reads it in a window before it starts
constexpr size_t kMaxScript = 20000;

std::string ReadBytes(const wxString& path, size_t max)
{
    std::ifstream in(path.ToStdString(wxConvUTF8), std::ios::binary);
    std::string bytes(max, '\0');
    in.read(bytes.data(), static_cast<std::streamsize>(max));
    bytes.resize(static_cast<size_t>(std::max<std::streamsize>(in.gcount(), 0)));
    return bytes;
}

wxString ReadText(const wxString& path)
{
    std::ifstream in(path.ToStdString(wxConvUTF8), std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return wxString::FromUTF8(text.str());
}

json ReadJson(const wxString& name)
{
    std::ifstream in((GetAgentResources() + "/" + name).ToStdString(wxConvUTF8));
    json result = json::parse(in, nullptr, false);
    return result.is_object() ? result : json::object();
}

wxString GetText(const json& value) { return wxString::FromUTF8(value.get<std::string>()); }

wxArrayString GetLines(const wxString& text) { return ::wxStringTokenize(text, "\n", wxTOKEN_STRTOK); }

/// What the build printed, without the colour codes
wxString GetBuildText()
{
    wxString text;
    StringUtils::StripTerminalColouring(clGetManager()->GetBuildOutput(), text);
    return text;
}

/// Lower case, and "color" like "colour"
wxString OneSpelling(wxString text)
{
    text.MakeLower();
    text.Replace("color", "colour");
    return text;
}

wxString GetEnd(const wxString& text, size_t count)
{
    const wxArrayString lines = GetLines(text);
    wxString result;
    if (lines.size() > count) {
        result << "(" << lines.size() - count << " earlier lines)\n";
    }
    for (size_t i = lines.size() > count ? lines.size() - count : 0; i < lines.size(); ++i) {
        result << lines[i] << "\n";
    }
    return result;
}

/// One word is a complete command for the shell. Several are the parts of a command
wxString ToShellCommand(const wxArrayString& words)
{
    wxString command;
    for (const wxString& word : words) {
        command << (command.empty() ? "" : " ")
                << (words.size() > 1 && word.Contains(" ") ? clProcessLock::Quote(word) : word);
    }
    return command;
}

constexpr const char* kReferenceFile = "codelite-reference.md";

/// "Header > Label" in the language of the user
wxString Translate(const wxString& name)
{
    wxString result;
    for (wxString part : ::wxStringTokenize(name, ">")) {
        part.Trim().Trim(false);
        result << (result.empty() ? "" : " > ") << wxGetTranslation(part);
    }
    return result;
}

/// The name of an option in settings.json. "? " in front: the user is asked first
wxString GetSettingName(wxString text, bool& asks)
{
    asks = text.StartsWith("? ", &text);
    return Translate(text);
}

/// The topics of show-window, and the commands that open them. Empty: a window of the AI
const std::map<wxString, wxString>& GetWindows()
{
    static const std::map<wxString, wxString> kWindows = {
        {"run-debug", ""},
        {"permitted-folders", ""},
        {"secrets", ""},
        {"changes", ""},
        {"ai-settings", "agent_host_settings"},
        {"settings", "wxID_PREFERENCES"},
        {"plugins", "manage_plugins"},
        {"environment-variables", "add_envvar"},
        {"compilers", "advance_settings"},
        {"keyboard-shortcuts", "configure_accelerators"},
        {"theme", "syntax_highlight"},
        {"code-intelligence", "tags_options"},
        {"language-servers", "language-server-settings"},
        {"formatter", "formatter_options"},
        {"debugger", "debugger_settings"},
        {"debug-adapters", "lldb_settings"},
        {"run-configurations", "run_configurations"},
        {"project-settings", "project_properties"},
        {"build-types", "configuration_manager"},
        {"git-settings", "git_settings"},
        {"commit", "git_commit"},
        {"commit-list", "git_browse_commit_list"},
        {"changed-files", "git_list_modified"},
        {"local-history", "local_history"},
        {"deleted-files", "local_history_deleted"},
        {"new-project", "new_project"},
        {"new-workspace", "new_workspace"},
        {"open-folder", "open_folder"},
        {"find-in-files", "find_in_files"},
        {"replace-in-files", "replace_in_files"},
        {"go-to-symbol", "find_workspace_symbol"},
        {"command-palette", "ID_GOTO_ANYTHING"},
        {"setup-wizard", "run_setup_wizard"},
    };
    return kWindows;
}

void AddMenu(wxString& text,
             const wxString& path,
             const wxMenu& menu,
             const std::map<wxString, wxString>& names,
             const MenuItemDataMap_t& keys)
{
    for (const wxMenuItem* item : menu.GetMenuItems()) {
        if (item->IsSeparator()) {
            continue;
        }
        const wxString label =
            path + " > " + clKeyboardManager::RemoveShortcutFromLabel(item->GetItemLabelText()).BeforeFirst('\t');
        if (item->GetSubMenu() != nullptr) {
            if (!label.EndsWith("Recent Files") && !label.EndsWith("Recent Workspaces")) { // private
                AddMenu(text, label, *item->GetSubMenu(), names, keys);
            }
            continue;
        }
        const wxString id = wxXmlResource::FindXRCIDById(item->GetId());
        text << "- " << label;
        if (const auto key = keys.find(id); key != keys.end() && key->second.accel.IsOk()) {
            text << " [" << key->second.GetShortcutsDisplayString() << "]";
        }
        const auto name = names.find(id);
        text << ": " << (name == names.end() ? wxString("(user)") : name->second)
             << (name != names.end() && item->IsCheckable() && name->second.StartsWith("`do ") ? " on|off" : "")
             << "\n";
    }
}

/// A few lines of the shipped documentation that have all the words
wxString FindInDocs(const std::function<bool(const wxString&)>& matches)
{
    wxArrayString files;
    wxDir::GetAllFiles(GetAgentResources() + "/docs", &files, "*.md", wxDIR_FILES);
    files.Sort();
    wxString text;
    int count = 0;
    for (const wxString& file : files) {
        for (const wxString& line : GetLines(ReadText(file))) {
            if (count < 6 && matches(line)) {
                text << "read " << file << ": " << line.Left(200) << "\n";
                ++count;
                break; // one line is enough to know the page
            }
        }
    }
    return text;
}

clFileSystemWorkspaceConfig::Ptr_t GetFolderConfig()
{
    return clFileSystemWorkspace::Get().IsOpen() ? clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig()
                                                 : nullptr;
}

wxArrayString GetBuildTypes(wxString& selected)
{
    if (const auto config = GetFolderConfig()) {
        selected = config->GetName();
        return clFileSystemWorkspace::Get().GetSettings().GetConfigs();
    }
    wxArrayString names;
    if (clCxxWorkspaceST::Get()->IsOpen()) {
        const auto matrix = clCxxWorkspaceST::Get()->GetBuildMatrix();
        selected = matrix->GetSelectedConfigurationName();
        for (const auto& config : matrix->GetConfigurations()) {
            names.Add(config->GetName());
        }
    }
    return names;
}

/// "app" alone would be searched in the PATH. Variables such as $(WorkspacePath) stay as they are
wxString ToProjectPath(const wxString& path)
{
    if (path.empty() || path.StartsWith("$") || wxFileName(path).IsAbsolute()) {
        return path;
    }
    wxFileName file(path);
    file.MakeAbsolute(clFileSystemWorkspace::Get().GetDir());
    return file.GetFullPath();
}
} // namespace

wxString GetStartText(const AgentProject& project)
{
    wxString text = ReadText(GetAgentResources() + "/start.md");
    text.Replace("{folders}", wxJoin(project.folders, ',', 0));
    text.Replace("{shared}", project.shared.empty() ? wxString("none") : wxJoin(project.shared, ',', 0));
    text.Replace("{secrets}", project.secrets.empty() ? wxString("none") : wxJoin(project.secrets, ',', 0));
    text.Replace("{actions}", GetAgentResources() + "/actions.md");
    text.Replace("{reference}", GetReferencePath());
    text.Replace("{docs}", GetAgentResources() + "/docs");
    return text;
}

wxString GetReferencePath() { return wxGetHomeDir() + "/" + kReferenceFile; }

wxString GetReference()
{
    wxString text =
        "# CodeLite, everything it can do\n\nWritten by CodeLite when this conversation started. One line for "
        "each thing, so search it with grep.\n\n"
        "- `set <name>`: you can change it yourself with codelite-tools set <name>=<value>\n"
        "- `do <name>`: you can do it yourself with codelite-tools do <name>\n"
        "- `show-window <name>`: you can open the window, the user decides in it\n"
        "- (asks): the user is asked first\n"
        "- (user): only the user can do it. Explain where it is\n"
        "\nLonger explanations: ";
    text << GetAgentResources() << "/docs/*.md\n\n## Options\n\nThe window is File > Preferences > Settings.\n\n";
    const json settings = ReadJson("settings.json");
    std::map<wxString, wxString> names; // full name -> what the agent can use
    for (const auto& [name, value] : settings.items()) {
        bool asks = false;
        const wxString full_name = GetSettingName(GetText(value), asks);
        names[full_name] = "`set " + wxString::FromUTF8(name) + "`" + (asks ? " (asks)" : "");
    }
    if (auto* access = clSettingsAccess::Get()) {
        wxString page;
        for (const clSettingInfo& setting : access->List()) {
            if (setting.page != page) {
                page = setting.page;
                text << "### " << page << "\n";
            }
            const auto name = names.find(setting.name);
            text << "- " << setting.name << ": " << (name == names.end() ? wxString("(user)") : name->second);
            if (!setting.choices.empty() && setting.choices.size() <= 12) {
                text << " = " << wxJoin(setting.choices, '|', 0);
            } else if (setting.is_number) {
                text << " = " << setting.min << " to " << setting.max;
            }
            wxString description = setting.description;
            description.Replace("\n", " ");
            text << (description.empty() ? "" : ". ") << description.Left(300) << "\n";
        }
    }

    text << "\n## Menus\n\n";
    names.clear();
    const json commands = ReadJson("commands.json");
    for (const auto& [name, id] : commands.items()) {
        names[GetText(id)] = "`do " + wxString::FromUTF8(name) + "`";
    }
    for (const auto& [name, id] : GetWindows()) {
        if (!id.empty()) {
            names[id] = "`show-window " + name + "`";
        }
    }
    MenuItemDataMap_t keys;
    clKeyboardManager::Get()->GetAllAccelerators(keys);
    if (const wxMenuBar* bar = clGetManager()->GetMenuBar()) {
        for (size_t i = 0; i < bar->GetMenuCount(); ++i) {
            AddMenu(text, bar->GetMenuLabelText(i), *bar->GetMenu(i), names, keys);
        }
    }
    text << "\n" << ReadText(GetAgentResources() + "/actions.md");
    return text;
}

wxString AgentTools::JoinFrom(const wxArrayString& args, size_t first)
{
    wxString text;
    for (size_t i = first; i < args.size(); ++i) {
        text << (text.empty() ? "" : " ") << args[i];
    }
    return text;
}

void AgentTools::SendFrameCommand(const wxString& id)
{
    wxCommandEvent event(wxEVT_MENU, wxXmlResource::GetXRCID(id));
    event.SetEventObject(EventNotifier::Get()->TopFrame());
    EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
}

AgentTools::AgentTools(AgentManager* manager)
    : m_manager(manager)
    , m_settings(ReadJson("settings.json"))
    , m_commands(ReadJson("commands.json"))
    , m_timer(this)
{
    m_manager->Bind(wxEVT_AGENT_REQUEST, &AgentTools::OnRequest, this);
    BindDebugger(true);
    Bind(wxEVT_TIMER, &AgentTools::OnTimer, this, m_timer.GetId());
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &AgentTools::OnProcessOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_STDERR, &AgentTools::OnProcessOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &AgentTools::OnProcessEnded, this);
    auto* notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_BUILD_STARTED, &AgentTools::OnBuildStarted, this);
    notifier->Bind(wxEVT_BUILD_ENDED, &AgentTools::OnBuildEnded, this);
    notifier->Bind(wxEVT_BUILD_NOT_STARTED, &AgentTools::OnBuildNotStarted, this);
    notifier->Bind(wxEVT_RUN_OUTPUT_CHANGED, &AgentTools::OnRunOutput, this);
    notifier->Bind(wxEVT_CMD_IS_PROGRAM_RUNNING, &AgentTools::OnIsProgramRunning, this);
    notifier->Bind(wxEVT_CMD_STOP_EXECUTED_PROGRAM, &AgentTools::OnStopProgram, this);
    notifier->Bind(wxEVT_LSP_SET_DIAGNOSTICS, &AgentTools::OnDiagnostics, this);
    notifier->Bind(wxEVT_LSP_CLEAR_DIAGNOSTICS, &AgentTools::OnDiagnostics, this);
    notifier->Bind(wxEVT_AGENT_STOPPED, &AgentTools::OnAgentStopped, this);
    notifier->Bind(wxEVT_AGENT_LOCK_ENDED, &AgentTools::OnLockEnded, this);
    notifier->Bind(wxEVT_AGENT_PROJECT_CHANGED, &AgentTools::OnProjectChanged, this);
}

AgentTools::~AgentTools()
{
    m_manager->Unbind(wxEVT_AGENT_REQUEST, &AgentTools::OnRequest, this);
    BindDebugger(false);
    auto* notifier = EventNotifier::Get();
    notifier->Unbind(wxEVT_BUILD_STARTED, &AgentTools::OnBuildStarted, this);
    notifier->Unbind(wxEVT_BUILD_ENDED, &AgentTools::OnBuildEnded, this);
    notifier->Unbind(wxEVT_BUILD_NOT_STARTED, &AgentTools::OnBuildNotStarted, this);
    notifier->Unbind(wxEVT_RUN_OUTPUT_CHANGED, &AgentTools::OnRunOutput, this);
    notifier->Unbind(wxEVT_CMD_IS_PROGRAM_RUNNING, &AgentTools::OnIsProgramRunning, this);
    notifier->Unbind(wxEVT_CMD_STOP_EXECUTED_PROGRAM, &AgentTools::OnStopProgram, this);
    notifier->Unbind(wxEVT_LSP_SET_DIAGNOSTICS, &AgentTools::OnDiagnostics, this);
    notifier->Unbind(wxEVT_LSP_CLEAR_DIAGNOSTICS, &AgentTools::OnDiagnostics, this);
    notifier->Unbind(wxEVT_AGENT_STOPPED, &AgentTools::OnAgentStopped, this);
    notifier->Unbind(wxEVT_AGENT_LOCK_ENDED, &AgentTools::OnLockEnded, this);
    notifier->Unbind(wxEVT_AGENT_PROJECT_CHANGED, &AgentTools::OnProjectChanged, this);
    for (auto& [number, job] : m_jobs) {
        wxDELETE(job.process);
    }
}

const std::map<wxString, AgentTools::Action>& AgentTools::GetActions()
{
    static const std::map<wxString, Action> actions = {
        {"status", &AgentTools::DoStatus},
        {"find", &AgentTools::DoFind},
        {"set", &AgentTools::DoSet},
        {"do", &AgentTools::DoCommand},
        {"build", &AgentTools::DoBuild},
        {"build-log", &AgentTools::DoBuildLog},
        {"stop-build", &AgentTools::DoStopBuild},
        {"build-type", &AgentTools::DoBuildType},
        {"setup-project", &AgentTools::DoSetupProject},
        {"run", &AgentTools::DoRun},
        {"disassembly", &AgentTools::DoDisassembly},
        {"stop-run", &AgentTools::DoStopRun},
        {"program-output", &AgentTools::DoProgramOutput},
        {"breakpoint", &AgentTools::DoBreakpoint},
        {"problems", &AgentTools::DoProblems},
        {"editor", &AgentTools::DoEditor},
        {"show", &AgentTools::DoShow},
        {"format", &AgentTools::DoFormat},
        {"download", &AgentTools::DoDownload},
        {"warn", &AgentTools::DoWarn},
        {"open-link", &AgentTools::DoOpenLink},
        {"help", &AgentTools::DoHelp},
        {"show-window", &AgentTools::DoShowWindow},
        {"request-folder", &AgentTools::DoRequestFolder},
        {"libraries", &AgentTools::DoLibraries},
        {"add-library", &AgentTools::DoAddLibrary},
        {"wait", &AgentTools::DoWait},
        {"variables", &AgentTools::DoInspect},
        {"call-stack", &AgentTools::DoInspect},
        {"threads", &AgentTools::DoInspect},
        {"debug", &AgentTools::DoDebug},
        {"breakpoints", &AgentTools::DoBreakpoints},
        {"symbol", &AgentTools::DoSymbol},
        {"references", &AgentTools::DoReferences},
        {"rename-symbol", &AgentTools::DoRenameSymbol},
        {"project-file", &AgentTools::DoProjectFile},
        {"shortcut", &AgentTools::DoShortcut},
        {"keymap", &AgentTools::DoKeymap},
        {"plugin", &AgentTools::DoPlugin},
        {"code-font", &AgentTools::DoCodeFont},
    };
    return actions;
}

// ---------------------------------------------------------------------------
// Requests and answers
// ---------------------------------------------------------------------------

void AgentTools::OnRequest(wxThreadEvent& event)
{
    Request request;
    request.lock_id = event.GetString();
    request.number = event.GetInt();
    const json message = json::parse(event.GetPayload<std::string>(), nullptr, false);
    if (message.is_object() && message.contains("args") && message["args"].is_array()) {
        for (const json& arg : message["args"]) {
            if (arg.is_string()) {
                request.args.Add(GetText(arg));
            }
        }
        if (message.contains("cwd") && message["cwd"].is_string()) {
            request.folder = GetText(message["cwd"]);
        }
    }
    if (request.args.empty() || !m_manager->IsOn()) {
        Answer(request, Refuse("This is not a valid request."));
        return;
    }
    const auto action = GetActions().find(request.args[0]);
    if (action == GetActions().end()) {
        // Menu commands are asked for as actions, too: say how they are run
        const std::string name = request.args[0].ToStdString(wxConvUTF8);
        Answer(
            request,
            Refuse(m_commands.contains(name)
                       ? "This is a command of the menus. Use: codelite-tools do " + request.args[0]
                       : wxString("There is no action with this name. Search the list: codelite-tools find <word>")));
        return;
    }
    if (request.args.size() == 2 && (request.args[1] == "--help" || request.args[1] == "-h")) {
        wxString text;
        for (const wxString& line : GetLines(ReadText(GetAgentResources() + "/actions.md"))) {
            if (line.StartsWith("- `" + request.args[0] + "`") || line.StartsWith("- `" + request.args[0] + " ")) {
                text << line << "\n";
            }
        }
        Answer(request, {true, text});
        return;
    }
    // Reading a job again and again would fill the list
    if (request.args[0] != "wait") {
        m_manager->Log("action", JoinFrom(request.args, 0).Left(300));
    }
    AnswerAction(request, (this->*action->second)(request));
}

void AgentTools::AnswerAction(const Request& request, const std::optional<Reply>& reply)
{
    const auto question = std::ranges::find_if(m_jobs, [&request](const auto& entry) {
        const Job& job = entry.second;
        return job.kind == Job::Kind::kQuestion && !job.done && job.asked_by == request.number &&
               job.lock_id == request.lock_id;
    });
    if (question == m_jobs.end()) {
        if (reply) {
            Answer(request, *reply);
        }
        return;
    }
    const int number = question->first;
    if (reply) {
        Finish(number, *reply);
        return;
    }
    // Something else goes on after the yes, and answers the request. That is too late if it was answered already
    if (question->second.request.number == request.number && question->second.waiting) {
        m_jobs.erase(question);
        return;
    }
    if (number != m_jobCount) {
        m_jobs[m_jobCount].waiting = false;
    }
    Finish(number, {true, wxString("The user said yes. Get the result with: codelite-tools wait ") << m_jobCount});
}

void AgentTools::Answer(const Request& request, const Reply& reply)
{
    // The lock can have ended while the user read a question
    if (auto* door = m_manager->GetDoor(request.lock_id)) {
        door->Answer(request.number, reply.ok, m_manager->HideSecrets(reply.text).Trim().ToStdString(wxConvUTF8));
    }
}

bool AgentTools::MayBother(wxString& why)
{
    if (m_asking) {
        why = "The user is looking at another question. Wait for its answer first.";
        return false;
    }
    if (Now() < m_quietUntil) {
        why = "The user said no several times. Do not ask again now. Tell the user in the chat what you need and why.";
        return false;
    }
    return true;
}

bool AgentTools::MayOpenWindow(wxString& why)
{
    if (!MayBother(why)) {
        return false;
    }
    std::erase_if(m_windows, [](long long when) { return Now() - when > kQuietMs; });
    if (m_windows.size() >= kMaxWindows) {
        why = "You opened several windows already. Tell the user where it is instead.";
        return false;
    }
    m_windows.push_back(Now());
    return true;
}

bool AgentTools::Ask(const Request& request, const AgentQuestion& question, wxString& why)
{
    if (!MayBother(why)) {
        return false;
    }
    if (m_noes.count(question.code)) {
        why = "The user already said no to exactly this. Do not ask again. Explain in the chat what you need and why.";
        return false;
    }
    const bool has_job = std::ranges::any_of(m_jobs, [&request](const auto& entry) {
        return entry.second.kind == Job::Kind::kQuestion && !entry.second.done &&
               entry.second.asked_by == request.number && entry.second.lock_id == request.lock_id;
    });
    if (!has_job) {
        // The user can need longer than the tool of the agent waits
        Job job;
        job.kind = Job::Kind::kQuestion;
        job.request = request;
        job.asked_by = request.number;
        job.lock_id = request.lock_id;
        AddJob(std::move(job));
    }
    m_asking = true;
    const bool yes = AskAgentQuestion(question);
    m_asking = false;
    if (m_manager->GetDoor(request.lock_id) == nullptr) {
        why = "Stopped.";
        return false;
    }
    if (yes) {
        m_refused = 0;
        return true;
    }
    m_noes.insert(question.code);
    if (++m_refused >= kMaxNoes) {
        m_refused = 0;
        m_quietUntil = Now() + kQuietMs;
    }
    why = "The user said no. Do not ask again. Find another way, or explain in the chat what you need and why.";
    return false;
}

int AgentTools::AddJob(Job job)
{
    ForgetOldJobs();
    job.since = Now();
    m_jobs[++m_jobCount] = std::move(job);
    if (!m_timer.IsRunning()) {
        m_timer.Start(200);
    }
    return m_jobCount;
}

void AgentTools::ForgetOldJobs()
{
    constexpr size_t kMaxJobs = 20;
    for (auto it = m_jobs.begin(); it != m_jobs.end() && m_jobs.size() > kMaxJobs;) {
        it = it->second.done ? m_jobs.erase(it) : std::next(it);
    }
}

void AgentTools::Finish(int number, const Reply& reply)
{
    const auto where = m_jobs.find(number);
    if (where == m_jobs.end() || where->second.done) {
        return;
    }
    Job& job = where->second;
    job.done = true;
    job.reply = reply;
    if (job.waiting) {
        job.waiting = false;
        Answer(job.request, reply);
    }
    if (number == m_buildJob) {
        m_buildJob = 0;
        m_manager->SetBuildOfAgent(false);
    }
}

void AgentTools::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    bool busy = false;
    std::vector<int> not_started;
    std::vector<int> ended;
    std::vector<int> debugging;
    std::vector<int> silent;
    for (auto& [number, job] : m_jobs) {
        if (job.done) {
            continue;
        }
        busy = true;
        if (job.kind == Job::Kind::kStep || job.kind == Job::Kind::kInspect) {
            debugging.push_back(number);
        } else if (job.kind == Job::Kind::kLanguage) {
            if (Now() > job.limit) {
                silent.push_back(number);
            }
        } else if (job.kind == Job::Kind::kBuild && !job.started && Now() - job.since > kBuildStartMs) {
            not_started.push_back(number);
        } else if (job.ended != 0 && Now() - job.ended > 3000) {
            ended.push_back(number); // its lock did not tell the exit code
        } else if (job.limit != 0 && Now() > job.limit) {
            job.limit = 0;
            job.output << "\n(ended by CodeLite: it took too long)\n";
            AgentLocks::Get().Stop(job.lock_id);
        } else if (job.waiting && Now() - job.since > kAnswerMs) {
            job.waiting = false;
            const wxString text = job.kind == Job::Kind::kQuestion
                                      ? "The user has not answered the question yet. Go on with other work, and look "
                                        "once at the end: codelite-tools wait "
                                      : "Still running. Get the result with: codelite-tools wait ";
            Answer(job.request, {true, wxString(text) << number});
        }
    }
    for (const int number : not_started) {
        if (clCargoProject::Get().HasBuildCommand() &&
            !clCargoProject::IsTrusted(clFileSystemWorkspace::Get().GetDir())) {
            Finish(number,
                   Refuse("The build did not start: CodeLite asks the user if they trust this project. Tell them, and "
                          "build again after they answered."));
            continue;
        }
        Finish(number,
               Refuse("The build did not start. Does the project have a build command? See: codelite-tools status, and "
                      "codelite-tools setup-project"));
    }
    std::ranges::for_each(ended, [this](int number) { FinishProgram(number); });
    std::ranges::for_each(debugging, [this](int number) { CheckDebugJob(number); });
    for (const int number : silent) {
        Finish(number, Refuse("The language server did not answer. Search in the files yourself."));
    }
    if (!busy) {
        m_timer.Stop();
    }
}

std::optional<AgentTools::Reply> AgentTools::DoWait(const Request& request)
{
    long number = 0;
    if (request.args.size() < 2 || !request.args[1].ToLong(&number) || !m_jobs.count(static_cast<int>(number))) {
        return Refuse("Use: codelite-tools wait <number>");
    }
    Job& job = m_jobs[static_cast<int>(number)];
    if (job.done) {
        return job.reply;
    }
    if (job.waiting) {
        return Refuse("You already wait for it.");
    }
    job.request = request;
    job.waiting = true;
    job.since = Now();
    return std::nullopt;
}

void AgentTools::OnAgentStopped(clCommandEvent& event)
{
    event.Skip();
    for (auto& [number, job] : m_jobs) {
        job.done = true;
    }
    if (m_buildJob != 0) {
        m_buildJob = 0;
        SendFrameCommand("stop_active_project_build");
    }
    m_quietUntil = 0;
    m_refused = 0;
    m_noes.clear();
}

void AgentTools::OnProjectChanged(clCommandEvent& event)
{
    event.Skip();
    if (!m_manager->IsOn()) {
        m_problems = ProblemsModel();
        m_runOutput.clear();
    }
}

// ---------------------------------------------------------------------------
// The project
// ---------------------------------------------------------------------------

std::optional<AgentTools::Reply> AgentTools::DoStatus(const Request& request)
{
    wxUnusedVar(request);
    const AgentProject& project = m_manager->GetProject();
    const auto* workspace = clWorkspaceManager::Get().GetWorkspace();
    if (workspace == nullptr) {
        return Refuse("No project is open.");
    }
    wxString selected;
    const wxArrayString types = GetBuildTypes(selected);
    wxString text;
    text << "project: " << workspace->GetDir() << (GetFolderConfig() ? " (folder)" : " (CodeLite workspace)") << "\n";
    text << "active project: " << workspace->GetActiveProjectName() << "\n";
    text << "build types: " << wxJoin(types, ',', 0) << ", selected: " << selected << "\n";
    if (const auto config = GetFolderConfig()) {
        const bool is_known_project =
            clXmakeProject::Get().HasBuildCommand() || clCargoProject::Get().HasBuildCommand();
        for (const auto& [name, command] : config->GetBuildTargets()) {
            text << "target " << name << ": "
                 << (!command.empty()   ? command
                     : is_known_project ? wxString("(CodeLite knows how)")
                                        : wxString("(not set, use: codelite-tools setup-project)"))
                 << "\n";
        }
        if (clXmakeProject::Get().HasBuildCommand()) {
            text << GetXmakeStatus();
        } else if (clCargoProject::Get().HasBuildCommand()) {
            text << GetCargoStatus();
        }
        wxString program = config->GetExecutable();
        if (program.empty()) {
            program = clXmakeProject::Get().IsOpen() ? clXmakeProject::Get().GetProgram()
                                                     : clCargoProject::Get().GetProgram();
        }
        text << "program: " << program << " " << config->GetArgs() << "\n";
        if (IsPythonProject() && config->GetExecutable().empty()) {
            text << "language: Python, debug with: codelite-tools debug <file.py> [test name]\n";
        } else {
            text << "compiler: " << config->GetCompiler() << ", debugger: " << config->GetDebugger() << "\n";
        }
    }
    if (clCxxWorkspaceST::Get()->IsOpen()) {
        text << "files: this project has a list of its files. After you made a new file: codelite-tools project-file "
                "add <file>. Do not edit the .project file, CodeLite does not see that\n";
    }
    text << "permitted folders: " << wxJoin(project.folders, ',', 0) << "\n";
    text << "read-only folders: " << wxJoin(project.shared, ',', 0) << "\n";
    text << "you may run the program: "
         << (project.run_allowed ? "yes, but only with: codelite-tools run, codelite-tools debug"
                                 : "no (see: help run-debug)")
         << "\n";
    text << "internet: not in your own shell. In codelite-tools build, run and debug: "
         << (project.run_allowed && project.run_internet ? "yes" : "no") << "\n";
    text << "secrets (names only): " << wxJoin(project.secrets, ',', 0) << "\n";
    text << "problems shown: " << m_problems.GetProblems().size() << "\n";
    const DebugState debugger = GetDebugState();
    text << "debugger: "
         << (!debugger.running  ? "not running"
             : debugger.stopped ? "the program is stopped. See: codelite-tools call-stack, variables"
                                : "the program is running")
         << "\n";
    text << DoEditor(request)->text;
    return Reply{true, text};
}

std::optional<AgentTools::Reply> AgentTools::DoEditor(const Request& request)
{
    wxUnusedVar(request);
    // Only files of the project: the user can have a private file open
    const auto inside = [this](IEditor* editor) {
        wxString real;
        return editor != nullptr && m_manager->ResolveInside(editor->GetFileName().GetFullPath(), {}, real);
    };
    wxString text;
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        if (inside(editor)) {
            text << "open: " << editor->GetFileName().GetFullPath() << (editor->IsEditorModified() ? " (unsaved)" : "")
                 << "\n";
        }
    }
    IEditor* active = clGetManager()->GetActiveEditor();
    if (inside(active)) {
        text << "active: " << active->GetFileName().GetFullPath() << ":" << active->GetCurrentLine() + 1 << "\n";
        const wxString selection = active->GetSelection();
        if (!selection.empty()) {
            text << "selected text:\n" << selection.Left(4000) << "\n";
        }
    }
    return Reply{true, text.empty() ? wxString("No file of the project is open.") : text};
}

bool AgentTools::IsPython(const wxString& program)
{
    static const wxRegEx kPython("^python[0-9.]*$");
    const wxString name = wxFileName(wxString(program).Trim()).GetFullName();
    return kPython.Matches(name) || name.EndsWith(".py");
}

wxString AgentTools::GetPythonHelp()
{
#ifdef __WXMSW__
    return "Start a Python file with: codelite-tools run 'python <file>' (or .venv\\Scripts\\python.exe). Debug one "
           "with: codelite-tools debug <file.py>, after a breakpoint is set.";
#else
    return "Start a Python file with: codelite-tools run 'python3 <file>' (or .venv/bin/python). Debug one with: "
           "codelite-tools debug <file.py>, after a breakpoint is set.";
#endif
}

std::optional<AgentTools::Reply> AgentTools::DoSetupProject(const Request& request)
{
    const auto config = GetFolderConfig();
    if (!config) {
        return Refuse("This works only for a folder that is open as a project. In a CodeLite workspace, the user "
                      "changes it: right click on the project > Settings.");
    }
    if (request.args.size() < 2) {
        return Refuse("Use: codelite-tools setup-project build=\"make\" clean=\"make clean\" program=./app args=\"\" "
                      "folder=<path> (only the parts that you want to change)");
    }
    auto targets = config->GetBuildTargets();
    for (size_t i = 1; i < request.args.size(); ++i) {
        const wxString name = request.args[i].BeforeFirst('=');
        const wxString value = request.args[i].AfterFirst('=');
        if (!request.args[i].Contains("=") || value.Contains("\n")) {
            return Refuse("Not understood: " + request.args[i]);
        }
        if ((name == "build" || name == "clean") && !value.empty() && clXmakeProject::Get().HasBuildCommand()) {
            return Refuse(
                "Not changed: this is an Xmake project, CodeLite builds it without a command. The settings of "
                "the build are in xmake.lua, see: codelite-tools help xmake");
        } else if ((name == "build" || name == "clean") && !value.empty() && clCargoProject::Get().HasBuildCommand()) {
            return Refuse("Not changed: this is a Rust project, CodeLite builds it without a command. The settings of "
                          "the build are in Cargo.toml, see: codelite-tools help rust");
        } else if (name == "build" || name == "clean") {
            targets[name] = value;
        } else if (name == "program" && IsPython(value)) {
            // F5 would start the C++ debugger for Python itself. Without a program, it debugs the open Python file
            return Refuse("Not changed: Python needs no program here. " + GetPythonHelp());
        } else if (name == "program") {
            config->SetExecutable(ToProjectPath(value));
        } else if (name == "args") {
            config->SetArgs(value);
        } else if (name == "folder") {
            config->SetWorkingDirectory(ToProjectPath(value));
        } else if (name == "compiler" || name == "debugger") {
            const wxArrayString possible = name == "compiler" ? BuildSettingsConfigST::Get()->GetAllCompilersNames()
                                                              : DebuggerMgr::Get().GetAvailableDebuggers();
            if (possible.Index(value) == wxNOT_FOUND) {
                return Refuse("Possible for " + name + ": " + wxJoin(possible, ',', 0));
            }
            const wxString before = name == "compiler" ? config->GetCompiler() : config->GetDebugger();
            AgentQuestion question;
            question.title = _("The AI wants to change the project");
            question.text = name == "compiler" ? _("Use another compiler for this project?")
                                               : _("Use another debugger for this project?");
            question.code = before + " > " + value;
            question.yes = _("Change");
            wxString why;
            if (before != value && !Ask(request, question, why)) {
                return Refuse(why);
            }
            name == "compiler" ? config->SetCompiler(value) : config->SetDebugger(value);
        } else {
            return Refuse("Not possible: " + name +
                          ". Possible: build, clean, program, args, folder, compiler, debugger");
        }
    }
    config->SetBuildTargets(targets);
    clFileSystemWorkspace::Get().Save(false);
    return Reply{true,
                 "Saved. If you changed the program, its arguments or the folder, the user is asked before the next "
                 "start with F5."};
}

std::optional<AgentTools::Reply> AgentTools::DoBuildType(const Request& request)
{
    wxString selected;
    const wxArrayString types = GetBuildTypes(selected);
    if (request.args.size() < 2) {
        return Reply{true, "selected: " + selected + ", possible: " + wxJoin(types, ',', 0)};
    }
    if (request.args[1] == "add") {
        static const wxRegEx kName("^[[:alnum:]_-]{1,40}$");
        if (!GetFolderConfig()) {
            return Refuse("In a CodeLite workspace the user does it: codelite-tools show-window build-types");
        }
        if (request.args.size() != 3 || !kName.Matches(request.args[2]) ||
            types.Index(request.args[2]) != wxNOT_FOUND) {
            return Refuse("Use: codelite-tools build-type add <new name>. It is a copy of the selected one, change it "
                          "with setup-project after you selected it.");
        }
        clFileSystemWorkspace::Get().GetSettings().AddConfig(request.args[2], selected);
        clFileSystemWorkspace::Get().Save(false);
        return Reply{true, "Added. Select it: codelite-tools build-type " + request.args[2]};
    }
    int index = wxNOT_FOUND;
    for (size_t i = 0; i < types.size(); ++i) {
        if (types[i].CmpNoCase(request.args[1]) == 0) {
            index = static_cast<int>(i);
        }
    }
    if (index == wxNOT_FOUND) {
        return Refuse("Possible: " + wxJoin(types, ',', 0));
    }
    if (GetFolderConfig()) {
        clFileSystemWorkspace::Get().GetSettings().SetSelectedConfig(types[index]);
        clFileSystemWorkspace::Get().Save(true);
    } else {
        auto matrix = clCxxWorkspaceST::Get()->GetBuildMatrix();
        matrix->SetSelectedConfigurationName(types[index]);
        clCxxWorkspaceST::Get()->SetBuildMatrix(matrix);
    }
    return Reply{true, "selected: " + types[index]};
}

// ---------------------------------------------------------------------------
// Build
// ---------------------------------------------------------------------------

std::optional<AgentTools::Reply> AgentTools::DoBuild(const Request& request)
{
    if (m_buildJob != 0 || clGetManager()->IsBuildInProgress()) {
        return Refuse("A build is already running.");
    }
    if (m_manager->GetProject().unchecked) {
        return Refuse("The user has to look at your changes first.");
    }
    // The debugger's plugin would stop here to ask the user if the debugger may end
    if (GetDebugState().running) {
        return Refuse("The debugger is running. End it first: codelite-tools do stop-debugging");
    }
    const bool clean = request.args.size() > 1 && request.args[1] == "clean";
    // Not a build type: only Rust projects have it, and clippy does not run the program
    const wxString check = request.args.size() == 2 && clCargoProject::Get().HasBuildCommand() &&
                                   (request.args[1] == "tests" || request.args[1] == "clippy")
                               ? request.args[1]
                               : wxString();
    if (check == "tests" && !m_manager->GetProject().run_allowed) {
        return Refuse("Not allowed: tests run the code of the project, and the user did not switch that on for you. Do "
                      "not ask for it again. Tell the user to choose Run > Run All Tests.");
    }
    if (request.args.size() > 1 && !clean && check.empty()) {
        Request type = request;
        const auto reply = DoBuildType(type);
        if (!reply->ok) {
            return reply;
        }
    }
    if (const auto config = GetFolderConfig()) {
        const auto& targets = config->GetBuildTargets();
        const auto command = targets.find(clean ? "clean" : "build");
        if ((command == targets.end() || command->second.empty()) && !clXmakeProject::Get().HasBuildCommand() &&
            !clCargoProject::Get().HasBuildCommand()) {
            const wxString folder = clFileSystemWorkspace::Get().GetDir();
            wxString example = "build=\"...\" clean=\"...\" program=...";
            if (wxFileName::FileExists(folder + "/Makefile")) {
                example = "build=\"make\" clean=\"make clean\" program=<the program that it makes>";
            } else if (wxFileName::FileExists(folder + "/CMakeLists.txt")) {
                example =
                    "build=\"cmake -S . -B build && cmake --build build -j\" clean=\"cmake --build build --target "
                    "clean\" program=<the program that it makes>";
            }
            return Refuse("The project has no command for this yet, also not for the user. You may set it, so do it "
                          "now and then build again: codelite-tools setup-project " +
                          example);
        }
    }
    Job job;
    job.request = request;
    m_buildJob = AddJob(std::move(job));
    m_manager->SetBuildOfAgent(true);
    SendFrameCommand(clean               ? "clean_active_project"
                     : check == "tests"  ? "run_all_tests"
                     : check == "clippy" ? "check_with_clippy"
                                         : "build_active_project");
    return std::nullopt;
}

void AgentTools::OnBuildStarted(clBuildEvent& event)
{
    event.Skip();
    if (m_buildJob != 0) {
        m_jobs[m_buildJob].started = true;
    }
}

void AgentTools::OnBuildNotStarted(clBuildEvent& event)
{
    event.Skip();
    if (m_buildJob != 0) {
        Finish(m_buildJob,
               {false,
                "The build did not start. Xmake or Rust is not set up, a library of the project is not downloaded yet, "
                "or the "
                "user said no. Only the user can do this: ask them to choose Build in CodeLite. See also: "
                "codelite-tools status, codelite-tools help xmake, codelite-tools help rust\n"});
    }
}

void AgentTools::OnBuildEnded(clBuildEvent& event)
{
    event.Skip();
    if (m_buildJob == 0) {
        return;
    }
    // The other listeners see the result first: the output is complete then
    CallAfter([this, errors = event.GetErrorCount(), warnings = event.GetWarningCount()]() {
        const wxString output = GetBuildText();
        const bool ok = errors == 0 && clGetManager()->IsBuildEndedSuccessfully();
        wxString text;
        const bool test_failed = output.Contains("test result: FAILED");
        text << (ok ? "Build finished." : test_failed ? "The build finished, but a test FAILED." : "Build FAILED.");
        // A project folder reports its end without the numbers
        if (errors > 0 || warnings > 0) {
            text << " " << errors << " errors, " << warnings << " warnings.";
        }
        text << "\n";
        // "build tests" of a Rust project: say how many tests passed, also when all of them did
        for (const wxString& line : GetLines(output)) {
            // "Running ..." names the program of the tests, for "debug --program="
            if (line.Contains("test result:") || line.Contains("Running unittests") ||
                line.Contains("Running tests/")) {
                text << line.Left(400) << "\n";
            }
        }
        static const std::array kSigns = {" error:",
                                          " error ",
                                          "undefined reference",
                                          "Error ",
                                          "fatal",
                                          "ERROR",
                                          // Rust: the message, its place, and a test that failed
                                          "error: ",
                                          "error[",
                                          " --> ",
                                          "panicked at",
                                          "... FAILED"};
        int shown = 0;
        if (!ok) {
            for (const wxString& line : GetLines(output)) {
                if (shown < 10 && std::ranges::any_of(kSigns, [&](const char* sign) { return line.Contains(sign); })) {
                    text << line.Left(400) << "\n";
                    ++shown;
                }
            }
            if (shown == 0) {
                text << GetEnd(output, 15);
            }
            text << "All of it: codelite-tools build-log\n";
        }
        Finish(m_buildJob, {ok, text});
    });
}

std::optional<AgentTools::Reply> AgentTools::DoBuildLog(const Request& request)
{
    long count = 60;
    if (request.args.size() > 1) {
        request.args[1].ToLong(&count);
    }
    return Reply{true, GetEnd(GetBuildText(), std::clamp(count, 1L, 1000L))};
}

std::optional<AgentTools::Reply> AgentTools::DoStopBuild(const Request& request)
{
    wxUnusedVar(request);
    if (m_buildJob == 0) {
        return Refuse("You have no build running.");
    }
    SendFrameCommand("stop_active_project_build");
    return Reply{true, "Stopping."};
}

// ---------------------------------------------------------------------------
// Programs
// ---------------------------------------------------------------------------

std::optional<AgentTools::Reply> AgentTools::StartProgram(const Request& request,
                                                          const wxString& command,
                                                          const wxString& folder,
                                                          bool internet,
                                                          const wxArrayString& secrets,
                                                          const wxString& label,
                                                          int minutes,
                                                          const std::map<wxString, std::string>& frozen)
{
    wxString real;
    if (!m_manager->ResolveInside(folder.empty() ? m_manager->GetProject().folders[0] : folder, request.folder, real)) {
        return Refuse("This folder is not one of the permitted folders.");
    }
    Job job;
    job.kind = Job::Kind::kProgram;
    job.request = request;
    job.limit = Now() + minutes * 60 * 1000LL;
    wxString why;
    const auto args = m_manager->PrepareRun(command, real, internet, secrets, label, frozen, job.lock_id, why);
    if (!args) {
        return Refuse(why);
    }
    job.process = ::CreateAsyncProcess(this, *args, IProcessCreateDefault | IProcessStderrEvent, real);
    if (job.process == nullptr) {
        AgentLocks::Get().Stop(job.lock_id);
        return Refuse("The program could not be started.");
    }
    clGetManager()->AppendOutputTabText(kOutputTab_Output, "[" + label + "] " + command + "\n", false);
    AddJob(std::move(job));
    return std::nullopt;
}

void AgentTools::OnProcessOutput(clProcessEvent& event)
{
    for (auto& [number, job] : m_jobs) {
        if (job.process == event.GetProcess() && job.process != nullptr) {
            job.output << event.GetOutput();
            if (job.output.length() > kMaxOutput) {
                job.output = job.output.Right(kMaxOutput / 2);
            }
            clGetManager()->AppendOutputTabText(kOutputTab_Output, m_manager->HideSecrets(event.GetOutput()), false);
        }
    }
}

void AgentTools::OnProcessEnded(clProcessEvent& event)
{
    for (auto& [number, job] : m_jobs) {
        if (job.process != nullptr && job.process == event.GetProcess()) {
            job.output << event.GetOutput();
            job.ended = Now();
            wxDELETE(job.process);
            if (job.code) {
                FinishProgram(number);
            }
            return;
        }
    }
}

void AgentTools::OnLockEnded(clCommandEvent& event)
{
    event.Skip();
    for (auto& [number, job] : m_jobs) {
        if (job.kind == Job::Kind::kProgram && !job.done && job.lock_id == event.GetString()) {
            job.code = event.GetInt();
            if (job.ended != 0) {
                FinishProgram(number);
            }
            return;
        }
    }
}

void AgentTools::FinishProgram(int number)
{
    const Job& job = m_jobs[number];
    const int code = job.code.value_or(-1);
    wxString text;
    if (code == 0) {
        text << "Finished.\n";
    } else {
        text << "Ended with exit code " << code << ".\n";
    }
    text << GetEnd(job.output, job.lines);
    if (!job.is_read) {
        m_runOutput = job.output;
    }
    Finish(number, {code == 0, text});
}

std::optional<AgentTools::Reply> AgentTools::DoRun(const Request& request)
{
    const AgentProject& project = m_manager->GetProject();
    if (!project.run_allowed) {
        return Refuse("Not allowed: the user did not switch on that you may run this project. Do not ask for it again. "
                      "Tell the user how to run it: codelite-tools help run-debug");
    }
    wxArrayString words = request.args;
    words.RemoveAt(0);
    wxString command = ToShellCommand(words);
    wxString folder;
    if (command.empty()) {
        if (const auto config = GetFolderConfig()) {
            wxString program;
            wxString args;
            clFileSystemWorkspace::Get().GetExecutable(program, args, folder);
            command = program.empty() ? wxString() : clProcessLock::Quote(program) + " " + args;
        } else {
            command = AgentManager::GetProjectProgram(folder);
        }
    }
    if (command.empty() && clCargoProject::Get().HasProgram()) {
        return Refuse("There is no program yet. Build it first: codelite-tools build. A Rust project that has only a "
                      "library has no program, use its tests: codelite-tools build tests");
    }
    if (command.empty()) {
        return Refuse("The project has no program yet. Set it: codelite-tools setup-project program=<path>. For "
#ifdef __WXMSW__
                      "Python: codelite-tools run 'python <file>'");
#else
                      "Python: codelite-tools run 'python3 <file>'");
#endif
    }
    return StartProgram(
        request, command, folder, project.run_internet, project.run_secrets, _("Program of the AI"), 10);
}

std::optional<AgentTools::Reply> AgentTools::DoDisassembly(const Request& request)
{
    long first = 1;
    if (request.args.size() < 2 || request.args.size() > 3 ||
        (request.args.size() == 3 && (!request.args[2].ToLong(&first) || first < 1 || first > 1000000))) {
        return Refuse("Use: codelite-tools disassembly '<function>' [first line]. One function, for example main, "
                      "'sales::Book::total' or in Rust mycrate::main. See also: codelite-tools call-stack");
    }
    wxString program;
    wxString folder;
    if (const auto config = GetFolderConfig()) {
        wxString args;
        clFileSystemWorkspace::Get().GetExecutable(program, args, folder);
        if (!program.empty() && wxFileName(program).IsRelative()) {
            wxFileName full(program);
            full.MakeAbsolute(folder.empty() ? clFileSystemWorkspace::Get().GetDir() : folder);
            program = full.GetFullPath();
        }
    } else {
        program = AgentManager::GetProjectProgram(folder, false);
    }
    if (program.empty()) {
        return Refuse("The project has no program yet. Build it first: codelite-tools build. Or set it: "
                      "codelite-tools setup-project program=<path>");
    }
#ifdef __WXMSW__
    return Refuse("Disassembly is not possible on Windows yet.");
#endif
    // In the lock, without internet and secrets. The program itself is only read, so "run" is not needed
    wxString command = "bash " + clProcessLock::Quote(GetAgentResources() + "/disassembly.sh") + " " +
                       clProcessLock::Quote(request.args[1]) + " " + wxString::Format("%ld", first) + " " +
                       clProcessLock::Quote(program);
    // The function can be in another target of an Xmake project, for example in its tests
    for (const wxString& other : clXmakeProject::Get().GetPrograms()) {
        if (other != program) {
            command << " " << clProcessLock::Quote(other);
        }
    }
    auto reply = StartProgram(request, command, folder, false, {}, _("Assembly for the AI"), 2);
    if (!reply) {
        Job& job = m_jobs[m_jobCount];
        job.is_read = true;
        job.lines = 320;
    }
    return reply;
}

std::optional<AgentTools::Reply> AgentTools::DoStopRun(const Request& request)
{
    wxUnusedVar(request);
    int count = 0;
    for (auto& [number, job] : m_jobs) {
        if (!job.done && job.kind == Job::Kind::kProgram) {
            AgentLocks::Get().Stop(job.lock_id);
            ++count;
        }
    }
    return Reply{count > 0, count > 0 ? "Stopped." : "You have no program running."};
}

std::optional<AgentTools::Reply> AgentTools::DoProgramOutput(const Request& request)
{
    long count = 50;
    if (request.args.size() > 1) {
        request.args[1].ToLong(&count);
    }
    clDebugEvent debugger(wxEVT_DBG_INSPECT);
    debugger.SetString("output");
    if (GetDebugState().running && EventNotifier::Get()->ProcessEvent(debugger) && debugger.IsAnswer()) {
        return Reply{true, GetEnd(debugger.GetString(), std::clamp(count, 1L, 300L))};
    }
    // A program that the AI started and that still runs has its output in its job, not yet in m_runOutput
    for (const auto& [number, job] : m_jobs | std::views::reverse) {
        if (!job.done && job.kind == Job::Kind::kProgram) {
            wxString text = GetEnd(job.output, std::clamp(count, 1L, 300L));
            text << "\n(This program is still running. Stop it with: codelite-tools stop-run)";
            return Reply{true, text};
        }
    }
    if (m_runOutput.empty()) {
        return Reply{true, "There is no output of a program yet. While the user debugs, it is in the Debug tab."};
    }
    return Reply{true, GetEnd(m_runOutput, std::clamp(count, 1L, 300L))};
}

void AgentTools::OnIsProgramRunning(clExecuteEvent& event)
{
    // Only for the Stop command: the Run commands of the user stay usable while the AI's program runs
    const bool running = std::ranges::any_of(
        m_jobs, [](const auto& entry) { return !entry.second.done && entry.second.kind == Job::Kind::kProgram; });
    if (event.GetString() == "stop" && running) {
        event.SetAnswer(true);
        return;
    }
    event.Skip();
}

void AgentTools::OnStopProgram(clExecuteEvent& event)
{
    event.Skip(); // Stop ends the user's own program too
    for (auto& [number, job] : m_jobs) {
        if (!job.done && job.kind == Job::Kind::kProgram) {
            job.output << "\n(stopped by the user)\n";
            clGetManager()->AppendOutputTabText(kOutputTab_Output, "\n(stopped by you)\n", false);
            AgentLocks::Get().Stop(job.lock_id);
        }
    }
}

void AgentTools::OnRunOutput(clCommandEvent& event)
{
    event.Skip();
    if (m_manager->IsOn()) {
        m_runOutput = event.GetString();
    }
}

std::optional<AgentTools::Reply> AgentTools::DoDownload(const Request& request)
{
    wxArrayString words;
    wxString reason;
    for (size_t i = 1; i < request.args.size(); ++i) {
        if (words.empty() && request.args[i].StartsWith("--why=")) {
            reason = request.args[i].Mid(6);
        } else {
            words.Add(request.args[i]);
        }
    }
    wxString command = ToShellCommand(words);
    command.Trim().Trim(false);
    if (command.empty() || command.length() > 4000) {
        return Refuse("Use: codelite-tools download --why=\"<reason>\" '<command>'");
    }

    wxString shown = command;
    std::map<wxString, std::string> frozen;
    // A script of the project is a text of the AI: the user must see it
    for (wxString word : ::wxStringTokenize(command, " \t\n;|&()<>'\"=", wxTOKEN_STRTOK)) {
        if (word == "sudo" || word == "pkexec" || word == "doas") {
            // Only to spare the user a useless question: the lock refuses it anyway
            return Refuse("This never works here: administrator rights belong to the user. Give the user the exact "
                          "command for their own terminal and say what it is for.");
        }
        wxString real;
        if (word.length() > 1 && m_manager->ResolveInside(word, request.folder, real) && wxFileName::FileExists(real)) {
            std::string bytes = ReadBytes(real, kMaxScript + 1);
            const wxString content = wxString::FromUTF8(bytes);
            const bool is_script = wxFileName::IsFileExecutable(real) || content.StartsWith("#!") ||
                                   real.EndsWith(".sh") || real.EndsWith(".py") || real.EndsWith(".js");
            if (is_script && (bytes.size() > kMaxScript || (content.empty() && !bytes.empty()))) {
                return Refuse("The user cannot read " + real + ": it is too long, or a program. Use a short script.");
            }
            if (is_script && frozen.insert({real, std::move(bytes)}).second) {
                shown << "\n\n--- " << _("It uses this file of the project: ") << real << " ---\n" << content;
            }
        }
    }
    AgentQuestion question;
    question.title = _("The AI wants to download something");
    question.text = _("Run this command with internet? It can change files in the project and send them out. It does "
                      "not get your secrets.");
    question.reason = reason.Left(300);
    question.code = shown;
    question.yes = _("Allow Once");
    wxString why;
    if (!Ask(request, question, why)) {
        return Refuse(why);
    }
    return StartProgram(request, command, request.folder, true, {}, _("Download"), 30, frozen);
}

// ---------------------------------------------------------------------------
// Settings and commands
// ---------------------------------------------------------------------------

std::optional<AgentTools::Reply> AgentTools::DoSet(const Request& request)
{
    auto* access = clSettingsAccess::Get();
    if (access == nullptr || request.args.size() < 2) {
        return Refuse("Use: codelite-tools set <option>=<value> ... or: codelite-tools set <option>");
    }
    std::vector<clSettingsAccess::Change> changes;
    wxString text;
    wxString to_ask;
    wxArrayString args = request.args;
    if (args.size() == 3 && !args[1].Contains("=")) {
        args[1] << "=" << args[2]; // set <option> <value>
        args.RemoveAt(2);
    }
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string name = args[i].BeforeFirst('=').ToStdString(wxConvUTF8);
        if (!m_settings.contains(name)) {
            return Refuse("There is no option \"" + wxString::FromUTF8(name) +
                          "\". Search for it: codelite-tools find <word>");
        }
        bool asks = false;
        const wxString full_name = GetSettingName(GetText(m_settings[name]), asks);
        if (args[i].Contains("=")) {
            wxString value = args[i].AfterFirst('=');
            for (const clSettingInfo& setting : access->List()) {
                if (setting.name == full_name && setting.choices.Index(value + "%") != wxNOT_FOUND) {
                    value << "%"; // "zoom=110"
                }
            }
            changes.push_back({full_name, value, {}});
            if (asks) {
                to_ask << (to_ask.empty() ? "" : "\n") << full_name << " = " << value;
            }
            continue;
        }
        for (const clSettingInfo& setting : access->List()) {
            if (setting.name == full_name) {
                text << args[i] << " = " << setting.value;
                if (!setting.choices.empty()) {
                    text << " (possible: " << wxJoin(setting.choices, '|', 0) << ")";
                } else if (setting.is_number) {
                    text << " (" << setting.min << " to " << setting.max << ")";
                }
                text << "\n";
            }
        }
    }
    bool ok = true;
    if (!to_ask.empty()) {
        AgentQuestion question;
        question.title = _("The AI wants to change a setting");
        question.text = _("Change this setting?");
        question.code = to_ask;
        question.yes = _("Change");
        wxString why;
        if (!Ask(request, question, why)) {
            return Refuse(why + " Nothing is changed.");
        }
    }
    if (!changes.empty()) {
        access->Apply(changes);
        for (const auto& change : changes) {
            ok = ok && change.error.empty();
            text << change.name << ": " << (change.error.empty() ? "now " + change.value : change.error) << "\n";
        }
    }
    return Reply{ok, text.empty() ? wxString("This option is not available here.") : text};
}

std::optional<AgentTools::Reply> AgentTools::DoCommand(const Request& request)
{
    const std::string name =
        request.args.size() == 2 || request.args.size() == 3 ? request.args[1].ToStdString(wxConvUTF8) : std::string();
    const wxString wanted = request.args.size() == 3 ? request.args[2] : wxString();
    if (!wanted.empty() && wanted != "on" && wanted != "off" && wanted != "?") {
        return Refuse("Use: codelite-tools do <command> [on|off|?]");
    }
    if (!m_commands.contains(name)) {
        wxString similar;
        for (const auto& [command, _id] : m_commands.items()) {
            if (!name.empty() && command.find(name) != std::string::npos) {
                similar << (similar.empty() ? " Similar: " : ", ") << command;
            }
        }
        return Refuse("There is no such command." + similar + " Search: codelite-tools find <word>");
    }
    const wxString id = GetText(m_commands[name]);
    if (id.StartsWith("dbg_") || id.EndsWith("_debugger")) {
        const DebugState state = GetDebugState();
        if (!state.running) {
            return Refuse("The user has not started the debugger. Explain how: codelite-tools help run-debug");
        }
        const bool pauses = id == "pause_debugger";
        if (id != "stop_debugger" && state.stopped == pauses) {
            return Refuse(pauses ? "The program is already stopped."
                                 : "The program is running. Wait until it stops, or: codelite-tools do pause");
        }
        // At once: a moment later the debugger can be gone, and "continue" would start it again
        wxCommandEvent event(wxEVT_MENU, wxXmlResource::GetXRCID(id));
        event.SetEventObject(EventNotifier::Get()->TopFrame());
        EventNotifier::Get()->TopFrame()->GetEventHandler()->ProcessEvent(event);
        if (id == "stop_debugger") {
            return Reply{true, "Done."};
        }
        return WaitForStop(request, state.stops, 15 * 1000);
    }
    const int command = wxXmlResource::GetXRCID(id);
    const auto before = clCommandRunner::GetState(command).checked;
    if (!wanted.empty()) {
        if (!before) {
            return Refuse("This command has no on and off. Use: codelite-tools do " + request.args[1]);
        }
        if (wanted == "?" || *before == (wanted == "on")) {
            return Reply{true, *before ? "It is on." : "It is off."};
        }
    }
    if (!clCommandRunner::Run(command)) {
        return Refuse("This command is not available now.");
    }
    return Reply{true, before ? (*before ? "Done. It was on." : "Done. It was off.") : "Done."};
}

std::optional<AgentTools::Reply> AgentTools::DoFind(const Request& request)
{
    const wxArrayString words = ::wxStringTokenize(OneSpelling(JoinFrom(request.args, 1)), " \"'", wxTOKEN_STRTOK);
    if (words.empty()) {
        return Refuse("Use: codelite-tools find <word>");
    }
    const auto matches = [&words](const wxString& text) {
        const wxString all = OneSpelling(text);
        return std::ranges::all_of(words, [&all](const wxString& word) { return all.Contains(word); });
    };
    wxString text;
    int count = 0;
    std::map<wxString, clSettingInfo> settings;
    if (auto* access = clSettingsAccess::Get()) {
        for (const clSettingInfo& setting : access->List()) {
            settings[setting.name] = setting;
        }
    }
    for (const auto& [name, full_name] : m_settings.items()) {
        bool asks = false;
        const auto setting = settings.find(GetSettingName(GetText(full_name), asks));
        if (setting == settings.end() ||
            !matches(name + " " + GetText(full_name) + " " + setting->second.description + " " +
                     setting->second.keywords) ||
            ++count > 15) {
            continue;
        }
        text << "set " << name << " = " << setting->second.value;
        if (!setting->second.choices.empty() && setting->second.choices.size() < 8) {
            text << " (" << wxJoin(setting->second.choices, '|', 0) << ")";
        } else if (!setting->second.choices.empty()) {
            text << " (all values: codelite-tools set " << name << ")";
        }
        text << "  " << GetText(full_name) << (asks ? " (asks)" : "") << "\n";
    }
    for (const auto& [name, id] : m_commands.items()) {
        if (matches(name) && ++count <= 25) {
            text << "do " << name << "\n";
        }
    }
    for (const auto& [name, id] : GetWindows()) {
        if (matches(name) && ++count <= 28) {
            text << "show-window " << name << "\n";
        }
    }
    text << FindInDocs(matches);
    for (const wxString& line : GetLines(ReadText(GetAgentResources() + "/actions.md"))) {
        if (line.StartsWith("- `") && matches(line) && ++count <= 35) {
            text << line << "\n";
        }
    }
    return Reply{
        true, text.empty() ? wxString("Nothing found. Try one other word, or grep in " + GetReferencePath()) : text};
}

// ---------------------------------------------------------------------------
// Code
// ---------------------------------------------------------------------------

void AgentTools::OnDiagnostics(wxCommandEvent& event)
{
    event.Skip();
    auto* diagnostics = dynamic_cast<LSPEvent*>(&event);
    if (diagnostics == nullptr || !m_manager->IsOn()) {
        return;
    }
    const wxString path = diagnostics->GetLocation().GetPath();
    if (event.GetEventType() == wxEVT_LSP_SET_DIAGNOSTICS) {
        m_problems.SetLive(path, diagnostics->GetDiagnostics());
    } else {
        m_problems.ClearLive(path);
    }
}

std::optional<AgentTools::Reply> AgentTools::DoProblems(const Request& request)
{
    wxString file;
    if (request.args.size() > 1 && !m_manager->ResolveInside(request.args[1], request.folder, file)) {
        return Refuse("There is no such file in the permitted folders.");
    }
    wxString text;
    int count = 0;
    for (const Problem& problem : m_problems.GetProblems()) {
        if ((!file.empty() && problem.path != file) || problem.kind == Problem::Kind::HINT || ++count > 40) {
            continue;
        }
        text << problem.path << ":" << problem.GetLine() + 1 << ": "
             << (problem.kind == Problem::Kind::ERROR_KIND ? "error: " : "warning: ") << problem.message << "\n";
    }
    if (count > 40) {
        text << "(" << count - 40 << " more)\n";
    }
    return Reply{true,
                 text.empty() ? wxString("No problems are known. CodeLite checks only open files, and a build checks "
                                         "everything.")
                              : text};
}

std::optional<AgentTools::Reply> AgentTools::DoShow(const Request& request)
{
    wxString place = request.args.size() > 1 ? request.args[1] : wxString();
    long line = 1;
    if (place.Contains(":") && place.AfterLast(':').ToLong(&line)) {
        place = place.BeforeLast(':');
    }
    wxString real;
    if (!m_manager->ResolveInside(place, request.folder, real) || !wxFileName::FileExists(real)) {
        return Refuse("There is no such file in the permitted folders.");
    }
    if (clGetManager()->OpenFile(real, wxEmptyString, std::max(line, 1L) - 1) == nullptr) {
        return Refuse("The file could not be opened.");
    }
    return Reply{true, "The user sees it now."};
}

clDebuggerBreakpoint::Vec_t AgentTools::GetUserBreakpoints()
{
    clDebuggerBreakpoint::Vec_t breakpoints;
    clGetManager()->GetAllBreakpoints(breakpoints);
    // While a debug adapter runs, its plugin has them
    clDebugEvent event(wxEVT_DBG_UI_GET_ALL_BREAKPOINTS);
    if (EventNotifier::Get()->ProcessEvent(event)) {
        breakpoints.insert(breakpoints.end(), event.GetBreakpoints().begin(), event.GetBreakpoints().end());
    }
    return breakpoints;
}

std::optional<AgentTools::Reply> AgentTools::DoBreakpoint(const Request& request)
{
    // Only the place. A condition is a text for the debugger, and that can start programs
    const wxString wanted = request.args.size() == 3 ? request.args[2] : wxString("on");
    const auto reply = DoShow(request);
    long line = 0;
    if (!reply->ok || request.args.size() < 2 || request.args.size() > 3 || (wanted != "on" && wanted != "off") ||
        !request.args[1].AfterLast(':').ToLong(&line)) {
        return reply->ok ? Refuse("Use: codelite-tools breakpoint <file>:<line> [on|off]") : reply;
    }
    auto* editor = clGetManager()->GetActiveEditor();
    if (editor == nullptr || line < 1 || line > editor->GetCtrl()->GetLineCount()) {
        return Refuse("The file has no such line.");
    }
    const clDebuggerBreakpoint::Vec_t breakpoints = GetUserBreakpoints();
    const wxString file = editor->GetFileName().GetFullPath();
    const bool is_on = std::ranges::any_of(breakpoints, [&file, line](const clDebuggerBreakpoint& breakpoint) {
        return breakpoint.lineno == line && breakpoint.file == file;
    });
    if (is_on == (wanted == "on")) {
        return Reply{true, is_on ? "There is already a breakpoint on this line." : "There is none on this line."};
    }
    // At once: a file that was just opened moves to its line a moment later
    editor->CenterLine(line - 1);
    SendFrameCommand("insert_breakpoint");
    return Reply{true, is_on ? "Removed." : "Added."};
}

std::optional<AgentTools::Reply> AgentTools::DoFormat(const Request& request)
{
    wxString real;
    if (request.args.size() < 2 || !m_manager->ResolveInside(request.args[1], request.folder, real) ||
        !wxFileName::FileExists(real)) {
        return Refuse("There is no such file in the permitted folders.");
    }
    if (const IEditor* editor = clGetManager()->FindEditor(real); editor != nullptr && editor->IsEditorModified()) {
        return Refuse("The user has unsaved changes in this file.");
    }
    clSourceFormatEvent event(wxEVT_FORMAT_FILE);
    event.SetFileName(real);
    EventNotifier::Get()->ProcessEvent(event);
    return Reply{true, "Formatted with the settings of the user (if there is a formatter for this kind of file)."};
}

// ---------------------------------------------------------------------------
// The user
// ---------------------------------------------------------------------------

std::optional<AgentTools::Reply> AgentTools::DoWarn(const Request& request)
{
    const wxString text =
        wxString::FromUTF8(AgentRules::MakeVisible(JoinFrom(request.args, 1).Left(300).ToStdString(wxConvUTF8), false));
    AgentProject project = m_manager->GetProject();
    if (text.empty()) {
        return Refuse("Use: codelite-tools warn \"<one sentence>\"");
    }
    if (project.warnings.size() >= kMaxWarnings) {
        return Refuse("There are too many warnings already. Write it in the chat.");
    }
    if (std::ranges::find(project.warnings, text) == project.warnings.end()) {
        project.warnings.push_back(text);
        m_manager->SetProject(project);
    }
    m_manager->Log("warning", text);
    return Reply{true, "The user sees it now, and again before the program starts."};
}

std::optional<AgentTools::Reply> AgentTools::DoOpenLink(const Request& request)
{
    const wxString shown = request.args.size() == 2 ? request.args[1] : wxString();
    wxString address = shown;
    const auto* lock = AgentLocks::Get().Find(request.lock_id);
    for (const auto& agent : AgentDescription::GetAll()) {
        if (lock != nullptr && lock->label == agent.name) {
            address = wxString::FromUTF8(AgentLinks::FixLoginAddress(
                address.ToStdString(wxConvUTF8), agent.manual_redirect.ToStdString(wxConvUTF8)));
        }
    }
    AgentQuestion question;
    if (!MakeLinkQuestion(address, question)) {
        return Refuse("Use: codelite-tools open-link <address>. Only http and https are possible.");
    }
    if (WasAgentLinkAsked(address) || WasAgentLinkAsked(shown)) {
        return Reply{true, "The user was already asked about this page."};
    }
    question.text.Prepend(_("The AI wants to open a page in your browser.") + " ");
    wxString why;
    if (!Ask(request, question, why)) {
        return Refuse(why);
    }
    OpenBrowser(address);
    return Reply{true, "The page is open in the browser of the user. You cannot see it."};
}

std::optional<AgentTools::Reply> AgentTools::DoHelp(const Request& request)
{
    const wxString folder = GetAgentResources() + "/help";
    wxArrayString files;
    wxDir::GetAllFiles(folder, &files, "*.md", wxDIR_FILES);
    wxArrayString topics;
    for (const wxString& file : files) {
        topics.Add(wxFileName(file).GetName());
    }
    topics.Sort();
    // Only a name from the list, so it cannot be a path
    if (request.args.size() > 1 && topics.Index(request.args[1]) != wxNOT_FOUND) {
        return Reply{true, ReadText(folder + "/" + request.args[1] + ".md")};
    }
    return Reply{request.args.size() < 2, "Topics: " + wxJoin(topics, ' ', 0)};
}

std::optional<AgentTools::Reply> AgentTools::DoShowWindow(const Request& request)
{
    const wxString topic = request.args.size() > 1 ? request.args[1] : wxString();
    const auto& windows = GetWindows();
    const auto window = windows.find(topic);
    if (window == windows.end()) {
        wxString names;
        for (const auto& [name, id] : windows) {
            names << " " << name;
        }
        return Refuse("Possible:" + names);
    }
    if (topic == "project-settings" && clFileSystemWorkspace::Get().IsOpen()) {
        return Refuse("This project is a folder. You can change most of it with: codelite-tools setup-project. For the "
                      "rest, the user clicks the gear above the list of the files.");
    }
    wxString why;
    if (!MayOpenWindow(why)) {
        return Refuse(why);
    }
    if (!window->second.empty()) {
        // Later: many of these windows wait for the user, and the agent has to get its answer before
        CallAfter([this, id = window->second]() {
            m_asking = true;
            clCommandRunner::Run(wxXmlResource::GetXRCID(id));
            m_asking = false;
        });
    } else {
        CallAfter([this, topic]() {
            m_asking = true;
            if (topic == "changes") {
                ShowAgentChanges(false);
            } else {
                ShowAgentProject(false);
            }
            m_asking = false;
        });
    }
    return Reply{true, "The window is open. Nothing is changed in it: the user decides."};
}

std::optional<AgentTools::Reply> AgentTools::DoRequestFolder(const Request& request)
{
    Request show = request;
    show.args.clear();
    show.args.Add("show-window");
    show.args.Add("permitted-folders");
    const wxString reason =
        wxString::FromUTF8(AgentRules::MakeVisible(JoinFrom(request.args, 1).Left(300).ToStdString(wxConvUTF8), false));
    const auto reply = DoShowWindow(show);
    if (reply->ok) {
        clGetManager()->SetStatusMessage(_("The AI says: ") + reason, 30);
        return Reply{true,
                     "The window for the folders is open. The user decides. A new folder is there after the user "
                     "pressed Restart in this tab: your lock cannot change while you run."};
    }
    return reply;
}
