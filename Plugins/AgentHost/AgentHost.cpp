#include "AgentHost.hpp"

#include "../../AgentGuard/Rules.hpp"
#include "AgentActivity.hpp"
#include "AgentDialogs.hpp"
#include "AgentHostSettgingsDlg.hpp"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "Keyboard/clKeyboardManager.h"
#include "LaunchAIAgentDlg.hpp"
#include "Platform/Platform.hpp"
#include "clSideBarCtrl.hpp"
#include "clStatusBar.h"
#include "cl_config.h"
#include "globals.h"

#include <algorithm>
#include <vector>
#include <wx/dirdlg.h>
#include <wx/xrc/xmlres.h>

namespace
{
// The resource ID of the "Launch an AI Agent..." menu item: the tooltip of the side bar button shows its shortcut
const char* kLaunchAgentAction = "launch_agent";
const char* kUseAI = "agent_use_ai";
const char* kUseAIInProject = "agent_use_ai_in_project";
const char* kForceStop = "agent_stop_ai";
const wxString kAgentWorkingDirectory = "WorkingDirectory";
const wxString kAgentHostLastAgent = "LastAgentName";
const wxString kCategoryAgentHost = "AgentHost";

bool IsInstalled(const AgentDescription& agent) { return !agent.FindProgram().empty(); }
} // namespace

// Define the plugin entry point
CL_PLUGIN_API IPlugin* CreatePlugin(IManager* manager) { return new AgentHost(manager); }

CL_PLUGIN_API PluginInfo* GetPluginInfo()
{
    static PluginInfo info;
    info.SetAuthor(wxT("Eran Ifrah"));
    info.SetName(wxT("AgentHost"));
    info.SetDescription(_("Integrate AI coding agents into CodeLite."));
    info.SetVersion(wxT("v2.0"));
    return &info;
}

CL_PLUGIN_API int GetPluginInterfaceVersion() { return PLUGIN_INTERFACE_VERSION; }

AgentHost::AgentHost(IManager* manager)
    : IPlugin(manager)
    , m_manager(std::make_unique<AgentManager>())
    , m_tools(std::make_unique<AgentTools>(m_manager.get()))
{
    m_showAgentsDialog = std::make_shared<std::function<void()>>([this]() { CallAfter(&AgentHost::ShowAgentsDialog); });
    ShowSideBarButton();
    EventNotifier::Get()->Bind(wxEVT_KEYBOARD_SHORTCUTS_UPDATED, &AgentHost::OnShortcutsUpdated, this);
    EventNotifier::Get()->Bind(wxEVT_AGENT_ACTIVITY, &AgentHost::OnActivity, this);
    EventNotifier::Get()->Bind(wxEVT_AGENT_PROJECT_CHANGED, &AgentHost::OnProjectChanged, this);
}

AgentHost::~AgentHost()
{
    for (const int id : m_menuIds) {
        wxTheApp->Unbind(wxEVT_UPDATE_UI, &AgentHost::OnMenuUI, this, id);
    }
    EventNotifier::Get()->Unbind(wxEVT_KEYBOARD_SHORTCUTS_UPDATED, &AgentHost::OnShortcutsUpdated, this);
    EventNotifier::Get()->Unbind(wxEVT_AGENT_ACTIVITY, &AgentHost::OnActivity, this);
    EventNotifier::Get()->Unbind(wxEVT_AGENT_PROJECT_CHANGED, &AgentHost::OnProjectChanged, this);
}

void AgentHost::CreateToolBar(clToolBarGeneric* toolbar) { wxUnusedVar(toolbar); }

void AgentHost::CreatePluginMenu(wxMenu* pluginsMenu)
{
    wxUnusedVar(pluginsMenu);
    wxMenu* menu = new wxMenu();
    const auto add = [&](const wxString& id,
                         const wxString& label,
                         const wxString& shortcut,
                         const wxString& help,
                         wxItemKind kind = wxITEM_NORMAL) {
        const int number = wxXmlResource::GetXRCID(id);
        menu->Append(number, shortcut.empty() ? label : label + "\t" + shortcut, help, kind);
        clKeyboardManager::Get()->AddAccelerator(id, _("AI"), label, shortcut);
        wxTheApp->Bind(wxEVT_UPDATE_UI, &AgentHost::OnMenuUI, this, number);
        m_menuIds.push_back(number);
    };

    add(kUseAI, _("Use AI"), wxEmptyString, _("Switch everything about AI on or off"), wxITEM_CHECK);
    menu->Bind(wxEVT_MENU, &AgentHost::OnUseAI, this, XRCID(kUseAI));
    add(kUseAIInProject,
        _("Use AI in This Project"),
        wxEmptyString,
        _("Switch AI on or off for the open project"),
        wxITEM_CHECK);
    menu->Bind(wxEVT_MENU, &AgentHost::OnUseAIInProject, this, XRCID(kUseAIInProject));
    menu->AppendSeparator();

    add(kLaunchAgentAction,
        _("Launch an AI Agent..."),
        "Ctrl-Shift-C",
        _("Select the agent to launch for the current workspace"));
    menu->Bind(wxEVT_MENU, &AgentHost::OnLaunchAgent, this, XRCID(kLaunchAgentAction));
    menu->AppendSeparator();
    for (const AgentDescription& agent : AgentDescription::GetAll()) {
        wxString id = "launch_" + agent.id;
        id.Replace("-", "_");
        add(id, wxString::Format(_("Launch %s"), agent.name), wxEmptyString, wxEmptyString);
        menu->Bind(
            wxEVT_MENU, [this, &agent](wxCommandEvent&) { ShowAgentTerminal(agent); }, wxXmlResource::GetXRCID(id));
    }
    menu->AppendSeparator();
    add(kForceStop, _("Force Stop"), "Ctrl-Alt-Shift-X", _("End all AI agents and everything that they started"));
    menu->Bind(wxEVT_MENU, &AgentHost::OnStopAI, this, XRCID(kForceStop));
    wxTheApp->Bind(wxEVT_CHAR_HOOK, &AgentHost::OnStopKey, this);
    add("agent_show_changes", _("Show Changes..."), wxEmptyString, _("What changed since a safe point, and undo it"));
    menu->Bind(wxEVT_MENU, &AgentHost::OnShowChanges, this, XRCID("agent_show_changes"));
    add("agent_project_settings",
        _("Project AI Settings..."),
        wxEmptyString,
        _("What the AI may do in this project: folders, run, secrets"));
    menu->Bind(wxEVT_MENU, &AgentHost::OnProjectSettings, this, XRCID("agent_project_settings"));
    menu->AppendSeparator();
    add("agent_host_settings", _("AI Settings..."), wxEmptyString, _("The agents and their keys"));
    menu->Bind(wxEVT_MENU, &AgentHost::OnSettings, this, XRCID("agent_host_settings"));

    wxMenuBar* bar = clGetManager()->GetMenuBar();
    size_t where = 0;
    while (where < bar->GetMenuCount() && bar->GetMenu(where)->FindItem(XRCID("run_setup_wizard")) == nullptr) {
        ++where;
    }
    bar->Insert(where, menu, _("&AI"));

    // The button was created before the shortcut was known
    if (auto sidebar = m_mgr->GetLeftSideBarCtrl()) {
        sidebar->UpdateActionButtonTooltip(kLaunchAgentAction);
    }
}

void AgentHost::UnPlug()
{
    wxTheApp->Unbind(wxEVT_CHAR_HOOK, &AgentHost::OnStopKey, this);
    m_tools.reset();
    m_manager.reset();
}

bool AgentHost::OpenProject()
{
    if (clWorkspaceManager::Get().IsWorkspaceOpened()) {
        return true;
    }
    auto* frame = EventNotifier::Get()->TopFrame();
    if (::wxMessageBox(_("An AI agent works in one project folder. Choose the folder of your project now?\n\nCodeLite "
                         "adds a small workspace file to it, if it has none."),
                       "CodeLite",
                       wxICON_QUESTION | wxYES_NO,
                       frame) != wxYES) {
        return false;
    }
    wxDirDialog dialog(frame, _("Choose the folder of your project"), wxGetHomeDir(), wxDD_DIR_MUST_EXIST);
    if (dialog.ShowModal() != wxID_OK) {
        return false;
    }
    // Before a workspace file is written there
    std::string why;
    if (!AgentRules::CheckFolder(dialog.GetPath().ToStdString(wxConvUTF8),
                                 wxGetHomeDir().ToStdString(wxConvUTF8),
                                 AgentRules::Share::kWritable,
                                 why)) {
        ::wxMessageBox(
            dialog.GetPath() + "\n\n" + wxString::FromUTF8(why) + ".", "CodeLite", wxICON_WARNING | wxOK, frame);
        return false;
    }
    clFileSystemWorkspace::Get().New(dialog.GetPath());
    return clWorkspaceManager::Get().IsWorkspaceOpened();
}

void AgentHost::ShowAgentsDialog()
{
    if (!m_manager->IsAiOn() || !OpenProject()) {
        return;
    }
    wxString why;
    if (!m_manager->CanUse(why)) {
        wxMessageBox(why, "CodeLite", wxICON_WARNING | wxOK, EventNotifier::Get()->TopFrame());
        return;
    }
    auto* workspace = clWorkspaceManager::Get().GetWorkspace();
    const auto& agents = AgentDescription::GetAll();

    // Suggest the agent that the user launched last (if it is installed and not running). If there is none, suggest the
    // first agent that is installed and not running.
    const wxString last = workspace->GetConfigValue(kAgentHostLastAgent, kCategoryAgentHost, wxString());
    int suggested{wxNOT_FOUND};
    wxArrayString choices;
    for (size_t i = 0; i < agents.size(); ++i) {
        wxString label = agents[i].name;
        if (FindPage(agents[i]) != nullptr) {
            label << " (" << _("running") << ")";
        } else if (!IsInstalled(agents[i])) {
            label << " (" << _("not found") << ")";
        } else if (suggested == wxNOT_FOUND || last == agents[i].id) {
            suggested = static_cast<int>(i);
        }
        choices.Add(label);
    }

    const wxString workingDirectory =
        workspace->GetConfigValue(kAgentWorkingDirectory, kCategoryAgentHost, workspace->GetDir());
    LaunchAIAgentDlg dlg(EventNotifier::Get()->TopFrame(), choices, suggested, workingDirectory);
    if (dlg.ShowModal() != wxID_OK || dlg.GetAgent() == wxNOT_FOUND) {
        return;
    }
    const AgentDescription& agent = agents[dlg.GetAgent()];

    // Store the workspace settings.
    workspace->SetConfigValue(kAgentWorkingDirectory, kCategoryAgentHost, dlg.GetWorkingDirectory());
    workspace->SetConfigValue(kAgentHostLastAgent, kCategoryAgentHost, agent.id);
    auto result = workspace->SaveConfig();
    if (!result.ok()) {
        clWARNING() << "Failed to save workspace config file." << result.message() << endl;
    }
    ShowAgentTerminal(agent, dlg.GetWorkingDirectory());
}

void AgentHost::ShowAgentTerminal(const AgentDescription& agent, const wxString& workingDirectory)
{
    const auto warn = [](const wxString& text) {
        wxMessageBox(text, "CodeLite", wxICON_WARNING | wxOK, EventNotifier::Get()->TopFrame());
    };
    if (auto* page = FindPage(agent)) {
        clGetManager()->SelectPage(page);
        return;
    }
    wxString why;
    if (!m_manager->CanUse(why)) {
        warn(why);
        return;
    }
    if (!IsInstalled(agent)) {
        warn(wxString::Format(
            _("%s was not found. Install it with Tools > Set Up This Computer, or choose the program in AI > AI "
              "Settings."),
            agent.name));
        return;
    }
    if (!AgentLocks::Get().IsReady(why)) {
        warn(why);
        return;
    }
    if (!m_manager->GetProject().risk_accepted) {
        if (!AskAgentRisk()) {
            return;
        }
        AgentProject project = m_manager->GetProject();
        project.risk_accepted = true;
        m_manager->SetProject(project);
    }
    // The first time in this project, or AI is off: the user says which folders the AI gets
    if (!m_manager->IsOn() && !ShowAgentProject(true)) {
        return;
    }
    // The folder comes from a file of the project, which an agent can change
    wxString folder = m_manager->GetProject().folders[0];
    if (!workingDirectory.empty() && !m_manager->ResolveInside(workingDirectory, {}, folder)) {
        warn(_("The AI may not work in this folder. Add it first: AI > Project AI Settings.") + "\n\n" +
             workingDirectory);
        return;
    }
    m_manager->SavePoint(_("Before the AI started"));
    auto* page = new AgentHostPage(clGetManager()->GetMainNotebook());
    clGetManager()->AddEditorPage(page, agent.name);
    page->StartAgentHost(AgentInfo{&agent, folder});
}

AgentHostPage* AgentHost::FindPage(const AgentDescription& agent) const
{
    auto* book = clGetManager()->GetMainNotebook();
    for (size_t i = 0; i < book->GetPageCount(); ++i) {
        if (auto* page = dynamic_cast<AgentHostPage*>(book->GetPage(i));
            page != nullptr && page->GetInfo().agent == &agent) {
            return page;
        }
    }
    return nullptr;
}

void AgentHost::OnShortcutsUpdated(clCommandEvent& event)
{
    event.Skip();
    auto sidebar = m_mgr->GetLeftSideBarCtrl();
    CHECK_PTR_RET(sidebar);
    sidebar->UpdateActionButtonTooltip(kLaunchAgentAction);
}

void AgentHost::OnLaunchAgent(wxCommandEvent& event)
{
    wxUnusedVar(event);
    ShowAgentsDialog();
}

void AgentHost::OnSettings(wxCommandEvent& event)
{
    wxUnusedVar(event);
    AgentHostSettgingsDlg dlg{EventNotifier::Get()->TopFrame()};
    dlg.ShowModal();
}

void AgentHost::OnStopKey(wxKeyEvent& event)
{
    const auto shortcuts = clKeyboardManager::Get()->GetShortcutsForCommand(XRCID(kForceStop));
    if (std::ranges::none_of(shortcuts, [&event](const auto& shortcut) { return shortcut.IsPressed(event); })) {
        event.Skip();
        return;
    }
    wxCommandEvent stop(wxEVT_MENU, XRCID(kForceStop));
    OnStopAI(stop);
}

void AgentHost::OnStopAI(wxCommandEvent& event)
{
    wxUnusedVar(event);
    m_manager->StopAll();
}

void AgentHost::OnShowChanges(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (!m_manager->IsOn()) {
        wxMessageBox(
            _("AI is off for this project. The changes are shown while it is on: AI > Use AI in This Project."),
            "CodeLite",
            wxICON_INFORMATION | wxOK);
        return;
    }
    ShowAgentChanges(false);
}

void AgentHost::OnProjectSettings(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (!OpenProject()) {
        return;
    }
    wxString why;
    if (!m_manager->CanUse(why)) {
        wxMessageBox(why, "CodeLite", wxICON_WARNING | wxOK, EventNotifier::Get()->TopFrame());
        return;
    }
    ShowAgentProject(false);
}

void AgentHost::OnActivity(clCommandEvent& event)
{
    event.Skip();
    auto* page =
        dynamic_cast<AgentActivity*>(clGetManager()->BookGetPage(PaneId::BOTTOM_BAR, AgentActivity::GetTabLabel()));
    if (page == nullptr) {
        // Not before an agent is used
        if (!m_manager->IsOn() || !m_manager->GetProject().worked) {
            return;
        }
        page = new AgentActivity(clGetManager()->BookGet(PaneId::BOTTOM_BAR));
        clGetManager()->BookAddPage(PaneId::BOTTOM_BAR, page, AgentActivity::GetTabLabel());
    }
    page->AddRow(event.GetFileName(), event.GetString());
}

void AgentHost::OnProjectChanged(clCommandEvent& event)
{
    event.Skip();
    ShowRunSign();
    ShowSideBarButton();
}

void AgentHost::ShowSideBarButton()
{
    auto* sidebar = m_mgr->GetLeftSideBarCtrl();
    if (sidebar == nullptr || m_manager->IsAiOn() == m_hasSideBarButton) {
        return;
    }
    m_hasSideBarButton = m_manager->IsAiOn();
    if (m_hasSideBarButton) {
        sidebar->AddActionButton(
            "chat-bot", _("Launch an AI Agent for the Current Workspace"), kLaunchAgentAction, m_showAgentsDialog);
    } else {
        sidebar->RemoveActionButton(kLaunchAgentAction);
    }
}

void AgentHost::OnMenuUI(wxUpdateUIEvent& event)
{
    if (!m_manager) {
        return; // CodeLite is closing
    }
    const bool on = m_manager->IsAiOn();
    if (event.GetId() == XRCID(kUseAI)) {
        event.Check(on);
    } else if (event.GetId() == XRCID(kUseAIInProject)) {
        wxString why;
        event.Enable(on && m_manager->CanUse(why));
        event.Check(m_manager->IsOn());
    } else if (event.GetId() == XRCID(kForceStop)) {
        event.Enable(on || m_manager->IsAgentRunning());
    } else {
        event.Enable(on);
    }
}

void AgentHost::OnUseAI(wxCommandEvent& event)
{
    wxUnusedVar(event);
    const bool on = !m_manager->IsAiOn();
    if (!on && !AskEndAgents(EventNotifier::Get()->TopFrame())) {
        return;
    }
#ifdef __WXMSW__
    // Windows: without a lock that works, AI stays off
    if (wxString why; on && !AgentLocks::Get().IsReady(why)) {
        ::wxMessageBox(why, _("AI Agents"), wxOK | wxICON_WARNING, EventNotifier::Get()->TopFrame());
        return;
    }
#endif
    m_manager->SetAiOn(on);
    clGetManager()->SetStatusMessage(
        on ? _("AI is on. Start an agent with AI > Launch an AI Agent") : _("AI is off"), 10);
}

void AgentHost::OnUseAIInProject(wxCommandEvent& event)
{
    wxUnusedVar(event);
    wxString why;
    if (!m_manager->IsAiOn() || !m_manager->CanUse(why)) {
        return;
    }
    AgentProject project = m_manager->GetProject();
    const bool on = !project.enabled;
    if (on && project.folders.empty()) {
        ShowAgentProject(false, true); // the user has to see first which folders the AI gets
        return;
    }
    if (!on && !AskEndAgents(EventNotifier::Get()->TopFrame())) {
        return;
    }
    project = m_manager->GetProject(); // it can have changed while the question was open
    project.enabled = on;
    m_manager->SetProject(project);
    clGetManager()->SetStatusMessage(on ? _("AI is on for this project") : _("AI is off for this project"), 5);
}

void AgentHost::ShowRunSign()
{
    auto* bar = clGetManager()->GetStatusBar();
    CHECK_PTR_RET(bar);
    const bool wanted = m_manager->IsOn() && m_manager->GetProject().run_allowed;
    if (wanted == (m_runSign != nullptr)) {
        return;
    }
    if (wanted) {
        const wxString text = _("AI may run programs");
        m_runSign = std::make_shared<wxCustomStatusBarFieldText>(bar, bar->GetTextExtent(text).x + bar->FromDIP(20));
        bar->AddField(m_runSign);
        m_runSign->SetText(text);
        m_runSign->SetTooltip(_("You allowed this in AI > Project AI Settings. Force Stop ends it"));
    } else {
        for (size_t i = 0; i < bar->GetFieldsCount(); ++i) {
            if (bar->GetField(i) == m_runSign) {
                bar->RemoveField(i);
                break;
            }
        }
        m_runSign.reset();
    }
}
