//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2014 Eran Ifrah
// file name            : LLDBPlugin.cpp
//
// -------------------------------------------------------------------------
// A
//              _____           _      _     _ _
//             /  __ \         | |    | |   (_) |
//             | /  \/ ___   __| | ___| |    _| |_ ___
//             | |    / _ \ / _  |/ _ \ |   | | __/ _ )
//             | \__/\ (_) | (_| |  __/ |___| | ||  __/
//              \____/\___/ \__,_|\___\_____/_|\__\___|
//
//                                                  F i l e
//
//    This program is free software; you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation; either version 2 of the License, or
//    (at your option) any later version.
//
//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////

#include "DebugAdapterClient.hpp"

#include "AsyncProcess/asyncprocess.h"
#include "AsyncProcess/processreaderthread.h"
#include "DAPBreakpointsView.h"
#include "DAPDebuggerPane.h"
#include "DAPMainView.h"
#include "DAPOutputPane.hpp"
#include "DAPTextView.h"
#include "DAPTooltip.hpp"
#include "DAPWatchesView.h"
#include "DapDebuggerSettingsDlg.h"
#include "DapLocator.hpp"
#include "DapLogger.hpp"
#include "Debugger/debuggermanager.h"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "Python/clPython.hpp"
#include "RunDebug/InlineValuesView.hpp"
#include "RunDebug/ShellText.hpp"
#include "StringUtils.h"
#include "bookmark_manager.h"
#include "clIdleEventThrottler.hpp"
#include "clProcessLock.hpp"
#include "clResizableTooltip.h"
#include "clStrings.h"
#include "clWindowsTools.hpp"
#include "clWorkspaceManager.h"
#include "environmentconfig.h"
#include "event_notifier.h"
#include "fileutils.h"
#include "macromanager.h"
#include "wx/msgqueue.h"

#include <wx/aui/framemanager.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/xrc/xmlres.h>

#if USE_SFTP
#include "clSFTPManager.hpp"
#endif

namespace
{
const wxString DAP_DEBUGGER_PANE = _("Debugger Client");
const wxString DAP_MESSAGE_BOX_TITLE = "CodeLite - Debug Adapter Client";

constexpr int kConnectRetryMs = 50;
constexpr int kConnectTimeoutMs = 10000;

// Reusing gdb ids so global debugger menu and accelerators work.
const int lldbRunToCursorContextMenuId = XRCID("dbg_run_to_cursor");
const int lldbJumpToCursorContextMenuId = XRCID("dbg_jump_cursor");
const int lldbAddWatchContextMenuId = XRCID("lldb_add_watch");

std::vector<wxString> to_string_array(const clEnvList_t& env_list)
{
    std::vector<wxString> arr;
    arr.reserve(env_list.size());
    for (const auto& vt : env_list) {
        arr.emplace_back(vt.first + "=" + vt.second);
    }
    return arr;
}

wxString get_dap_settings_file()
{
    wxFileName fn(clStandardPaths::Get().GetUserDataDir(), "debug-adapter-client.conf");
    fn.AppendDir("config");
    return fn.GetFullPath();
}

class StdioTransport : public dap::Transport
{
public:
    StdioTransport() = default;
    ~StdioTransport() override = default;

    void SetProcess(DapProcess::Ptr_t process) { m_dap_server = process; }

    /**
     * @brief return from the network with a given timeout
     * @returns true on success, false in case of an error. True is also returned when timeout occurs, check the buffer
     * length if it is 0, timeout occurred
     */
    bool Read(std::string& buffer, int msTimeout) override
    {
        if (wxThread::IsMain()) {
            DAP_ERROR() << "StdioTransport::Read is called from the main thread!" << endl;
            return false;
        }

        std::string msg;
        switch (m_dap_server->Queue().ReceiveTimeout(msTimeout, msg)) {
        case wxMSGQUEUE_NO_ERROR:
        case wxMSGQUEUE_TIMEOUT:
            buffer.swap(msg);
            return true;
        default:
            return false;
        }
    }

    /**
     * @brief send data over the network
     * @return number of bytes written
     */
    size_t Send(const std::string& buffer) override
    {
        if (!m_dap_server->Write(buffer)) {
            return 0;
        }
        return buffer.length();
    }

private:
    DapProcess::Ptr_t m_dap_server;
};
} // namespace

#define CHECK_IS_DAP_CONNECTED()   \
    if (!m_client.IsConnected()) { \
        event.Skip();              \
        return;                    \
    }

// Define the plugin entry point
CL_PLUGIN_API IPlugin* CreatePlugin(IManager* manager) { return new DebugAdapterClient(manager); }

CL_PLUGIN_API PluginInfo* GetPluginInfo()
{
    static PluginInfo info;
    info.SetAuthor(wxT("eran"));
    info.SetName(wxT("DebugAdapterClient"));
    info.SetDescription(_("Debug Adapter Client"));
    info.SetVersion(wxT("v1.0"));
    return &info;
}

CL_PLUGIN_API int GetPluginInterfaceVersion() { return PLUGIN_INTERFACE_VERSION; }

DebugAdapterClient::DebugAdapterClient(IManager* manager)
    : IPlugin(manager)
    , m_isPerspectiveLoaded(false)
{
    // setup custom logger for this module
    wxFileName logfile(clStandardPaths::Get().GetUserDataDir(), "dap.log");
    logfile.AppendDir("logs");

    DAP_DEBUG() << "Debug Adapter Client started" << endl;
    m_longName = _("Debug Adapter Client");
    m_shortName = wxT("DebugAdapterClient");

    // load settings
    m_dap_store.Load(get_dap_settings_file());

    RegisterDebuggers();

    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &DebugAdapterClient::OnProcessOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &DebugAdapterClient::OnProcessTerminated, this);

    // UI events
    EventNotifier::Get()->Bind(wxEVT_FILE_LOADED, &DebugAdapterClient::OnFileLoaded, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_LOADED, &DebugAdapterClient::OnWorkspaceLoaded, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_CLOSED, &DebugAdapterClient::OnWorkspaceClosed, this);

    EventNotifier::Get()->Bind(wxEVT_DBG_UI_START, &DebugAdapterClient::OnDebugStart, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_CONTINUE, &DebugAdapterClient::OnDebugContinue, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_NEXT, &DebugAdapterClient::OnDebugNext, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_STEP_IN, &DebugAdapterClient::OnDebugStepIn, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_STEP_OUT, &DebugAdapterClient::OnDebugStepOut, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_STOP, &DebugAdapterClient::OnDebugStop, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_IS_RUNNING, &DebugAdapterClient::OnDebugIsRunning, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_CAN_INTERACT, &DebugAdapterClient::OnDebugCanInteract, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_INSPECT, &DebugAdapterClient::OnDebugInspect, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_INTERRUPT, &DebugAdapterClient::OnToggleInterrupt, this);
    EventNotifier::Get()->Bind(wxEVT_BUILD_STARTING, &DebugAdapterClient::OnBuildStarting, this);
    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &DebugAdapterClient::OnInitDone, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_EXPR_TOOLTIP, &DebugAdapterClient::OnDebugTooltip, this);
    EventNotifier::Get()->Bind(wxEVT_QUICK_DEBUG, &DebugAdapterClient::OnDebugQuickDebug, this);
    EventNotifier::Get()->Bind(wxEVT_TOOLTIP_DESTROY, &DebugAdapterClient::OnDestroyTip, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_CORE_FILE, &DebugAdapterClient::OnDebugCoreFile, this);
    EventNotifier::Get()->Bind(
        wxEVT_DBG_UI_DELETE_ALL_BREAKPOINTS, &DebugAdapterClient::OnDebugDeleteAllBreakpoints, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_ATTACH_TO_PROCESS, &DebugAdapterClient::OnDebugAttachToProcess, this);
    EventNotifier::Get()->Bind(
        wxEVT_DBG_UI_ENABLE_ALL_BREAKPOINTS, &DebugAdapterClient::OnDebugEnableAllBreakpoints, this);
    EventNotifier::Get()->Bind(
        wxEVT_DBG_UI_DISABLE_ALL_BREAKPOINTS, &DebugAdapterClient::OnDebugDisableAllBreakpoints, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_NEXT_INST, &DebugAdapterClient::OnDebugNextInst, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_STEP_I, &DebugAdapterClient::OnDebugVOID, this); // not supported

    EventNotifier::Get()->Bind(wxEVT_DBG_UI_SHOW_CURSOR, &DebugAdapterClient::OnDebugShowCursor, this);
    wxTheApp->Bind(wxEVT_MENU, &DebugAdapterClient::OnSettings, this, XRCID("lldb_settings"));

    wxTheApp->Bind(wxEVT_COMMAND_MENU_SELECTED, &DebugAdapterClient::OnAddWatch, this, lldbAddWatchContextMenuId);
    wxTheApp->Bind(wxEVT_IDLE, &DebugAdapterClient::OnIdle, this);
    wxTheApp->Bind(wxEVT_STC_MODIFIED, &DebugAdapterClient::OnEditorTextModified, this);
    dap::Initialize(); // register all dap objects

    m_client.SetWantsLogEvents(true);
    m_client.Bind(wxEVT_DAP_INITIALIZE_RESPONSE, &DebugAdapterClient::OnDapInitializeResponse, this);
    m_client.Bind(wxEVT_DAP_INITIALIZED_EVENT, &DebugAdapterClient::OnDapInitializedEvent, this);
    m_client.Bind(wxEVT_DAP_RUN_IN_TERMINAL_REQUEST, &DebugAdapterClient::OnDapRunInTerminal, this);
    m_client.Bind(wxEVT_DAP_EXITED_EVENT, &DebugAdapterClient::OnDapExited, this);
    m_client.Bind(wxEVT_DAP_TERMINATED_EVENT, &DebugAdapterClient::OnDapExited, this);
    m_client.Bind(wxEVT_DAP_LOST_CONNECTION, &DebugAdapterClient::OnDapLostConnection, this);
    m_client.Bind(wxEVT_DAP_LAUNCH_RESPONSE, &DebugAdapterClient::OnDapLaunchResponse, this);
    m_client.Bind(wxEVT_DAP_STOPPED_EVENT, &DebugAdapterClient::OnDapStoppedEvent, this);
    m_client.Bind(wxEVT_DAP_THREADS_RESPONSE, &DebugAdapterClient::OnDapThreadsResponse, this);
    m_client.Bind(wxEVT_DAP_STACKTRACE_RESPONSE, &DebugAdapterClient::OnDapStackTraceResponse, this);
    m_client.Bind(wxEVT_DAP_SCOPES_RESPONSE, &DebugAdapterClient::OnDapScopesResponse, this);
    m_client.Bind(wxEVT_DAP_VARIABLES_RESPONSE, &DebugAdapterClient::OnDapVariablesResponse, this);
    m_client.Bind(
        wxEVT_DAP_SET_FUNCTION_BREAKPOINT_RESPONSE, &DebugAdapterClient::OnDapSetFunctionBreakpointResponse, this);
    m_client.Bind(
        wxEVT_DAP_SET_SOURCE_BREAKPOINT_RESPONSE, &DebugAdapterClient::OnDapSetSourceBreakpointResponse, this);
    m_client.Bind(wxEVT_DAP_LOG_EVENT, &DebugAdapterClient::OnDapLog, this);
    m_client.Bind(wxEVT_DAP_BREAKPOINT_EVENT, &DebugAdapterClient::OnDapBreakpointEvent, this);
    m_client.Bind(wxEVT_DAP_OUTPUT_EVENT, &DebugAdapterClient::OnDapOutputEvent, this);
    m_client.Bind(wxEVT_DAP_MODULE_EVENT, &DebugAdapterClient::OnDapModuleEvent, this);
    EventNotifier::Get()->Bind(wxEVT_NOTIFY_PAGE_CLOSING, &DebugAdapterClient::OnPageClosing, this);
    m_connect_timer.SetOwner(this);
    Bind(wxEVT_TIMER, &DebugAdapterClient::OnConnectTimer, this, m_connect_timer.GetId());
}

void DebugAdapterClient::UnPlug()
{
    StopConnecting();
    Unbind(wxEVT_TIMER, &DebugAdapterClient::OnConnectTimer, this, m_connect_timer.GetId());
    m_breakpointsHelper.reset();
    m_script_terminal.Clear();
    wxTheApp->Unbind(wxEVT_IDLE, &DebugAdapterClient::OnIdle, this);
    wxTheApp->Unbind(wxEVT_STC_MODIFIED, &DebugAdapterClient::OnEditorTextModified, this);
    // DestroyUI();
    DebuggerMgr::Get().UnregisterDebuggers(m_shortName);

    // UI events
    EventNotifier::Get()->Unbind(wxEVT_FILE_LOADED, &DebugAdapterClient::OnFileLoaded, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_LOADED, &DebugAdapterClient::OnWorkspaceLoaded, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_CLOSED, &DebugAdapterClient::OnWorkspaceClosed, this);

    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_START, &DebugAdapterClient::OnDebugStart, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_CONTINUE, &DebugAdapterClient::OnDebugContinue, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_NEXT, &DebugAdapterClient::OnDebugNext, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_STOP, &DebugAdapterClient::OnDebugStop, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_IS_RUNNING, &DebugAdapterClient::OnDebugIsRunning, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_CAN_INTERACT, &DebugAdapterClient::OnDebugCanInteract, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_INSPECT, &DebugAdapterClient::OnDebugInspect, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_STEP_IN, &DebugAdapterClient::OnDebugStepIn, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_STEP_OUT, &DebugAdapterClient::OnDebugStepOut, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_INTERRUPT, &DebugAdapterClient::OnToggleInterrupt, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILD_STARTING, &DebugAdapterClient::OnBuildStarting, this);
    EventNotifier::Get()->Unbind(wxEVT_INIT_DONE, &DebugAdapterClient::OnInitDone, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_EXPR_TOOLTIP, &DebugAdapterClient::OnDebugTooltip, this);
    EventNotifier::Get()->Unbind(wxEVT_QUICK_DEBUG, &DebugAdapterClient::OnDebugQuickDebug, this);
    EventNotifier::Get()->Unbind(wxEVT_TOOLTIP_DESTROY, &DebugAdapterClient::OnDestroyTip, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_CORE_FILE, &DebugAdapterClient::OnDebugCoreFile, this);
    EventNotifier::Get()->Unbind(
        wxEVT_DBG_UI_DELETE_ALL_BREAKPOINTS, &DebugAdapterClient::OnDebugDeleteAllBreakpoints, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_ATTACH_TO_PROCESS, &DebugAdapterClient::OnDebugAttachToProcess, this);
    EventNotifier::Get()->Unbind(
        wxEVT_DBG_UI_ENABLE_ALL_BREAKPOINTS, &DebugAdapterClient::OnDebugEnableAllBreakpoints, this);
    EventNotifier::Get()->Unbind(
        wxEVT_DBG_UI_DISABLE_ALL_BREAKPOINTS, &DebugAdapterClient::OnDebugDisableAllBreakpoints, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_STEP_I, &DebugAdapterClient::OnDebugVOID, this); // Not supported
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_NEXT_INST, &DebugAdapterClient::OnDebugNextInst, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_SHOW_CURSOR, &DebugAdapterClient::OnDebugShowCursor, this);
    wxTheApp->Unbind(wxEVT_MENU, &DebugAdapterClient::OnSettings, this, XRCID("lldb_settings"));

    // Dap events
    m_client.Unbind(wxEVT_DAP_INITIALIZE_RESPONSE, &DebugAdapterClient::OnDapInitializeResponse, this);
    m_client.Unbind(wxEVT_DAP_INITIALIZED_EVENT, &DebugAdapterClient::OnDapInitializedEvent, this);
    m_client.Unbind(wxEVT_DAP_RUN_IN_TERMINAL_REQUEST, &DebugAdapterClient::OnDapRunInTerminal, this);
    m_client.Unbind(wxEVT_DAP_EXITED_EVENT, &DebugAdapterClient::OnDapExited, this);
    m_client.Unbind(wxEVT_DAP_TERMINATED_EVENT, &DebugAdapterClient::OnDapExited, this);
    m_client.Unbind(wxEVT_DAP_LOST_CONNECTION, &DebugAdapterClient::OnDapLostConnection, this);
    m_client.Unbind(wxEVT_DAP_LAUNCH_RESPONSE, &DebugAdapterClient::OnDapLaunchResponse, this);
    m_client.Unbind(wxEVT_DAP_STOPPED_EVENT, &DebugAdapterClient::OnDapStoppedEvent, this);
    m_client.Unbind(wxEVT_DAP_THREADS_RESPONSE, &DebugAdapterClient::OnDapThreadsResponse, this);
    m_client.Unbind(wxEVT_DAP_STACKTRACE_RESPONSE, &DebugAdapterClient::OnDapStackTraceResponse, this);
    m_client.Unbind(wxEVT_DAP_SCOPES_RESPONSE, &DebugAdapterClient::OnDapScopesResponse, this);
    m_client.Unbind(wxEVT_DAP_VARIABLES_RESPONSE, &DebugAdapterClient::OnDapVariablesResponse, this);
    m_client.Unbind(
        wxEVT_DAP_SET_FUNCTION_BREAKPOINT_RESPONSE, &DebugAdapterClient::OnDapSetFunctionBreakpointResponse, this);
    m_client.Unbind(
        wxEVT_DAP_SET_SOURCE_BREAKPOINT_RESPONSE, &DebugAdapterClient::OnDapSetSourceBreakpointResponse, this);
    m_client.Unbind(wxEVT_DAP_LOG_EVENT, &DebugAdapterClient::OnDapLog, this);
    m_client.Unbind(wxEVT_DAP_BREAKPOINT_EVENT, &DebugAdapterClient::OnDapBreakpointEvent, this);
    m_client.Unbind(wxEVT_DAP_OUTPUT_EVENT, &DebugAdapterClient::OnDapOutputEvent, this);
    m_client.Unbind(wxEVT_DAP_MODULE_EVENT, &DebugAdapterClient::OnDapModuleEvent, this);
    EventNotifier::Get()->Unbind(wxEVT_NOTIFY_PAGE_CLOSING, &DebugAdapterClient::OnPageClosing, this);
}

void DebugAdapterClient::RegisterDebuggers()
{
    wxArrayString debuggers;
    debuggers.reserve(m_dap_store.GetEntries().size());
    for (const auto& entry : m_dap_store.GetEntries()) {
        debuggers.Add(entry.first);
    }
    DebuggerMgr::Get().RegisterDebuggers(m_shortName, debuggers);
}

void DebugAdapterClient::CreateToolBar(clToolBarGeneric* toolbar) { wxUnusedVar(toolbar); }

void DebugAdapterClient::CreatePluginMenu(wxMenu* pluginsMenu)
{
    wxUnusedVar(pluginsMenu);

    // Add an entry next to "GDB Debugger...", in the menu File > Preferences
    auto mb = m_mgr->GetMenuBar();
    CHECK_PTR_RET(mb);

    wxMenu* preferences_menu{nullptr};
    mb->FindItem(XRCID("debugger_settings"), &preferences_menu);
    CHECK_PTR_RET(preferences_menu);

    size_t position = 0;
    if (preferences_menu->FindChildItem(XRCID("debugger_settings"), &position)) {
        preferences_menu->Insert(position + 1, XRCID("lldb_settings"), _("Debug Adapter Client..."));
    }
}

void DebugAdapterClient::HookPopupMenu(wxMenu* menu, MenuType type)
{
    wxUnusedVar(type);
    wxUnusedVar(menu);
}

void DebugAdapterClient::ClearDebuggerMarker()
{
    IEditor::List_t editors;
    m_mgr->GetAllEditors(editors);

    for (auto editor : editors) {
        DAPTextView::ClearMarker(editor->GetCtrl());
    }
    ClearInlineValues();
}

void DebugAdapterClient::ClearInlineValues()
{
    if (m_stopped_file.empty()) {
        return;
    }
    auto editor = m_mgr->FindEditor(m_stopped_file);
    if (editor) {
        InlineValuesView::Clear(editor->GetCtrl());
    }
    m_stopped_file.clear();
}

void DebugAdapterClient::ShowInlineValues(dap::VariablesResponse* response)
{
    if (m_stopped_file.empty() || !m_client.CanInteract()) {
        return;
    }
    SourceScan::Variables_t variables;
    for (const auto& variable : response->variables) {
        variables.push_back({variable.name.ToStdString(wxConvUTF8), variable.value.ToStdString(wxConvUTF8)});
    }
    InlineValuesView::Show(m_mgr->FindEditor(m_stopped_file), m_stopped_line, variables);
}

void DebugAdapterClient::OnDebugConsoleExecute(clCommandEvent& event)
{
    CHECK_PTR_RET(m_debuggerPane);
    if (!m_client.IsConnected() || !m_client.CanInteract()) {
        GetOutputView()->GetDebugConsole()->AddResult(_("The program must be stopped in the debugger"), true);
        return;
    }

    const int frame_id = GetCurrentFrameId();
    m_client.EvaluateExpression(event.GetString(),
                                frame_id,
                                dap::EvaluateContext::REPL,
                                [this, frame_id](bool success, const wxString& result, const wxString&, int) {
                                    if (!m_debuggerPane) {
                                        return;
                                    }
                                    const wxString text =
                                        success || !result.empty() ? result : _("Could not evaluate this line");
                                    GetOutputView()->GetDebugConsole()->AddResult(text, !success);

                                    // the line could change a variable
                                    m_client.GetScopes(frame_id);
                                    UpdateWatches();
                                });
}

void DebugAdapterClient::RefreshBreakpointsView()
{
    if (GetBreakpointsView()) {
        GetBreakpointsView()->RefreshView(m_sessionBreakpoints);
    }

    // clear all breakpoint markers
    IEditor::List_t editors;
    m_mgr->GetAllEditors(editors);
    for (auto editor : editors) {
        editor->DeleteBreakpointMarkers();
        editor->GetCtrl()->MarkerDeleteAll(smt_bp_disabled);
    }

    // The debugger does not know the disabled breakpoints, but the user must be able to find them
    if (m_breakpointsHelper) {
        for (const auto& bp : m_breakpointsHelper->GetDisabledBreakpoints()) {
            if (auto editor = m_mgr->FindEditor(bp.file)) {
                editor->GetCtrl()->MarkerAdd(bp.lineno - 1, smt_bp_disabled);
            }
        }
    }

    // update the open editors with breakpoint markers
    for (const auto& bp : m_sessionBreakpoints.get_breakpoints()) {
        wxString path = NormaliseReceivedPath(bp.source.path);
        auto editor = m_mgr->FindEditor(path);
        if (!editor) {
            continue;
        }
        editor->SetBreakpointMarker(bp.line - 1);
    }
}

void DebugAdapterClient::OnEditorTextModified(wxStyledTextEvent& event)
{
    event.Skip();
    // The icons move with the text, so the breakpoints must do the same
    const int lines_added = event.GetLinesAdded();
    if (!m_breakpointsHelper || lines_added == 0 ||
        (event.GetModificationType() & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT)) == 0) {
        return;
    }

    IEditor::List_t editors;
    m_mgr->GetAllEditors(editors);
    for (IEditor* editor : editors) {
        wxStyledTextCtrl* ctrl = editor->GetCtrl();
        if (ctrl != event.GetEventObject()) {
            continue;
        }
        // The file is loaded again from the disk: all the text is deleted, and then added. Keep the lines
        const int length = ctrl->GetLength();
        if (length == 0 || ((event.GetModificationType() & wxSTC_MOD_INSERTTEXT) && length == event.GetLength())) {
            return;
        }
        const wxString path = editor->GetRemotePathOrLocal();
        const int line = ctrl->LineFromPosition(event.GetPosition());
        const bool is_line_start = ctrl->PositionFromLine(line) == event.GetPosition();
        m_breakpointsHelper->OnLinesChanged(path, line, is_line_start, lines_added);
        for (const auto& bp : m_sessionBreakpoints.get_breakpoints()) {
            if (NormaliseReceivedPath(bp.source.path) == path) {
                // Changes all the breakpoints of the file
                m_sessionBreakpoints.lines_changed(wxString(bp.source.path), line, is_line_start, lines_added);
                break;
            }
        }
        return;
    }
}

void DebugAdapterClient::OnDebugContinue(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    // call continue
    m_client.Continue();
    DAP_DEBUG() << "Sending 'continue' command" << endl;
}

void DebugAdapterClient::OnDebugStart(clDebugEvent& event)
{
    if (m_client.IsConnected()) {
        // already running - assume "continue"
        OnDebugContinue(event);
        return;
    }

    if (m_connecting) {
        // a session is starting
        return;
    }

    DAP_DEBUG() << "debug-start event is called for debugger:" << event.GetDebuggerName() << endl;

    if (!IsDebuggerOwnedByPlugin(event.GetDebuggerName())) {
        event.Skip();
        DAP_DEBUG() << "Not a dap debugger (" << event.GetDebuggerName() << ")" << endl;
        return;
    }

    // fetch the requested debugger details
    DapEntry dap_server;
    m_dap_store.Get(event.GetDebuggerName(), &dap_server);

    DAP_DEBUG() << "working directory is:" << ::wxGetCwd() << endl;

    // the following 4 variables are used for launching the debugger

    auto workspace = clWorkspaceManager::Get().GetWorkspace();
    if (!workspace) {
        return;
    }

    auto command = workspace->GetCommand();
    if (!command || command->argv.empty()) {
        return;
    }

    wxString working_directory = command->working_directory;
    wxString exepath = command->argv[0];
    command->argv.erase(command->argv.begin());
    wxString args = StringUtils::BuildCommandFromArray(command->argv);
    // "codelite-tools debug" of an AI: it can name the arguments, and another program of the project
    if (event.IsInLock() && !event.GetExecutableName().empty()) {
        exepath = event.GetExecutableName();
        args = event.GetArguments();
    } else if (event.IsInLock() && !event.GetArguments().empty()) {
        args = event.GetArguments();
    }
    clEnvList_t env = workspace->GetEnvironment();
    wxString ssh_account = workspace->IsRemote() ? workspace->GetSshAccount() : wxString{};

    // start the debugger
    DAP_DEBUG() << "Initializing debugger for executable:" << exepath << endl;
    if (event.IsInLock() && (!ssh_account.empty() || dap_server.GetConnectionString().CmpNoCase("stdio") != 0)) {
        // Another connection would have to cross the wall of the lock
        event.SetString("This debugger cannot run in the lock.");
        return;
    }
    if (!InitialiseSession(dap_server, exepath, args, working_directory, ssh_account, env)) {
        return;
    }
    m_session.in_lock = event.IsInLock();
    StartAndConnectToDapServer();
}

void DebugAdapterClient::OnDebugNext(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    DAP_DEBUG() << "-> Next" << endl;
    m_client.Next();
}

void DebugAdapterClient::OnDebugStop(clDebugEvent& event)
{
    // Also while the session is starting
    if (!m_connecting) {
        CHECK_IS_DAP_CONNECTED();
    }
    DAP_DEBUG() << "-> Stop" << endl;
    DoCleanup();
}

void DebugAdapterClient::OnDebugIsRunning(clDebugEvent& event)
{
    if (!m_connecting) {
        CHECK_IS_DAP_CONNECTED();
    }
    event.SetAnswer(true);
}

void DebugAdapterClient::OnDebugCanInteract(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    event.SetAnswer(m_client.IsConnected() && m_client.CanInteract());
}

void DebugAdapterClient::OnDebugInspect(clDebugEvent& event)
{
    const wxString what = event.GetString();
    if (what == "output") {
        if (m_program_output.empty()) {
            event.Skip();
            return;
        }
        event.SetAnswer(true);
        event.SetString(m_program_output);
        return;
    }
    CHECK_IS_DAP_CONNECTED();
    const int number = event.GetInt();
    event.SetInt(m_stop_count);
    if (!m_client.CanInteract()) {
        event.SetAnswer(false);
        event.SetString("running");
        return;
    }
    std::optional<wxString> text;
    if (what == "threads") {
        if (m_inspected.has_threads) {
            text = wxString();
            for (const auto& thread : m_inspected.threads) {
                *text << thread.id << (thread.id == m_client.GetActiveThreadId() ? " (current) " : " ") << thread.name
                      << "\n";
            }
        }
    } else if (what == "call-stack") {
        text = InspectCallStack(number);
    } else if (what == "variables") {
        text = InspectVariables(number);
    }
    event.SetAnswer(text.has_value());
    event.SetString(text.value_or(wxString()));
}

std::optional<wxString> DebugAdapterClient::InspectCallStack(int number)
{
    if (m_inspected.frames.empty()) {
        return std::nullopt;
    }
    if (number != wxNOT_FOUND) {
        if (number < 0 || number >= static_cast<int>(m_inspected.frames.size())) {
            return wxString("There is no such number. Use one of the call stack.");
        }
        const auto& frame = m_inspected.frames[number];
        if (m_inspected.frame != frame.id) {
            m_inspected.frame = frame.id;
            m_inspected.has_scopes = false;
            m_client.GetScopes(frame.id);
            if (!frame.source.path.empty()) {
                LoadFile(frame.source, frame.line - 1);
            }
        }
    }
    constexpr size_t kMaxFrames = 30;
    wxString text;
    for (size_t i = 0; i < m_inspected.frames.size() && i < kMaxFrames; ++i) {
        const auto& frame = m_inspected.frames[i];
        text << i << (frame.id == m_inspected.frame ? " (selected) " : " ") << frame.name;
        if (!frame.source.path.empty()) {
            text << " " << NormaliseReceivedPath(frame.source.path) << ":" << frame.line;
        }
        text << "\n";
    }
    if (m_inspected.frames.size() > kMaxFrames) {
        text << "(" << m_inspected.frames.size() - kMaxFrames << " more)\n";
    }
    return text;
}

std::optional<wxString> DebugAdapterClient::InspectChildren(int number, const wxString& indent)
{
    // The server gives its numbers to variables that it already showed, so an unknown number is only an error
    constexpr size_t kMaxVariables = 100;
    const auto known = m_inspected.variables.find(number);
    if (known == m_inspected.variables.end()) {
        if (m_inspected.asked.insert(number).second) {
            // The "console" context marks the answer as ours: the views do not use it
            m_client.GetChildrenVariables(number, dap::EvaluateContext::REPL, kMaxVariables);
        }
        return std::nullopt;
    }
    wxString text;
    for (const auto& variable : known->second) {
        // "None": gdb has only the parts of it
        const bool only_parts = variable.variablesReference > 0 && variable.value == "None";
        text << indent << variable.name << " = " << (only_parts ? wxString() : variable.value.Left(300));
        if (!variable.type.empty()) {
            text << " (" << variable.type.Left(120) << ")";
        }
        if (variable.variablesReference > 0) {
            text << " [parts: variables " << variable.variablesReference << "]";
        }
        text << "\n";
    }
    return text;
}

std::optional<wxString> DebugAdapterClient::InspectVariables(int number)
{
    if (number != wxNOT_FOUND) {
        bool known = m_inspected.variables.contains(number);
        for (const auto& [parent, children] : m_inspected.variables) {
            known = known || std::ranges::any_of(children, [number](const dap::Variable& variable) {
                        return variable.variablesReference == number;
                    });
        }
        if (!known || number <= 0) {
            return wxString("There is no such number now. The numbers change after each step: call variables again.");
        }
        const auto text = InspectChildren(number, {});
        return text && text->empty() ? wxString("It has no parts.") : text;
    }
    if (!m_inspected.has_scopes) {
        return std::nullopt;
    }
    wxString text;
    bool complete = true;
    for (const auto& scope : m_inspected.scopes) {
        const wxString name = scope.name.Lower();
        if (scope.variablesReference <= 0 || scope.expensive || name.Contains("register") || name.Contains("global")) {
            continue;
        }
        const auto children = InspectChildren(scope.variablesReference, "  ");
        complete = complete && children;
        text << scope.name << ":\n" << children.value_or(wxString());
    }
    if (!complete) {
        return std::nullopt;
    }
    return text.empty() ? wxString("There are no local variables here.") : text;
}

void DebugAdapterClient::OnDebugStepIn(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    m_client.StepIn();
    DAP_DEBUG() << "-> StopIn" << endl;
}

void DebugAdapterClient::OnDebugStepOut(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    m_client.StepOut();
    DAP_DEBUG() << "-> StopOut" << endl;
}

void DebugAdapterClient::RestoreUI()
{
    // Save current perspective before destroying the session
    if (m_isPerspectiveLoaded) {
        m_mgr->SavePerspective("DAP");

        // Restore the old perspective
        m_mgr->LoadPerspective("Default");
        m_isPerspectiveLoaded = false;
    }

    HideDebuggerUI();
}

void DebugAdapterClient::LoadPerspective()
{
    // Save the current perspective we start debugging
    m_mgr->SavePerspective("Default");

    // Hide all the panes
    auto& panes = m_mgr->GetDockingManager()->GetAllPanes();
    for (size_t i = 0; i < panes.size(); ++i) {
        auto& pane = panes[i];
        if (pane.dock_direction != wxAUI_DOCK_CENTER) {
            pane.Hide();
        }
    }

    m_mgr->LoadPerspective("DAP");
    m_isPerspectiveLoaded = true;

    // Make sure that all the panes are visible
    ShowPane(DAP_DEBUGGER_PANE, true);

    // Hide the output pane
    wxAuiPaneInfo& pi = m_mgr->GetDockingManager()->GetPane("Output View");
    if (pi.IsOk() && pi.IsShown()) {
        pi.Hide();
    }
    m_mgr->GetDockingManager()->Update();
    ShowScriptTerminal(); // the program can ask for input
}

void DebugAdapterClient::ShowScriptTerminal()
{
#ifdef __linux__
    // On other systems, the terminal is a window of its own
    if (m_script_terminal.IsValid()) {
        m_mgr->ShowOutputPane(TERMINAL_TAB);
    }
#endif
}

void DebugAdapterClient::ShowPane(const wxString& paneName, bool show)
{
    wxAuiPaneInfo& pi = m_mgr->GetDockingManager()->GetPane(paneName);
    if (pi.IsOk()) {
        if (show) {
            if (!pi.IsShown()) {
                pi.Show();
            }
        } else {
            if (pi.IsShown()) {
                pi.Hide();
            }
        }
    }
}

void DebugAdapterClient::HideDebuggerUI()
{
    // Destroy the callstack window
    if (m_debuggerPane) {
        wxAuiPaneInfo& pi = m_mgr->GetDockingManager()->GetPane(DAP_DEBUGGER_PANE);
        if (pi.IsOk()) {
            m_mgr->GetDockingManager()->DetachPane(m_debuggerPane);
        }
        m_debuggerPane->Destroy();
        m_debuggerPane = nullptr;
    }

    if (m_textView) {
        int index = m_mgr->GetMainNotebook()->FindPage(m_textView);
        if (index != wxNOT_FOUND) {
            m_mgr->GetMainNotebook()->RemovePage(index, false);
        }
        m_textView->Destroy();
        m_textView = nullptr;
    }

    DestroyTooltip();
    ClearDebuggerMarker();
    m_mgr->GetDockingManager()->Update();
    EventNotifier::Get()->TopFrame()->PostSizeEvent();
}

void DebugAdapterClient::InitializeUI()
{
    wxWindow* parent = m_mgr->GetDockingManager()->GetManagedWindow();
    if (!m_debuggerPane) {
        m_debuggerPane = new DAPDebuggerPane(parent, this);
        GetOutputView()->GetDebugConsole()->Bind(
            wxEVT_DEBUG_CONSOLE_EXECUTE, &DebugAdapterClient::OnDebugConsoleExecute, this);
        m_mgr->GetDockingManager()->AddPane(m_debuggerPane,
                                            wxAuiPaneInfo()
                                                .MinSize(300, 300)
                                                .Bottom()
                                                .Layer(1)
                                                .Position(1)
                                                .CloseButton(false)
                                                .CaptionVisible(false)
                                                .Caption(DAP_DEBUGGER_PANE)
                                                .Name(DAP_DEBUGGER_PANE));
    }

    if (!m_textView) {
        m_textView = new DAPTextView(m_mgr->GetMainNotebook());
        m_mgr->AddEditorPage(m_textView, _("Debug Adapter Client"));
    }
}

void DebugAdapterClient::DoCleanup()
{
    StopConnecting();
    m_client.Reset();
    ClearDebuggerMarker();
    StopProcess();
    m_session.Clear();
    m_terminal_helper.Terminate();
    m_sessionBreakpoints.clear();
    m_breakpointsHelper.reset();

    // clear all breakpoint markers
    IEditor::List_t editors;
    m_mgr->GetAllEditors(editors);
    for (auto editor : editors) {
        editor->DeleteBreakpointMarkers();
    }

    clDebuggerBreakpoint::Vec_t all_bps;
    m_mgr->GetAllBreakpoints(all_bps);

    for (const auto& bp : all_bps) {
        // The other types already have their own marker
        if (bp.file.empty() || !bp.is_enabled || bp.bp_type != BP_type_break) {
            continue;
        }

        auto editor = m_mgr->FindEditor(bp.file);
        if (!editor) {
            continue;
        }
        editor->SetBreakpointMarker(bp.lineno - 1);
    }
}

void DebugAdapterClient::OnWorkspaceClosed(clWorkspaceEvent& event)
{
    event.Skip();
    DoCleanup();
}

void DebugAdapterClient::OnWorkspaceLoaded(clWorkspaceEvent& event) { event.Skip(); }

void DebugAdapterClient::OnToggleInterrupt(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    event.Skip();
    m_client.Pause();
}

void DebugAdapterClient::OnBuildStarting(clBuildEvent& event)
{
    if (m_client.IsConnected()) {
        // lldb session is active, prompt the user
        if (::wxMessageBox(_("A debug session is running\nCancel debug session and continue building?"),
                           DAP_MESSAGE_BOX_TITLE,
                           wxICON_QUESTION | wxYES_NO | wxNO_DEFAULT | wxCENTER) == wxYES) {
            clDebugEvent dummy;
            OnDebugStop(dummy);
            event.Skip();
        } else {
            // do nothing - this will cancel the build
        }

    } else {
        event.Skip();
    }
}

void DebugAdapterClient::OnAddWatch(wxCommandEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    // FIXME
}

void DebugAdapterClient::OnSettings(wxCommandEvent& event)
{
    event.Skip();
    clDapSettingsStore store = m_dap_store;
    DapDebuggerSettingsDlg dlg(EventNotifier::Get()->TopFrame(), store);
    if (dlg.ShowModal() != wxID_OK) {
        return;
    }
    m_dap_store = store;
    m_dap_store.Save(get_dap_settings_file());

    // refresh the list of debuggers we are registering by this plugin
    RegisterDebuggers();
}

void DebugAdapterClient::OnInitDone(wxCommandEvent& event)
{
    event.Skip();
    if (!m_dap_store.empty()) {
        return;
    }
    // this seems like a good time to scan for available debuggers
    DapLocator locator;
    std::vector<DapEntry> entries;
    if (locator.Locate(&entries) > 0) {
        m_dap_store.Set(entries);
        m_dap_store.Save(get_dap_settings_file());
        DAP_SYSTEM() << "Found and configured" << entries.size() << "dap servers" << endl;
        RegisterDebuggers();
    }
}

void DebugAdapterClient::OnDebugTooltip(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    DestroyTooltip();

    wxString word = event.GetString();
    int frame_id = GetThreadsView()->GetCurrentFrameId();

    m_client.EvaluateExpression(
        word,
        frame_id,
        dap::EvaluateContext::HOVER,
        [this, word](bool success, const wxString& result, const wxString& type, int variablesReference) {
            if (!success) {
                m_mgr->SetStatusMessage(_("Failed to evaluate expression: ") + word);
                return;
            }

            auto editor = m_mgr->GetActiveEditor();
            CHECK_PTR_RET(editor);
            m_tooltip = new DAPTooltip(&m_client, word, result, type, variablesReference);
            m_tooltip->Move(::wxGetMousePosition());
            m_tooltip->Show();
        });
}

void DebugAdapterClient::OnDestroyTip(clCommandEvent& event)
{
    event.Skip();
    DestroyTooltip();
}

bool DebugAdapterClient::FindDebugpy()
{
    std::vector<DapEntry> entries;
    DapLocator locator;
    locator.Locate(&entries);
    for (const auto& entry : entries) {
        if (entry.GetName() == "debugpy") {
            m_dap_store.Set(entry);
            m_dap_store.Save(get_dap_settings_file());
            RegisterDebuggers();
            return true;
        }
    }
    return false;
}

void DebugAdapterClient::OnDebugQuickDebug(clDebugEvent& event)
{
    // debugpy could be installed after the first start of CodeLite
    if (event.GetDebuggerName() == "debugpy" && !IsDebuggerOwnedByPlugin("debugpy")) {
        FindDebugpy();
    }

    if (!IsDebuggerOwnedByPlugin(event.GetDebuggerName())) {
        event.Skip();
        return;
    }

    // ours to handle
    event.Skip(false);
    if (m_connecting) {
        // a session is starting
        return;
    }
    wxString exe_to_debug = event.GetExecutableName();
    const wxString& working_dir = event.GetWorkingDirectory();
    const wxString& args = event.GetArguments();

    wxFileName fnExepath(exe_to_debug);
    if (fnExepath.IsRelative()) {
        wxString cwd;
        if (clFileSystemWorkspace::Get().IsOpen()) {
            cwd = clFileSystemWorkspace::Get().GetDir();
        }
        fnExepath.MakeAbsolute(cwd);
    }

#ifdef __WXMSW__
    if (event.GetDebuggerName() != "debugpy") { // that one gets a ".py" file
        fnExepath.SetExt("exe");
    }
#endif

    exe_to_debug = fnExepath.GetFullPath();

    // fetch the requested debugger details
    DapEntry dap_server;
    m_dap_store.Get(event.GetDebuggerName(), &dap_server);

    const bool is_locked_python = event.GetDebuggerName() == "debugpy" && event.IsInLock();
    if (is_locked_python) {
        // An AI started it: the adapter talks over its input and output, so nothing crosses the wall of the lock. It
        // starts the program itself
        if (event.GetString().empty() || !clPython::HasDebugger()) {
            return;
        }
        dap_server.SetCommand("\"" + event.GetString() + "\" \"" + clPython::GetDebuggerFolder() +
                              "/debugpy/adapter\"");
        dap_server.SetConnectionString("stdio");
        dap_server.SetLaunchType(DapLaunchType::LAUNCH);
    } else if (event.GetDebuggerName() == "debugpy") {
        // GetString(): the Python of the project. GetStartupCommands(): a test to run instead of the file
        wxString command = dap_server.GetCommand(false);
        const int where = command.Find(" -m debugpy");
        if (where != wxNOT_FOUND && !event.GetString().empty()) {
            command = "\"" + event.GetString() + "\"" + command.Mid(where);
        }
        if (!event.GetStartupCommands().empty()) {
            if (command.Replace("\"$(CurrentFileFullPath)\"", event.GetStartupCommands()) == 0) {
                command.Replace("$(CurrentFileFullPath)", event.GetStartupCommands());
            }
        }
        dap_server.SetCommand(command);
    }

    auto env = PrepareEnvForFileSystemWorkspace(dap_server, !event.IsSSHDebugging());
    for (const wxString& variable : event.GetEnvironment()) {
        env.push_back({variable.BeforeFirst('='), variable.AfterFirst('=')});
    }
    if (!InitialiseSession(dap_server, exe_to_debug, args, working_dir, event.GetSshAccount(), env)) {
        return;
    }
    m_session.break_at_main = event.IsBreakAtMain();
    m_session.in_lock = is_locked_python;
#ifndef __WXMSW__
    m_session.run_script = !m_session.in_lock && m_session.IsDebugpy() && !m_session.debug_over_ssh &&
                           fnExepath.GetExt().CmpNoCase("py") == 0;
#else
    m_session.run_script = false; // there is no /bin/sh, see StartSocketDap()
#endif
    StartAndConnectToDapServer();
}

void DebugAdapterClient::OnDebugCoreFile(clDebugEvent& event)
{
    // FIXME
    event.Skip();
}

void DebugAdapterClient::OnDebugAttachToProcess(clDebugEvent& event)
{
    // FIXME
    event.Skip();
}

void DebugAdapterClient::OnDebugDeleteAllBreakpoints(clDebugEvent& event)
{
    event.Skip();
    // FIXME
}

void DebugAdapterClient::OnDebugDisableAllBreakpoints(clDebugEvent& event) { event.Skip(); }

void DebugAdapterClient::OnDebugEnableAllBreakpoints(clDebugEvent& event) { event.Skip(); }

void DebugAdapterClient::OnDebugVOID(clDebugEvent& event) { CHECK_IS_DAP_CONNECTED(); }

void DebugAdapterClient::OnDebugNextInst(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    m_client.Next(wxNOT_FOUND, true, dap::SteppingGranularity::INSTRUCTION);
}

void DebugAdapterClient::OnDebugShowCursor(clDebugEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    // FIXME
}

/// --------------------------------------------------------------------------
/// dap events starting here
/// --------------------------------------------------------------------------

void DebugAdapterClient::OnDapExited(DAPEvent& event)
{
    event.Skip();
    DAP_DEBUG() << "dap-server exited" << endl;
    if (!m_breakpointsHelper && !m_dap_server) {
        // This message arrived after the end of the session
        return;
    }
    DoCleanup();
}

void DebugAdapterClient::OnDapLostConnection(DAPEvent& event)
{
    event.Skip();
    if (m_client.IsConnected() || !m_breakpointsHelper) {
        // The connection of an older session
        return;
    }
    DAP_WARNING() << "Lost the connection to the dap-server" << endl;
    DoCleanup();
}

void DebugAdapterClient::OnDapLog(DAPEvent& event)
{
    event.Skip();
    DAP_DEBUG() << event.GetString() << endl;
}

void DebugAdapterClient::OnDapOutputEvent(DAPEvent& event)
{
    if (const auto* output = event.GetDapEvent()->As<dap::OutputEvent>();
        output && output->category != "telemetry" && output->category != "console") {
        constexpr size_t kMaxOutput = 100000;
        m_program_output << output->output;
        if (m_program_output.length() > kMaxOutput) {
            m_program_output = m_program_output.Right(kMaxOutput / 2);
        }
    }
    if (GetOutputView()) {
        GetOutputView()->AddEvent(event.GetDapEvent()->As<dap::OutputEvent>());
    }
}

void DebugAdapterClient::OnDapModuleEvent(DAPEvent& event)
{
    CHECK_IS_DAP_CONNECTED();
    if (GetOutputView()) {
        GetOutputView()->AddEvent(event.GetDapEvent()->As<dap::ModuleEvent>());
    }
}

void DebugAdapterClient::OnDapLaunchResponse(DAPEvent& event)
{
    // Check that the debugee was started successfully
    dap::LaunchResponse* resp = event.GetDapResponse()->As<dap::LaunchResponse>();

    if (resp && !resp->success) {
        // launch failed!
        wxMessageBox("Failed to launch debuggee: " + resp->message,
                     DAP_MESSAGE_BOX_TITLE,
                     wxICON_ERROR | wxOK | wxOK_DEFAULT | wxCENTRE);
        CallAfter(&DebugAdapterClient::DoCleanup);
    }
}

void DebugAdapterClient::OnDapInitializeResponse(DAPEvent& event)
{
    if (m_session.working_directory.empty() && m_session.dap_server.GetLaunchType() == DapLaunchType::LAUNCH) {
        // ensure we have a working directory
        m_session.working_directory =
            clWorkspaceManager::Get().IsWorkspaceOpened()
                ? wxFileName(clWorkspaceManager::Get().GetWorkspace()->GetFileName()).GetPath(wxPATH_UNIX)
                : ::wxGetCwd();
    }

    DAP_DEBUG() << "got initialize response" << endl;
    DAP_DEBUG() << "Starting debugger for command:" << endl;
    DAP_DEBUG() << m_session.command << endl;
    DAP_DEBUG() << "working directory:" << m_session.working_directory << endl;

    // FIXME: apply the environment here
    DAP_DEBUG() << "Calling Launch() with command:" << m_session.command << endl;
    if (m_session.dap_server.GetLaunchType() == DapLaunchType::LAUNCH) {
        auto v = m_session.command;
        dap::LaunchRequestArguments launch_args;
        launch_args.program = v.empty() ? wxString{} : v[0];
        if (!v.empty()) {
            v.erase(v.begin());
        }
        launch_args.args = v;
        launch_args.cwd = m_session.working_directory;
        if (m_session.in_lock) {
            // The lock has made the environment. Another one here would replace it, with all variables of the user
            launch_args.env.format = dap::EnvFormat::NONE;
        } else {
            launch_args.env = m_session.MakeEnvironment();
        }
        m_client.Launch(std::move(launch_args));

    } else {
        auto v = m_session.command;
        v.erase(v.begin()); // remove the exe and pass just the arguments
        m_client.Attach(m_session.m_pid, v);
    }
}

/// DAP server responded to our `initialize` request
void DebugAdapterClient::OnDapInitializedEvent(DAPEvent& event)
{
    // place a single breakpoint on main
    m_session.need_to_set_breakpoints = true;
    if (m_session.break_at_main) {
        dap::FunctionBreakpoint main_bp{"main"};
        m_client.SetFunctionBreakpoints({main_bp});
    }

    if (m_breakpointsHelper) {
        m_breakpointsHelper->ApplyBreakpoints(wxEmptyString);
    }
    // place all breakpoints
    m_client.ConfigurationDone();
}

void DebugAdapterClient::OnDapStoppedEvent(DAPEvent& event)
{
    // raise CodeLite
    EventNotifier::Get()->TopFrame()->Raise();
    m_inspected = {};
    ++m_stop_count;

    // got stopped event
    if (m_session.need_to_set_breakpoints) {
        if (m_breakpointsHelper) {
            m_breakpointsHelper->ApplyBreakpoints(wxEmptyString);
        }
        m_session.need_to_set_breakpoints = false;
    }

    DAP_DEBUG() << " *** DAP Stopped Event *** " << endl;
    dap::StoppedEvent* stopped_data = event.GetDapEvent()->As<dap::StoppedEvent>();
    if (stopped_data) {
        m_client.GetThreads();
    }

    // update watches if needed
    UpdateWatches();
}

void DebugAdapterClient::OnDapThreadsResponse(DAPEvent& event)
{
    CHECK_PTR_RET(GetThreadsView());

    auto response = event.GetDapResponse()->As<dap::ThreadsResponse>();
    CHECK_PTR_RET(response);

    m_inspected.threads = response->threads;
    m_inspected.has_threads = true;
    GetThreadsView()->UpdateThreads(m_client.GetActiveThreadId(), response);

    // get the frames for the active thread
    m_client.GetFrames();
}

void DebugAdapterClient::OnDapStackTraceResponse(DAPEvent& event)
{
    CHECK_PTR_RET(GetThreadsView());

    auto response = event.GetDapResponse()->As<dap::StackTraceResponse>();
    CHECK_PTR_RET(response);

    GetThreadsView()->UpdateFrames(response->refId, response);
    if (!response->stackFrames.empty()) {
        auto frame = response->stackFrames[0];
        LoadFile(frame.source, frame.line - 1);
        m_inspected.frames = response->stackFrames;
        m_inspected.frame = frame.id;
        m_inspected.has_scopes = false;

        // ask the scopes for the first frame
        m_client.GetScopes(frame.id);
    }
}

void DebugAdapterClient::OnDapScopesResponse(DAPEvent& event)
{
    auto response = event.GetDapResponse()->As<dap::ScopesResponse>();
    CHECK_PTR_RET(response);
    CHECK_PTR_RET(GetThreadsView());

    if (!response->success) {
        DAP_DEBUG() << "failed to retrieve scopes." << response->message << endl;
        return;
    }
    GetThreadsView()->UpdateScopes(response->refId, response);
    m_inspected.frame = response->refId;
    m_inspected.scopes = response->scopes;
    m_inspected.has_scopes = true;

    // The first scope has the local variables. The "clipboard" context marks the answer as ours
    if (InlineValuesView::IsEnabled() && !response->scopes.empty()) {
        constexpr size_t MAX_VARIABLES = 200;
        m_client.GetChildrenVariables(
            response->scopes[0].variablesReference, dap::EvaluateContext::CLIPBOARD, MAX_VARIABLES);
    }
}

void DebugAdapterClient::OnDapVariablesResponse(DAPEvent& event)
{
    auto response = event.GetDapResponse()->As<dap::VariablesResponse>();
    CHECK_PTR_RET(response);
    CHECK_PTR_RET(GetThreadsView());
    switch (response->context) {
    case dap::EvaluateContext::REPL:
        m_inspected.variables[response->refId] = response->variables;
        if (!response->success) {
            // For example gdb 15 cannot show any local variable of a function that has a std::stringstream
            dap::Variable error;
            error.name = "(the debugger cannot show these variables)";
            error.value = response->message;
            m_inspected.variables[response->refId] = {error};
        }
        break;
    case dap::EvaluateContext::HOVER:
        if (m_tooltip) {
            m_tooltip->UpdateChildren(response->refId, response);
        }
        break;
    case dap::EvaluateContext::WATCH:
        // update the watches view
        if (GetWatchesView()) {
            GetWatchesView()->UpdateChildren(response->refId, response);
        }
        break;
    case dap::EvaluateContext::CLIPBOARD:
        ShowInlineValues(response);
        break;
    default:
        // assume its the variables view
        GetThreadsView()->UpdateVariables(response->refId, response);
        break;
    }
}

void DebugAdapterClient::OnDapSetFunctionBreakpointResponse(DAPEvent& event)
{
    auto resp = event.GetDapResponse()->As<dap::SetFunctionBreakpointsResponse>();
    CHECK_PTR_RET(resp);
    m_sessionBreakpoints.delete_by_paths(resp->breakpoints);

    for (const auto& bp : resp->breakpoints) {
        m_sessionBreakpoints.update_or_insert(bp);
    }
    RefreshBreakpointsView();
}

void DebugAdapterClient::OnDapSetSourceBreakpointResponse(DAPEvent& event)
{
    auto resp = event.GetDapResponse()->As<dap::SetBreakpointsResponse>();
    CHECK_PTR_RET(resp);

    auto req = event.GetOriginatingRequest();
    CHECK_PTR_RET(req);

    auto set_bp_req = req->As<dap::SetBreakpointsRequest>();
    CHECK_PTR_RET(set_bp_req);

    // delete all breakpoints associated with the reported file
    // in some cases, the DAP server does not report back a file
    // so we use the originating request path instead
    DAP_DEBUG() << "Deleting session breakpoints for file:"
                << (resp->originSource.empty() ? set_bp_req->arguments.source.path : resp->originSource) << endl;
    m_sessionBreakpoints.delete_by_path(resp->originSource);

    for (auto bp : resp->breakpoints) {
        if (bp.source.path.empty()) {
            bp.source.path = set_bp_req->arguments.source.path;
        }
        m_sessionBreakpoints.update_or_insert(bp);
    }
    RefreshBreakpointsView();
}

void DebugAdapterClient::OnDapBreakpointEvent(DAPEvent& event)
{
    auto event_data = event.GetDapEvent()->As<dap::BreakpointEvent>();
    CHECK_PTR_RET(event_data);
    CHECK_PTR_RET(GetBreakpointsView());
    // check the event reason
    auto bp = event_data->breakpoint;

    // load the current bp before we modify it
    dap::Breakpoint before_bp;
    m_sessionBreakpoints.find_by_id(bp.id, &before_bp);
    m_sessionBreakpoints.delete_by_id(bp.id);
    if (event_data->reason != "removed") {
        if (bp.source.path.empty()) {
            bp.source.path = before_bp.source.path;
        }
        m_sessionBreakpoints.update_or_insert(bp);
    }
    RefreshBreakpointsView();
}

void DebugAdapterClient::OnDapRunInTerminal(DAPEvent& event)
{
    auto request = event.GetDapRequest()->As<dap::RunInTerminalRequest>();
    CHECK_PTR_RET(request);

    DAP_INFO() << "Received RunInTerminal request: " << request->arguments.args << endl;
    // The debugger is in the lock, so nothing that it asks for may start outside of it
    int process_id =
        m_session.in_lock ? wxNOT_FOUND : m_terminal_helper.RunProcess(request->arguments.args, wxEmptyString, {});
    // send the response back to the dap server
    auto response = m_client.MakeRequest<dap::RunInTerminalResponse>();
    DAP_INFO() << "RunInTerminal process ID:" << process_id << endl;
    response->request_seq = request->seq;
    if (process_id == wxNOT_FOUND) {
        response->success = false;
        response->processId = 0;
    } else {
        response->success = true;
        response->processId = process_id;
    }
    m_client.SendResponse(*response);
    wxDELETE(response);
}

/// --------------------------------------------------------------------------
/// dap events stops here
/// --------------------------------------------------------------------------

void DebugAdapterClient::UpdateWatches()
{
    if (!m_client.IsConnected()) {
        return;
    }

    CHECK_PTR_RET(GetWatchesView());
    GetWatchesView()->Update(GetThreadsView()->GetCurrentFrameId());
}

/// Write a script that starts debugpy in the working directory, with the arguments and the environment of the user, and
/// with a terminal as its input and output. Return the command that runs it
wxString DebugAdapterClient::CreateScriptCommand()
{
    m_script_terminal.Clear();
    m_script_terminal.Launch(clDebuggerTerminalPOSIX::MakeExeTitle(m_session.command[0], wxEmptyString));
    if (!m_script_terminal.IsValid()) {
        DAP_WARNING() << "Could not start a terminal for the Python file" << endl;
    }

    const wxString file = wxString::FromUTF8(ShellText::Quote(m_session.command[0].ToStdString(wxConvUTF8)));
    wxString command = m_session.dap_server.GetCommand(false);
    command.Replace("\"$(CurrentFileFullPath)\"", "$(CurrentFileFullPath)");
    const int where = command.Find("$(CurrentFileFullPath)");
    if (where == wxNOT_FOUND) {
        command = ReplacePlaceholders(command) + " " + file;
    } else {
        const wxString suffix = command.Mid(where + wxString("$(CurrentFileFullPath)").length());
        command = ReplacePlaceholders(command.Mid(0, where)) + file + ReplacePlaceholders(suffix);
    }
    for (size_t i = 1; i < m_session.command.size(); ++i) {
        command << " " << wxString::FromUTF8(ShellText::Quote(m_session.command[i].ToStdString(wxConvUTF8)));
    }

    ShellText::Environment_t env;
    for (const auto& [name, value] : m_session.environment) {
        env.push_back({name.ToStdString(wxConvUTF8), value.ToStdString(wxConvUTF8)});
    }
    const std::string script = ShellText::BuildScript(env,
                                                      m_session.working_directory.ToStdString(wxConvUTF8),
                                                      command.ToStdString(wxConvUTF8),
                                                      m_script_terminal.GetTty().ToStdString(wxConvUTF8));

    wxFileName fn(clStandardPaths::Get().GetUserDataDir(), "debug-python.sh");
    fn.AppendDir("run");
    fn.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    if (!FileUtils::WriteFileContent(fn, wxString::FromUTF8(script))) {
        return wxEmptyString;
    }
    fn.SetPermissions(wxPOSIX_USER_READ | wxPOSIX_USER_WRITE); // it holds the environment of the user
    return "/bin/sh \"" + fn.GetFullPath() + "\"";
}

bool DebugAdapterClient::StartSocketDap()
{
    m_dap_server.reset();
    const DapEntry& dap_server = m_session.dap_server;
    wxString command = m_session.run_script ? CreateScriptCommand()
                                            : ReplacePlaceholders(dap_server.GetCommand(m_session.debug_over_ssh));
    if (command.empty()) {
        return false;
    }

    DAP_DEBUG() << "starting dap with command:" << command << endl;

    if (m_session.debug_over_ssh) {
        // launch ssh process
        auto env_list = BuildEnvFromString(dap_server.GetEnvironment());
        m_dap_server.reset(new DapProcess(
            ::CreateAsyncProcess(this,
                                 command,
                                 IProcessCreateDefault | IProcessCreateSSH | IProcessWrapInShell | IProcessNoPty,
                                 wxEmptyString,
                                 &env_list,
                                 m_session.ssh_account.GetAccountName())));
    } else {
        // launch local process
        EnvSetter env; // apply CodeLite env variables
        auto env_list = ResolveEnvList(dap_server.GetEnvironment());
        size_t flags = IProcessNoRedirect | IProcessWrapInShell | IProcessCreateWithHiddenConsole | IProcessNoPty;
        wxString folder;
#ifdef __WXMSW__
        // There is no script and no terminal of the Debug tab here: the program gets a window of its own, and its
        // folder and arguments are given directly
        if (m_session.IsDebugpy() && m_session.dap_server.GetConnectionString() != "stdio") {
            flags = IProcessNoRedirect | IProcessWrapInShell | IProcessCreateConsole | IProcessNoPty;
            folder = m_session.working_directory;
            // The environment of the session: the folder of the debugger (PYTHONPATH) and the run configuration
            env_list.insert(env_list.end(), m_session.environment.begin(), m_session.environment.end());
            // A path with a space must stay one word
            command = dap_server.GetCommand(false);
            command.Replace("\"$(CurrentFileFullPath)\"", "$(CurrentFileFullPath)");
            command.Replace("$(CurrentFileFullPath)", "\"$(CurrentFileFullPath)\"");
            command = ReplacePlaceholders(command);
            for (size_t i = 1; i < m_session.command.size(); ++i) {
                command << " \"" << m_session.command[i] << "\"";
            }
        }
#endif
        m_dap_server.reset(new DapProcess(::CreateAsyncProcess(this, command, flags, folder, &env_list)));
#ifdef __WXMSW__
        // The window of the Python program stays open after the program ends
        if ((flags & IProcessCreateConsole) && m_dap_server->IsOk()) {
            clWindowsTools::HoldConsole(m_dap_server->GetPid());
        }
#endif
    }
    return m_dap_server->IsOk();
}

dap::Transport* DebugAdapterClient::StartStdioDap()
{
    m_dap_server.reset();
    const DapEntry& dap_server = m_session.dap_server;
    wxString command = ReplacePlaceholders(dap_server.GetCommand(m_session.debug_over_ssh));

    DAP_DEBUG() << "starting dap with command:" << command << endl;

    auto transport = new StdioTransport();

    if (m_session.debug_over_ssh) {
        // launch ssh process
        auto env_list = BuildEnvFromString(dap_server.GetEnvironment());
        m_dap_server.reset(new DapProcess(
            ::CreateAsyncProcess(this,
                                 command,
                                 IProcessCreateDefault | IProcessCreateSSH | IProcessWrapInShell | IProcessNoPty,
                                 wxEmptyString,
                                 &env_list,
                                 m_session.ssh_account.GetAccountName())));
    } else {
        // launch local process
        EnvSetter env; // apply CodeLite env variables
        auto env_list = ResolveEnvList(dap_server.GetEnvironment());
        if (m_session.in_lock) {
            wxArrayString args = StringUtils::BuildArgv(command);
            const wxArrayString before = args;
            wxString why;
            const bool ok =
                clProcessLock::Apply(args, m_session.working_directory, clProcessLock::Purpose::kDebug, why);
            // Without a change there is no lock
            m_dap_server.reset(new DapProcess(
                ok && args != before
                    ? ::CreateAsyncProcess(this, args, IProcessStderrEvent | IProcessNoPty, wxEmptyString)
                    : nullptr));
        } else {
            m_dap_server.reset(new DapProcess(::CreateAsyncProcess(
                this,
                command,
                IProcessWrapInShell | IProcessStderrEvent | IProcessCreateWithHiddenConsole | IProcessNoPty,
                wxEmptyString,
                &env_list)));
        }
    }

    transport->SetProcess(m_dap_server);
    if (!m_dap_server->IsOk()) {
        m_dap_server.reset();
        wxDELETE(transport);
        return nullptr;
    }
    return transport;
}

bool DebugAdapterClient::InitialiseSession(const DapEntry& dap_server,
                                           const wxString& exepath,
                                           const wxString& args,
                                           const wxString& working_directory,
                                           const wxString& ssh_account,
                                           const clEnvList_t& env)
{
    m_session.Clear();
    m_session.dap_server = dap_server;
    wxArrayString command_array = StringUtils::BuildArgv(args);
    command_array.Insert(exepath, 0);
    m_session.command = {command_array.begin(), command_array.end()};
    m_session.debug_over_ssh = !ssh_account.empty();

    if (!m_session.debug_over_ssh) {
        // only add the working directory if it exists
        if (wxFileName::DirExists(working_directory)) {
            m_session.working_directory = working_directory;
        }
    } else {
        m_session.working_directory = working_directory;
    }
    m_session.environment = env;

#if USE_SFTP
    if (m_session.debug_over_ssh) {
        m_session.ssh_account = SSHAccountInfo::LoadAccount(ssh_account);
        if (m_session.ssh_account.GetAccountName().empty()) {
            DAP_ERROR() << "failed to load ssh account:" << ssh_account << endl;
            m_session.Clear();
            return false;
        }
    }
#endif

    return true;
}

void DebugAdapterClient::StartAndConnectToDapServer()
{
    m_script_terminal.Clear(); // only a session that debugs a Python file has one
    m_client.Reset();
    m_dap_server.reset();

    DAP_DEBUG() << "Connecting to dap-server:" << m_session.dap_server.GetName() << endl;
    DAP_DEBUG() << "exepath:" << m_session.command << endl;
    DAP_DEBUG() << "working_directory:" << m_session.working_directory << endl;
    DAP_DEBUG() << "env:" << to_string_array(m_session.environment) << endl;

    dap::Transport* transport = nullptr;
    if (m_session.dap_server.GetConnectionString().CmpNoCase("stdio") == 0) {
        // start the dap server (for the current session)
        transport = StartStdioDap();
        if (transport == nullptr) {
            return;
        }
    } else {
        // start the dap server (for the current session)
        if (!StartSocketDap()) {
            DAP_WARNING() << "Failed to start dap server" << endl;
            return;
        }
        DAP_DEBUG() << "dap server started!" << endl;
        DAP_DEBUG() << "Connecting to dap server:" << m_session.dap_server.GetConnectionString() << endl;
        // The server needs some time to start (debugpy: a second or more). Do not block the UI, see OnConnectTimer()
        m_connecting = std::make_unique<dap::TcpTransport>();
        m_connect_time.Start();
        m_connect_timer.Start(kConnectRetryMs);
        return;
    }
    StartSession(transport);
}

void DebugAdapterClient::StopConnecting()
{
    m_connect_timer.Stop();
    m_connecting.reset();
}

void DebugAdapterClient::OnConnectTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (!m_connecting) {
        m_connect_timer.Stop();
        return;
    }

    if (m_connecting->TryConnect(m_session.dap_server.GetConnectionString())) {
        DAP_DEBUG() << "Success" << endl;
        m_connect_timer.Stop();
        StartSession(m_connecting.release());
        return;
    }

    if (m_connect_time.Time() > kConnectTimeoutMs) {
        DoCleanup();
        clMessageBox(
            "Failed to connect to DAP server using socket", DAP_MESSAGE_BOX_TITLE, wxICON_ERROR | wxOK | wxCENTRE);
    }
}

void DebugAdapterClient::StartSession(dap::Transport* transport)
{
    // The old one gives its breakpoints back, so this must be first
    m_breakpointsHelper.reset();
    m_breakpointsHelper = std::make_unique<BreakpointsHelper>(m_client, m_session);

    // Notify about debug start event
    // + load the UI
    InitializeUI();
    LoadPerspective();

    // Fire CodeLite IDE event indicating that a debug session started
    clDebugEvent cl_event{wxEVT_DEBUG_STARTED};
    cl_event.SetDebuggerName(m_session.dap_server.GetName());
    EventNotifier::Get()->AddPendingEvent(cl_event);

    m_inspected = {};
    m_program_output.clear();

    // construct new client with the transport
    m_client.SetTransport(transport);

    DAP_DEBUG() << "Sending Initialize request" << endl;
    // send protocol Initialize request
    dap::InitializeRequestArguments init_request_args;
    init_request_args.clientID = "CodeLite";
    init_request_args.linesStartAt1 = true;
    init_request_args.clientName = "CodeLite IDE";
    // In the lock, nothing may start outside of it: the program writes into the output of the debugger
    init_request_args.supportsRunInTerminalRequest = !m_session.in_lock;
    init_request_args.supportsArgsCanBeInterpretedByShell = true;
    m_client.Initialize(std::move(init_request_args));
}

void DebugAdapterClient::OnFileLoaded(clCommandEvent& event) { event.Skip(); }

bool DebugAdapterClient::IsDebuggerOwnedByPlugin(const wxString& name) const
{
    return m_dap_store.GetEntries().count(name) != 0;
}

void DebugAdapterClient::OnProcessOutput(clProcessEvent& event)
{
    event.Skip();
    if (m_dap_server && m_dap_server->IsRedirect()) {
        m_dap_server->Queue().Post(event.GetOutputRaw());
    }
}

void DebugAdapterClient::OnProcessTerminated(clProcessEvent& event)
{
    event.Skip();
    if (m_dap_server && event.GetProcess() && !m_dap_server->IsProcess(event.GetProcess())) {
        // The server of an older session
        return;
    }
    const bool was_connecting = m_connecting != nullptr;
    m_dap_server.reset();
    DAP_DEBUG() << event.GetOutput() << endl;
    DAP_DEBUG() << "dap-server terminated" << endl;

    // The server can end without a message, for example when it crashed. This also gives the breakpoints back, and
    // sends wxEVT_DEBUG_ENDED
    DoCleanup();
    RestoreUI();
    // Keep the output of the program on the screen. The event above loads the normal layout, so do it after that
    EventNotifier::Get()->CallAfter([this]() { ShowScriptTerminal(); });

    if (was_connecting) {
        clMessageBox(
            _("The debugger ended before CodeLite could connect to it"), DAP_MESSAGE_BOX_TITLE, wxICON_ERROR | wxOK);
    }
}

void DebugAdapterClient::StopProcess()
{
    if (m_dap_server) {
        // wxEVT_DEBUG_ENDED is sent in OnProcessTerminated() handler
        DAP_DEBUG() << "Terminating dap-server..." << endl;
        m_dap_server->Terminate();

    } else {
        clDebugEvent e(wxEVT_DEBUG_ENDED);
        EventNotifier::Get()->AddPendingEvent(e);
    }
}

wxString DebugAdapterClient::NormaliseReceivedPath(const wxString& path) const
{
    auto workspace = clWorkspaceManager::Get().GetWorkspace();
    if (workspace && workspace->IsRemote()) {
        return path;
    }

    wxFileName fn(path);
    if (m_session.debug_over_ssh) {
        if (fn.IsRelative()) {
            fn.MakeAbsolute(m_session.working_directory, wxPATH_UNIX);
        }
        return fn.GetFullPath(wxPATH_UNIX);
    } else {
        if (fn.IsRelative()) {
            fn.MakeAbsolute(m_session.working_directory);
        }
#ifdef __WXMSW__
        if (!fn.HasVolume()) {
            // try to fix path volume issue (lldb-vscode)
            fn.SetVolume("C");
        }
#endif
        wxString fullpath = fn.GetFullPath();
        return fullpath;
    }
}

void DebugAdapterClient::LoadFile(const dap::Source& sourceId, int line_number)
{
    ClearInlineValues();
    if (sourceId.sourceReference <= 0 && !sourceId.path.empty()) {
#if USE_SFTP
        auto workspace = clWorkspaceManager::Get().GetWorkspace();
        if (workspace && workspace->IsRemote()) {
            DAP_DEBUG() << "Loading remote file:" << sourceId.path << endl;
            auto editor = clSFTPManager::Get().OpenFile(sourceId.path, workspace->GetSshAccount());
            if (editor) {
                DAPTextView::ClearMarker(editor->GetCtrl());
                DAPTextView::SetMarker(editor->GetCtrl(), line_number);
                DAP_DEBUG() << "Setting marker at line:" << line_number << endl;
            }
            return;
        }
#endif
        // use local file system
        // not a server file, load it locally
        wxFileName fp(sourceId.path);

        // the is already loaded
        wxString file_to_load = fp.GetFullPath();
        DAP_DEBUG() << "Loading file.." << file_to_load << endl;
        file_to_load = NormaliseReceivedPath(file_to_load);
        DAP_DEBUG() << "Normalised form:" << file_to_load << endl;

        wxFileName fn(file_to_load);
        if (!fn.FileExists()) {
            m_mgr->SetStatusMessage(_("ERROR: (dap) file:") + file_to_load + _(" does not exist"));
            return;
        }

        m_stopped_file = fn.GetFullPath();
        m_stopped_line = line_number;
        auto callback = [line_number](IEditor* editor) {
            DAPTextView::ClearMarker(editor->GetCtrl());
            DAPTextView::SetMarker(editor->GetCtrl(), line_number);
        };
        m_mgr->OpenFileAndAsyncExecute(fn.GetFullPath(), callback);
        if (m_textView) {
            m_textView->ClearMarker();
        }

    } else if (sourceId.sourceReference > 0) {
        // reference file, load it into the editor

        // easy path
        CHECK_PTR_RET(m_textView);
        if (m_textView->IsSame(sourceId)) {
            m_mgr->SelectPage(m_textView);
            m_textView->SetMarker(line_number);
            return;
        }

        m_client.LoadSource(
            sourceId, [this, sourceId, line_number](bool success, const wxString& content, const wxString& mimeType) {
                if (!success) {
                    return;
                }
                DAP_DEBUG() << "mimeType:" << mimeType << endl;
                m_mgr->SelectPage(m_textView);
                m_textView->SetText(sourceId,
                                    content,
                                    wxString() << sourceId.name << " (ref: " << sourceId.sourceReference << ")",
                                    mimeType);
                m_textView->SetMarker(line_number);
            });
    }
}

clEnvList_t DebugAdapterClient::PrepareEnvForFileSystemWorkspace(const DapEntry& dap_server, bool resolve_vars)
{
    clEnvList_t envlist = BuildEnvFromString(dap_server.GetEnvironment());
    if (clFileSystemWorkspace::Get().IsOpen()) {
        auto conf = clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig();
        if (conf) {
            auto workspace_env = BuildEnvFromString(conf->GetEnvironment());
            envlist.insert(envlist.end(), workspace_env.begin(), workspace_env.end());
        }
    }

    if (resolve_vars) {
        EnvSetter setter; // apply global variables
        envlist = ResolveEnvList(envlist);
    }
    return envlist;
}

void DebugAdapterClient::OnIdle(wxIdleEvent& event)
{
    event.Skip();
    static clIdleEventThrottler event_throttler{500};
    if (!event_throttler.CanHandle()) {
        return;
    }
    CHECK_PTR_RET(m_client.IsConnected());

    if (!m_client.CanInteract()) {
        ClearDebuggerMarker();
    }
}

void DebugAdapterClient::DestroyTooltip()
{
    CHECK_PTR_RET(m_tooltip);
    wxDELETE(m_tooltip);
}

void DebugAdapterClient::OnPageClosing(wxNotifyEvent& event)
{
    event.Skip();
    if (!m_client.IsConnected())
        return;
    // do not allow the user to close our text view control while debugging is active
    if (m_textView && m_textView == event.GetClientData()) {
        event.Veto();
    }
}

wxString DebugAdapterClient::ReplacePlaceholders(const wxString& str) const
{
    wxString project_name;
    if (clWorkspaceManager::Get().IsWorkspaceOpened()) {
        project_name = clWorkspaceManager::Get().GetWorkspace()->GetActiveProjectName();
    }

    wxString command = MacroManager::Instance()->Expand(str, m_mgr, project_name);
    return command;
}

int DebugAdapterClient::GetCurrentFrameId() const
{
    if (!GetThreadsView()) {
        return wxNOT_FOUND;
    }
    return GetThreadsView()->GetCurrentFrameId();
}
