#include "languageserver.h"

#include "CTags.hpp"
#include "ColoursAndFontsManager.h"
#include "Keyboard/clKeyboardManager.h"
#include "LSP/LSPDetectorManager.hpp"
#include "LSP/LSPManager.hpp"
#include "LSP/LanguageServerConfig.h"
#include "LSP/LanguageServerSettingsDlg.h"
#include "LSP/PythonTools.hpp"
#include "LSP/RustAnalyzer.hpp"
#include "StringUtils.h"
#include "clEditorBar.h"
#include "clInfoBar.h"
#include "clSTCHelper.hpp"
#include "cl_config.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "ieditor.h"
#include "macros.h"

#include <algorithm>
#include <thread>
#include <wx/app.h>
#include <wx/datetime.h>
#include <wx/defs.h>
#include <wx/msgdlg.h>
#include <wx/xrc/xmlres.h>

// Define the plugin entry point
CL_PLUGIN_API IPlugin* CreatePlugin(IManager* manager) { return new LanguageServerPlugin(manager); }

CL_PLUGIN_API PluginInfo* GetPluginInfo()
{
    static PluginInfo info;
    info.SetAuthor(wxT("Eran"));
    info.SetName(wxT("LanguageServerPlugin"));
    info.SetDescription(_("Support for Language Server Protocol (LSP)"));
    info.SetVersion(wxT("v1.0"));
    return &info;
}

CL_PLUGIN_API int GetPluginInterfaceVersion() { return PLUGIN_INTERFACE_VERSION; }

LanguageServerPlugin::LanguageServerPlugin(IManager* manager)
    : IPlugin(manager)
{
    m_longName = _("Support for Language Server Protocol (LSP)");
    m_shortName = wxT("LanguageServerPlugin");

    // Load the configuration
    LanguageServerConfig::Get().Load();

    // add log view
    m_logView = new LanguageServerLogView(m_mgr->BookGet(PaneId::BOTTOM_BAR));
    m_mgr->BookAddPage(PaneId::BOTTOM_BAR, m_logView, _("Language Server"));
    m_tabToggler.reset(new clTabTogglerHelper(_("Language Server"), m_logView, "", nullptr));

    m_callHierarchy = new CallHierarchyPane(m_mgr->BookGet(PaneId::BOTTOM_BAR));
    m_mgr->BookAddPage(PaneId::BOTTOM_BAR, m_callHierarchy, CallHierarchyPane::GetTabLabel());
    m_callHierarchyToggler.reset(
        new clTabTogglerHelper(CallHierarchyPane::GetTabLabel(), m_callHierarchy, "", nullptr));

    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &LanguageServerPlugin::OnInitDone, this);
    EventNotifier::Get()->Bind(wxEVT_CONTEXT_MENU_EDITOR, &LanguageServerPlugin::OnEditorContextMenu, this);
    wxTheApp->Bind(wxEVT_MENU, &LanguageServerPlugin::OnSettings, this, XRCID("language-server-settings"));
    wxTheApp->Bind(wxEVT_MENU, &LanguageServerPlugin::OnRestartLSP, this, XRCID("language-server-restart"));
    m_mgr->GetInfoBar()->Bind(wxEVT_BUTTON, &LanguageServerPlugin::OnFixLSPPaths, this, XRCID("lsp-fix-paths"));

    m_mgr->GetInfoBar()->Bind(wxEVT_BUTTON, &LanguageServerPlugin::OnSetupPython, this, XRCID("python-setup"));
    m_mgr->GetInfoBar()->Bind(
        wxEVT_BUTTON, &LanguageServerPlugin::OnNeverSetupPython, this, XRCID("python-setup-never"));
    m_mgr->GetInfoBar()->Bind(
        wxEVT_BUTTON, &LanguageServerPlugin::OnSetupPythonLater, this, XRCID("python-setup-later"));
    m_mgr->GetInfoBar()->Bind(wxEVT_BUTTON, &LanguageServerPlugin::OnStartAgain, this, XRCID("lsp-start-again"));
    m_mgr->GetInfoBar()->Bind(wxEVT_BUTTON, &LanguageServerPlugin::OnStartAgain, this, XRCID("lsp-open-settings"));
    m_mgr->GetInfoBar()->Bind(
        wxEVT_BUTTON, &LanguageServerPlugin::OnStartAgain, this, XRCID("python-tools-install-again"));
    EventNotifier::Get()->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &LanguageServerPlugin::OnActiveEditorChanged, this);
    EventNotifier::Get()->Bind(wxEVT_PYTHON_TOOLS_CHANGED, &LanguageServerPlugin::OnPythonToolsChanged, this);

    EventNotifier::Get()->Bind(wxEVT_LSP_STOP, &LanguageServerPlugin::OnLSPStopOne, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_START, &LanguageServerPlugin::OnLSPStartOne, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_RESTART, &LanguageServerPlugin::OnLSPRestartOne, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_CONFIGURE, &LanguageServerPlugin::OnLSPConfigure, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_DELETE, &LanguageServerPlugin::OnLSPDelete, this);
    EventNotifier::Get()->Bind(wxEVT_LSP_OPEN_SETTINGS_DLG, &LanguageServerPlugin::OnLSPShowSettingsDlg, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_CLOSED, &LanguageServerPlugin::OnWorkspaceClosed, this);

    /// initialise the LSP library
    LSP::Initialise();

    clKeyboardManager::Get()->AddAccelerator(_("Edit"),
                                             {{"expand_selection", _("Expand Selection"), "Alt-Shift-RIGHT"},
                                              {"shrink_selection", _("Shrink Selection"), "Alt-Shift-LEFT"}});
    clKeyboardManager::Get()->AddAccelerator(_("View"), {{"toggle_inlay_hints", _("Toggle Inlay Hints")}});
    clKeyboardManager::Get()->AddAccelerator(_("Go"),
                                             {{"peek_definition", _("Peek Definition")},
                                              {"peek_references", _("Peek References")},
                                              {"call_hierarchy", _("Show Call Hierarchy")}});

    LSP::Manager::GetInstance().SetLogSink(
        [this](const wxString& server, const wxString& message, LSP::Manager::LogLevel log_level) {
            switch (log_level) {
            case LSP::Manager::LogLevel::Info:
                LogMessageInfo(server, message);
                break;
            case LSP::Manager::LogLevel::Warning:
                LogMessageWarn(server, message);
                break;
            case LSP::Manager::LogLevel::Error:
                LogMessageError(server, message);
                break;
            }
        });
    CallAfter(&LanguageServerPlugin::CheckServers);
}

void LanguageServerPlugin::CheckServers()
{
    auto broken_lsps = GetBrokenLSPs();
    if (broken_lsps.empty()) {
        return;
    }

    clSYSTEM() << "The following LSPs contain paths to a non existing locations:" << broken_lsps << endl;
    // Show a notification message with a suggestion for a fix
    wxString message;
    message << "The following LSPs contain paths to a non existing locations: [";
    for (const auto& name : broken_lsps) {
        message << name << ", ";
    }
    message.RemoveLast(2);
    message << "]";

    m_mgr->DisplayMessage(
        message, wxICON_WARNING, {{wxID_CANCEL, _("Cancel")}, {XRCID("lsp-fix-paths"), _("Attempt to fix")}});
}

void LanguageServerPlugin::CreateToolBar(clToolBarGeneric* toolbar)
{
    // You can add items to the main toolbar here
    wxUnusedVar(toolbar);
}

void LanguageServerPlugin::CreatePluginMenu(wxMenu* pluginsMenu)
{
    wxMenu* menu = new wxMenu();
    menu->Append(XRCID("language-server-settings"), _("Settings"));
    menu->Append(XRCID("language-server-restart"), _("Restart Language Servers"));
    pluginsMenu->Append(wxID_ANY, _("Language Server"), menu);
}

void LanguageServerPlugin::UnPlug()
{
    wxTheApp->Unbind(wxEVT_MENU, &LanguageServerPlugin::OnSettings, this, XRCID("language-server-settings"));
    wxTheApp->Unbind(wxEVT_MENU, &LanguageServerPlugin::OnRestartLSP, this, XRCID("language-server-restart"));
    EventNotifier::Get()->Unbind(wxEVT_INIT_DONE, &LanguageServerPlugin::OnInitDone, this);
    EventNotifier::Get()->Unbind(wxEVT_CONTEXT_MENU_EDITOR, &LanguageServerPlugin::OnEditorContextMenu, this);

    EventNotifier::Get()->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &LanguageServerPlugin::OnActiveEditorChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_PYTHON_TOOLS_CHANGED, &LanguageServerPlugin::OnPythonToolsChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_STOP, &LanguageServerPlugin::OnLSPStopOne, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_START, &LanguageServerPlugin::OnLSPStartOne, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_RESTART, &LanguageServerPlugin::OnLSPRestartOne, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_CONFIGURE, &LanguageServerPlugin::OnLSPConfigure, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_DELETE, &LanguageServerPlugin::OnLSPDelete, this);
    EventNotifier::Get()->Unbind(wxEVT_LSP_OPEN_SETTINGS_DLG, &LanguageServerPlugin::OnLSPShowSettingsDlg, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_CLOSED, &LanguageServerPlugin::OnWorkspaceClosed, this);

    LanguageServerConfig::Get().Save();

    // before this plugin is un-plugged we must remove the tab we added
    if (!m_mgr->BookDeletePage(PaneId::BOTTOM_BAR, m_logView)) {
        m_logView->Destroy();
    }
    m_logView = nullptr;
    if (!m_mgr->BookDeletePage(PaneId::BOTTOM_BAR, m_callHierarchy)) {
        m_callHierarchy->Destroy();
    }
    m_callHierarchy = nullptr;
}

void LanguageServerPlugin::OnSettings(wxCommandEvent& e)
{
    LanguageServerSettingsDlg dlg(EventNotifier::Get()->TopFrame(), false);
    if (dlg.ShowModal() == wxID_OK) {
        // restart all language servers
        dlg.Save();
        LSP::Manager::GetInstance().ClearRestartCounters();
        LSP::Manager::GetInstance().Reload();
    }
}

void LanguageServerPlugin::OnRestartLSP(wxCommandEvent& e)
{
    wxUnusedVar(e);
    LSP::Manager::GetInstance().ClearRestartCounters();
    LSP::Manager::GetInstance().Reload();
}

void LanguageServerPlugin::OnStartAgain(wxCommandEvent& event)
{
    // The buttons of the message about a server that crashed too often
    m_mgr->GetInfoBar()->Dismiss();
    if (event.GetId() == XRCID("lsp-open-settings")) {
        CallAfter([this]() {
            wxCommandEvent dummy;
            OnSettings(dummy);
        });
    } else if (event.GetId() == XRCID("python-tools-install-again")) {
        if (PythonTools::Install(EventNotifier::Get()->TopFrame())) {
            wxCommandEvent changed_event{wxEVT_PYTHON_TOOLS_CHANGED};
            EventNotifier::Get()->QueueEvent(changed_event.Clone());
        }
    } else {
        wxCommandEvent dummy;
        OnRestartLSP(dummy);
    }
}

namespace
{
constexpr const char* kCxxServerAdded = "LanguageServer/cxx-server-added";
constexpr const char* kPythonNeverSetup = "Python/never-offer-setup";

/// The user has servers, but none of them is for C++: maybe clangd was installed after the first start. It is added
/// only once, so the user can delete it
bool ShouldAddCxxServer()
{
    const auto& servers = LanguageServerConfig::Get().GetServers();
    return clConfig::Get().Read(kCxxServerAdded, false) == false && std::ranges::none_of(servers, [](const auto& p) {
               return p.second.GetLanguages().Index("cpp") != wxNOT_FOUND;
           });
}
} // namespace

void LanguageServerPlugin::OnInitDone(wxCommandEvent& event)
{
    event.Skip();
    // launch a thread to locate any LSP installed on this machine

    bool force = false;
    const auto& servers = LanguageServerConfig::Get().GetServers();
    for (auto& server : servers) {
        if (server.second.GetCommand().Contains(".codelite/lsp/clang-tools")) {
            force = true;
            break;
        }
    }

    if (servers.empty() || force || ShouldAddCxxServer()) {
        LSP_DEBUG() << "Scanning..." << endl;
        std::thread thr(
            [=](LanguageServerPlugin* plugin) {
                std::vector<LSPDetector::Ptr_t> matches;
                LSPDetectorManager detector;
                LSP_DEBUG() << "***" << "Scanning for LSPs... ***" << endl;
                if (detector.Scan(matches)) {
                    LSP_DEBUG() << "   ******" << "found!" << endl;
                }
                LSP_DEBUG() << "***" << "Scanning for LSPs... is done ***" << endl;
                LSP_DEBUG() << "*** Calling   ConfigureLSPs" << endl;
                plugin->CallAfter(&LanguageServerPlugin::ConfigureLSPs, matches);
            },
            this);
        thr.detach();
    }

    if (!servers.empty()) {
        // Else ConfigureLSPs() does it
        RustAnalyzer::Configure(false);
    }

    // The file that was opened from the command line
    LSP::Manager::GetInstance().UpdateRustServer();
    LSP::Manager::GetInstance().StartServersForEditor(m_mgr->GetActiveEditor());
    OfferPythonSetup();
}

void LanguageServerPlugin::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    // not before the editor is shown
    CallAfter(&LanguageServerPlugin::OfferPythonSetup);
}

void LanguageServerPlugin::OfferPythonSetup()
{
    IEditor* editor = m_mgr->GetActiveEditor();
    if (m_pythonSetupOffered || editor == nullptr || editor->IsRemoteFile() ||
        LanguageServerProtocol::GetLanguageId(*editor) != "python" || clConfig::Get().Read(kPythonNeverSetup, false) ||
        !PythonTools::Settings::Load().enabled) {
        return;
    }
    if (std::ranges::any_of(LanguageServerConfig::Get().GetServers(), [](const auto& p) {
            return p.second.GetLanguages().Index("python") != wxNOT_FOUND && !p.second.IsHelper();
        })) {
        return;
    }

    if (m_mgr->GetInfoBar()->IsShown()) {
        return; // ask later, do not hide another message
    }
    m_mgr->DisplayMessage(_("Set up completion, error checks and formatting for Python? (downloads about 100 MB)"),
                          wxICON_QUESTION,
                          {{XRCID("python-setup"), _("Set up Python")},
                           {XRCID("python-setup-later"), _("Not now")},
                           {XRCID("python-setup-never"), _("Do not ask again")}});
}

void LanguageServerPlugin::OnSetupPythonLater(wxCommandEvent& event)
{
    wxUnusedVar(event);
    m_mgr->GetInfoBar()->Dismiss();
    m_pythonSetupOffered = true;
}

void LanguageServerPlugin::OnSetupPython(wxCommandEvent& event)
{
    wxUnusedVar(event);
    m_mgr->GetInfoBar()->Dismiss();
    m_pythonSetupOffered = true;
    if (PythonTools::IsInstalled() || PythonTools::Install(EventNotifier::Get()->TopFrame())) {
        wxCommandEvent changed_event{wxEVT_PYTHON_TOOLS_CHANGED};
        EventNotifier::Get()->QueueEvent(changed_event.Clone());
    } else {
        m_pythonSetupOffered = false; // it can be tried again
    }
}

void LanguageServerPlugin::OnNeverSetupPython(wxCommandEvent& event)
{
    wxUnusedVar(event);
    m_mgr->GetInfoBar()->Dismiss();
    clConfig::Get().Write(kPythonNeverSetup, true);
    m_mgr->SetStatusMessage(_("You can still set up Python later: Preferences > Python"), 5);
}

void LanguageServerPlugin::OnPythonToolsChanged(wxCommandEvent& event)
{
    event.Skip();
    PythonTools::Configure();
    LSP::Manager::GetInstance().ClearRestartCounters();
    LSP::Manager::GetInstance().Reload({"python"});
    if (PythonTools::IsInstalled() && PythonTools::Settings::Load().enabled) {
        m_mgr->SetStatusMessage(_("The Python tools are ready"), 5);
    }
}

void LanguageServerPlugin::OnEditorContextMenu(clContextMenuEvent& event)
{
    event.Skip();

    IEditor* editor = m_mgr->GetActiveEditor();
    CHECK_PTR_RET(editor);

    // The menu already has all the commands, remove the ones that can not work here
    wxMenu* menu = event.GetMenu();
    auto remove_command = [menu](int id) {
        wxMenu* owner{nullptr};
        wxMenuItem* item = menu->FindItem(id, &owner);
        if (item && owner) {
            owner->Destroy(item);
        }
    };

    LanguageServerProtocol::Ptr_t lsp = LSP::Manager::GetInstance().GetServerForEditor(*editor);
    if (!lsp) {
        remove_command(XRCID("goto_definition"));
        remove_command(XRCID("peek_definition"));
    }
    if (!lsp || !lsp->IsReferencesSupported()) {
        remove_command(XRCID("lsp_find_references"));
        remove_command(XRCID("peek_references"));
    }
    if (!lsp || !lsp->IsCallHierarchySupported()) {
        remove_command(XRCID("call_hierarchy"));
    }
    if (!lsp || !lsp->IsRenameSupported()) {
        remove_command(XRCID("lsp_rename_symbol"));
    }
    if (!lsp || !lsp->IsCodeActionSupported()) {
        remove_command(XRCID("lsp_code_actions"));
    }
    CHECK_PTR_RET(lsp);

    auto link = LSP::Manager::GetInstance().GetDocumentLinkAt(editor, editor->GetCurrentPosition());
    if (link.has_value()) {
        // name the file, or the web page
        wxString target = link->GetTarget();
        if (target.StartsWith("file://")) {
            target = wxFileName(FileUtils::FilePathFromURI(target.BeforeFirst('#'))).GetFullName();
        }
        menu->PrependSeparator();
        menu->Prepend(XRCID("lsp_open_document_link"), wxString::Format(_("Open '%s'"), target));
    }
}

void LanguageServerPlugin::ConfigureLSPs(const std::vector<LSPDetector::Ptr_t>& lsps)
{
    LSP_DEBUG() << "   ******" << "ConfigureLSPs is called!" << endl;
    if (lsps.empty()) {
        LSP_DEBUG() << "ConfigureLSPs: no LSPs found. Nothing to be done here" << endl;
        return;
    }

    LanguageServerConfig& config = LanguageServerConfig::Get();
    // remove clangd installed under ~/.codelite/lsp/clang-tools
    wxArrayString serversToRemove;
    for (const auto& server : config.GetServers()) {
        if (server.second.GetCommand().Contains(".codelite/lsp/clang-tools")) {
            serversToRemove.Add(server.first);
        }
    }

    bool force = !serversToRemove.IsEmpty();
    // remove all old entries
    for (const auto& name : serversToRemove) {
        LSP_SYSTEM() << "Removing broken LSP server:" << name << endl;
        config.RemoveServer(name);
    }

    LSP_DEBUG() << "ConfigureLSPs: there are currently" << config.GetServers().size() << "LSPs configured" << endl;
    if (config.GetServers().empty() || force) {
        LSP_DEBUG() << "No LSPs configured - auto configuring" << endl;
        // Only if the user did not configure LSP before, we configure it for him
        for (auto lsp : lsps) {
            LanguageServerEntry entry;
            lsp->GetLanguageServerEntry(entry);
            config.AddServer(entry);
            if (entry.GetLanguages().Index("cpp") != wxNOT_FOUND) {
                clConfig::Get().Write(kCxxServerAdded, true);
            }
            LSP_DEBUG() << "Adding LSP:" << entry.GetName() << endl;
        }
        config.SetEnabled(true);
        config.Save();
        LSP::Manager::GetInstance().Reload();
    } else if (ShouldAddCxxServer()) {
        for (const auto& lsp : lsps) {
            LanguageServerEntry entry;
            lsp->GetLanguageServerEntry(entry);
            if (entry.GetLanguages().Index("cpp") == wxNOT_FOUND) {
                continue;
            }
            LSP_SYSTEM() << "Adding LSP:" << entry.GetName() << endl;
            config.AddServer(entry);
            config.Save();
            clConfig::Get().Write(kCxxServerAdded, true);
            LSP::Manager::GetInstance().Reload();
            break;
        }
    }
}

void LanguageServerPlugin::OnLSPStopOne(clLanguageServerEvent& event)
{
    LanguageServerProtocol::Ptr_t lsp = LSP::Manager::GetInstance().GetServerByName(event.GetLspName());
    CHECK_PTR_RET(lsp);
    LSP::Manager::GetInstance().ClearRestartCounters();
    lsp->Stop();
}

void LanguageServerPlugin::OnLSPStartOne(clLanguageServerEvent& event)
{
    auto lsp = LSP::Manager::GetInstance().GetServerByName(event.GetLspName());
    CHECK_PTR_RET(lsp);
    LSP::Manager::GetInstance().ClearRestartCounters();
    lsp->Start();
}

void LanguageServerPlugin::OnLSPRestartOne(clLanguageServerEvent& event)
{
    LSP::Manager::GetInstance().ClearRestartCounters();
    LSP::Manager::GetInstance().RestartServer(event.GetLspName());
}

void LanguageServerPlugin::OnLSPConfigure(clLanguageServerEvent& event)
{

    LanguageServerEntry entry;
    LanguageServerEntry* pentry = &entry;

    auto d = LanguageServerConfig::Get().GetServer(event.GetLspName());
    if (!d.IsNull()) {
        LSP_DEBUG() << "an LSP with the same name:" << event.GetLspName() << "already exists. updating it" << endl;
        pentry = &d;
    }

    // Configure new LSP
    pentry->SetLanguages(event.GetLanguages());
    pentry->SetName(event.GetLspName());
    pentry->SetCommand(event.GetLspCommand());
    pentry->SetDisplayDiagnostics(event.GetFlags() & clLanguageServerEvent::kDisaplyDiags);
    pentry->SetConnectionString(event.GetConnectionString());
    pentry->SetEnabled(event.GetFlags() & clLanguageServerEvent::kEnabled);
    pentry->SetWorkingDirectory(event.GetRootUri());
    LanguageServerConfig::Get().AddServer(*pentry);
}

void LanguageServerPlugin::OnLSPDelete(clLanguageServerEvent& event)
{

    LSP_DEBUG() << "Deleting server:" << event.GetLspName() << endl;
    LSP::Manager::GetInstance().DeleteServer(event.GetLspName());
    LSP_DEBUG() << "Success" << endl;
}

void LanguageServerPlugin::OnLSPShowSettingsDlg(clLanguageServerEvent& event)
{
    wxCommandEvent dummy;
    OnSettings(dummy);
}

void LanguageServerPlugin::LogMessage(const wxString& server_name, const wxString& message, int log_level)
{
    wxString log_message;
    wxString label = "T "; // trace
    switch (log_level) {
    case 1:
        label = "E ";
        break;
    case 2:
        label = "W ";
        break;
    case 3:
        label = "I ";
    default:
        break;
    }

    log_message << label << wxDateTime::Now().FormatISOTime() << " " << message;
    log_message.Trim();
    auto stc = m_logView->GetStcLog();
    stc->SetReadOnly(false);
    stc->AppendText(log_message + "\n");
    stc->SetReadOnly(true);
    clSTCHelper::SetCaretAt(stc, stc->GetLastPosition());
}

void LanguageServerPlugin::OnWorkspaceClosed(clWorkspaceEvent& event) { event.Skip(); }

void LanguageServerPlugin::OnFixLSPPaths(wxCommandEvent& event)
{
    // Hide and layout the view
    m_mgr->GetInfoBar()->Hide();
    EventNotifier::Get()->TopFrame()->SendSizeEvent(wxSEND_EVENT_POST);

    wxUnusedVar(event);
    auto broken_lsps = GetBrokenLSPs();
    if (broken_lsps.empty()) {
        return;
    }

    wxBusyCursor bc;
    std::vector<LSPDetector::Ptr_t> matches;
    LSPDetectorManager detector;
    if (detector.Scan(matches)) {
        wxArrayString fixed;
        for (const wxString& broken_lsp : broken_lsps) {
            auto& lsp = LanguageServerConfig::Get().GetServer(broken_lsp);
            if (lsp.IsNull()) {
                // Could not find it
                continue;
            }

            // Check to see if
            for (auto& match : matches) {
                LanguageServerEntry entry;
                match->GetLanguageServerEntry(entry);
                if (entry.GetName() == broken_lsp) {
                    lsp = entry;
                    fixed.Add(broken_lsp);
                    break;
                }
            }
        }

        if (!fixed.empty()) {
            LanguageServerConfig::Get().Save();
            LSP::Manager::GetInstance().Reload();
        }
    }
}

wxArrayString LanguageServerPlugin::GetBrokenLSPs() const
{
    wxArrayString broken_lsps;
    const auto& servers = LanguageServerConfig::Get().GetServers();
    for (const auto& [name, server] : servers) {
        if (server.IsBroken()) {
            broken_lsps.push_back(name);
        }
    }
    return broken_lsps;
}
