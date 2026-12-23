#include "BreakpointsHelper.hpp"

#include "DapLogger.hpp"
#include "Debugger/clBreakpointEvents.hpp"
#include "LinesChanged.hpp"
#include "MovedPath.hpp"
#include "RunDebug/Logpoint.hpp"
#include "clWorkspaceManager.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "fileutils.h"

#include <algorithm>

namespace
{
// helper methods converting between clDebuggerBreakpoint and dap::XXXBreakpoint
bool is_source_breakpoint(const clDebuggerBreakpoint& bp)
{
    if (bp.file.empty() || bp.lineno <= 0 || !bp.is_enabled) {
        return false;
    }
    return bp.bp_type == BreakpointType::BP_type_break || bp.bp_type == BreakpointType::BP_type_condbreak ||
           bp.bp_type == BreakpointType::BP_type_tempbreak || bp.bp_type == BreakpointType::BP_type_ignoredbreak ||
           bp.IsLogpoint();
}

dap::SourceBreakpoint to_dap_source_bp(const clDebuggerBreakpoint& bp, bool is_debugpy)
{
    dap::SourceBreakpoint d;
    d.line = bp.lineno;
    d.condition = bp.conditions;
    if (is_debugpy) {
        // Our DAP library can send only a condition, so the hit count and the message are a part of it
        const wxString key = wxString() << bp.file << ":" << bp.lineno;
        const std::string condition = Logpoint::ToPythonCondition(bp.conditions.ToStdString(wxConvUTF8),
                                                                  bp.GetIgnoreCount() + 1,
                                                                  bp.log_message.ToStdString(wxConvUTF8),
                                                                  key.ToStdString(wxConvUTF8));
        d.condition = wxString::FromUTF8(condition);
    }
    return d;
}

dap::FunctionBreakpoint to_dap_function_bp(const clDebuggerBreakpoint& bp)
{
    dap::FunctionBreakpoint d;
    d.name = bp.function_name;
    d.condition = bp.conditions;
    return d;
}

} // namespace

BreakpointsHelper::BreakpointsHelper(dap::Client& client, const DebugSession& session)
    : m_client(client)
    , m_session(session)
{
    // create a snapshot of the breakpoints manager
    clDebuggerBreakpoint::Vec_t all_bps;
    clGetManager()->GetAllBreakpoints(all_bps);

    for (const auto& bp : all_bps) {
        if (bp.file.empty() || bp.lineno <= 0) {
            m_other_breakpoints.push_back(bp);
            continue;
        }

        if (m_ui_breakpoints.count(bp.file) == 0) {
            m_ui_breakpoints.insert({bp.file, {}});
        }
        m_ui_breakpoints[bp.file].push_back(bp);
    }

    CheckSupported(all_bps);
    clGetManager()->DeleteAllBreakpoints();
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_TOGGLE_BREAKPOINT, &BreakpointsHelper::OnToggleBreakpoint, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_MOVE_BREAKPOINT, &BreakpointsHelper::OnMoveBreakpoint, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_GET_BREAKPOINT, &BreakpointsHelper::OnGetBreakpoint, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_SET_BREAKPOINT, &BreakpointsHelper::OnSetBreakpoint, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_DELETE_ALL_BREAKPOINTS, &BreakpointsHelper::OnDeleteAllBreakpoints, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_ENABLE_ALL_BREAKPOINTS, &BreakpointsHelper::OnEnableAllBreakpoints, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_DISABLE_ALL_BREAKPOINTS, &BreakpointsHelper::OnDisableAllBreakpoints, this);
    EventNotifier::Get()->Bind(wxEVT_DBG_UI_GET_ALL_BREAKPOINTS, &BreakpointsHelper::OnGetAllBreakpoints, this);
    EventNotifier::Get()->Bind(wxEVT_PATH_MOVED, &BreakpointsHelper::OnPathMoved, this);
}

BreakpointsHelper::~BreakpointsHelper()
{
    // restore the breakpoints
    clDebuggerBreakpoint::Vec_t all_bps;
    clGetManager()->GetAllBreakpoints(all_bps); // normally empty
    const auto own_bps = GetAllBreakpoints();
    all_bps.insert(all_bps.end(), own_bps.begin(), own_bps.end());
    DAP_DEBUG() << "Restoring" << own_bps.size() << "breakpoints" << endl;

    clGetManager()->SetBreakpoints(all_bps);
    DAP_DEBUG() << "Restoring breakpoints...done" << endl;

    // refresh markers
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_TOGGLE_BREAKPOINT, &BreakpointsHelper::OnToggleBreakpoint, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_MOVE_BREAKPOINT, &BreakpointsHelper::OnMoveBreakpoint, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_GET_BREAKPOINT, &BreakpointsHelper::OnGetBreakpoint, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_SET_BREAKPOINT, &BreakpointsHelper::OnSetBreakpoint, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_DELETE_ALL_BREAKPOINTS, &BreakpointsHelper::OnDeleteAllBreakpoints, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_ENABLE_ALL_BREAKPOINTS, &BreakpointsHelper::OnEnableAllBreakpoints, this);
    EventNotifier::Get()->Unbind(
        wxEVT_DBG_UI_DISABLE_ALL_BREAKPOINTS, &BreakpointsHelper::OnDisableAllBreakpoints, this);
    EventNotifier::Get()->Unbind(wxEVT_DBG_UI_GET_ALL_BREAKPOINTS, &BreakpointsHelper::OnGetAllBreakpoints, this);
    EventNotifier::Get()->Unbind(wxEVT_PATH_MOVED, &BreakpointsHelper::OnPathMoved, this);
}

void BreakpointsHelper::CheckSupported(const clDebuggerBreakpoint::Vec_t& breakpoints) const
{
    const bool has_special_breakpoints = std::any_of(breakpoints.begin(), breakpoints.end(), [](const auto& bp) {
        return bp.is_enabled && (bp.IsLogpoint() || bp.GetIgnoreCount() > 0);
    });
    if (has_special_breakpoints && !m_session.IsDebugpy()) {
        clGetManager()->DisplayMessage(
            _("This debugger ignores logpoints and hit counts. Use the GNU gdb debugger for them"), wxICON_WARNING);
    }
}

clDebuggerBreakpoint::Vec_t& BreakpointsHelper::GetFileBreakpoints(wxString& path)
{
    if (m_ui_breakpoints.count(path) == 0) {
        // Some commands give the real path of a symbolic link
        const wxString real_path = FileUtils::RealPath(path);
        for (const auto& [file, _] : m_ui_breakpoints) {
            if (FileUtils::RealPath(file) == real_path) {
                path = file;
                break;
            }
        }
    }
    return m_ui_breakpoints[path];
}

void BreakpointsHelper::OnGetBreakpoint(clDebugEvent& event)
{
    // Not skipped: this is the answer, also when there is no breakpoint
    wxString path = event.GetFileName();
    for (const auto& bp : GetFileBreakpoints(path)) {
        if (bp.lineno == event.GetLineNumber()) {
            event.GetBreakpoints().push_back(bp);
            break;
        }
    }
}

void BreakpointsHelper::OnSetBreakpoint(clDebugEvent& event)
{
    wxString path = event.GetFileName();
    if (!path.empty()) {
        std::erase_if(GetFileBreakpoints(path),
                      [&](const clDebuggerBreakpoint& bp) { return bp.lineno == event.GetLineNumber(); });
    }

    CheckSupported(event.GetBreakpoints());
    for (const clDebuggerBreakpoint& bp : event.GetBreakpoints()) {
        if (bp.file.empty() || bp.lineno <= 0) {
            m_other_breakpoints.push_back(bp);
            continue;
        }
        // The user can change the file and the line too
        wxString new_path = bp.file;
        auto workspace = clWorkspaceManager::Get().GetWorkspace();
        if (wxFileName fn(new_path); fn.IsRelative() && !(workspace && workspace->IsRemote())) {
            fn.MakeAbsolute(m_session.working_directory);
            new_path = fn.GetFullPath();
        }
        auto& file_breakpoints = GetFileBreakpoints(new_path);
        std::erase_if(file_breakpoints, [&](const clDebuggerBreakpoint& other) { return other.lineno == bp.lineno; });
        file_breakpoints.push_back(bp);
        file_breakpoints.back().file = new_path;
        if (new_path != path) {
            ApplyBreakpoints(new_path);
        }
    }
    if (!path.empty()) {
        ApplyBreakpoints(path);
    }
}

void BreakpointsHelper::OnDeleteAllBreakpoints(clDebugEvent& event)
{
    event.Skip();
    for (auto& [_, breakpoints] : m_ui_breakpoints) {
        breakpoints.clear();
    }
    m_other_breakpoints.clear();
    ApplyBreakpoints(wxEmptyString);
}

void BreakpointsHelper::OnEnableAllBreakpoints(clDebugEvent& event)
{
    event.Skip();
    EnableAllBreakpoints(true);
}

void BreakpointsHelper::OnDisableAllBreakpoints(clDebugEvent& event)
{
    event.Skip();
    EnableAllBreakpoints(false);
}

void BreakpointsHelper::EnableAllBreakpoints(bool enable)
{
    for (auto& [_, breakpoints] : m_ui_breakpoints) {
        for (auto& bp : breakpoints) {
            bp.is_enabled = enable;
        }
    }
    for (auto& bp : m_other_breakpoints) {
        bp.is_enabled = enable;
    }
    ApplyBreakpoints(wxEmptyString);
}

void BreakpointsHelper::OnGetAllBreakpoints(clDebugEvent& event)
{
    // Not skipped: this is the answer
    const auto breakpoints = GetAllBreakpoints();
    event.GetBreakpoints().insert(event.GetBreakpoints().end(), breakpoints.begin(), breakpoints.end());
}

clDebuggerBreakpoint::Vec_t BreakpointsHelper::GetAllBreakpoints() const
{
    clDebuggerBreakpoint::Vec_t result = m_other_breakpoints;
    for (const auto& [_, breakpoints] : m_ui_breakpoints) {
        result.insert(result.end(), breakpoints.begin(), breakpoints.end());
    }
    return result;
}

void BreakpointsHelper::OnPathMoved(clFileSystemEvent& event)
{
    event.Skip();
    // The debugger still knows the old path, so do not send anything
    std::unordered_map<wxString, clDebuggerBreakpoint::Vec_t> breakpoints;
    for (auto& [path, file_breakpoints] : m_ui_breakpoints) {
        const wxString new_path = GetMovedPath(path, event.GetPath(), event.GetNewpath()).value_or(path);
        for (auto& bp : file_breakpoints) {
            bp.file = new_path;
        }
        breakpoints[new_path] = std::move(file_breakpoints);
    }
    m_ui_breakpoints.swap(breakpoints);
}

void BreakpointsHelper::OnLinesChanged(const wxString& path, int line, bool is_line_start, int lines_added)
{
    auto iter = m_ui_breakpoints.find(path);
    if (iter == m_ui_breakpoints.end()) {
        return;
    }
    clDebuggerBreakpoint::Vec_t breakpoints;
    for (clDebuggerBreakpoint& bp : iter->second) {
        bp.lineno = GetNewLine(bp.lineno - 1, line, is_line_start, lines_added) + 1;
        // 2 lines can become one line
        if (std::none_of(breakpoints.begin(), breakpoints.end(), [&](const clDebuggerBreakpoint& other) {
                return other.lineno == bp.lineno;
            })) {
            breakpoints.push_back(bp);
        }
    }
    iter->second.swap(breakpoints);
}

clDebuggerBreakpoint::Vec_t BreakpointsHelper::GetDisabledBreakpoints() const
{
    clDebuggerBreakpoint::Vec_t result;
    for (const auto& [_, breakpoints] : m_ui_breakpoints) {
        std::copy_if(
            breakpoints.begin(), breakpoints.end(), std::back_inserter(result), [](const clDebuggerBreakpoint& bp) {
                return !bp.is_enabled;
            });
    }
    return result;
}

void BreakpointsHelper::OnToggleBreakpoint(clDebugEvent& event)
{
    // this instance only exists while an active debug session is running
    // during such a session, we capture all the UI breakpoints adding/deleting. The event is not skipped: the
    // breakpoints manager must not add it as well
    DAP_DEBUG() << "Toggle breakpoint called for:" << event.GetFileName() << ":" << event.GetLineNumber() << endl;
    wxString path = event.GetFileName();
    auto& file_breakpoints = GetFileBreakpoints(path);
    auto iter = std::find_if(file_breakpoints.begin(), file_breakpoints.end(), [&](const clDebuggerBreakpoint& bp) {
        return bp.lineno == event.GetLineNumber();
    });

    if (iter == file_breakpoints.end()) {
        auto bp = clGetManager()->CreateBreakpoint(path, event.GetLineNumber());
        file_breakpoints.push_back(bp);
        DAP_DEBUG() << "Breakpoint does not exist - adding it" << endl;
    } else {
        file_breakpoints.erase(iter);
        DAP_DEBUG() << "Breakpoint exists - deleting it" << endl;
    }

    // need to apply the breakpoints for this file
    ApplyBreakpoints(path);
}

void BreakpointsHelper::OnMoveBreakpoint(clDebugEvent& event)
{
    wxString path = event.GetFileName();
    // Only the line is changed: the condition, the hit count etc. are kept
    for (auto& bp : GetFileBreakpoints(path)) {
        if (bp.lineno == event.GetLineNumber()) {
            bp.lineno = event.GetInt();
            ApplyBreakpoints(path);
            break;
        }
    }
}

void BreakpointsHelper::ApplyBreakpoints(const wxString& path)
{
    if (!m_client.IsConnected()) {
        return;
    }
    DAP_DEBUG() << "Applying breakpoints" << endl;
    std::unordered_map<wxString, std::vector<dap::SourceBreakpoint>> dap_source_breakpoints;
    std::vector<dap::FunctionBreakpoint> dap_function_breakpoints;

    if (m_ui_breakpoints.empty()) {
        return;
    }

    dap_source_breakpoints.reserve(m_ui_breakpoints.size());
    dap_function_breakpoints.reserve(m_ui_breakpoints.size());

    for (const auto& [file, breakpoints] : m_ui_breakpoints) {
        if (!path.empty() && path != file) {
            continue;
        }
        // Always make a list for the file. Without breakpoints (all of them were deleted or disabled) it is empty, and
        // this tells the debugger to delete the ones that it has
        auto& source_breakpoints = dap_source_breakpoints[file];
        for (const auto& bp : breakpoints) {
            if (is_source_breakpoint(bp) && (!bp.IsLogpoint() || m_session.IsDebugpy())) {
                source_breakpoints.push_back(to_dap_source_bp(bp, m_session.IsDebugpy()));
            }
        }
    }

    auto workspace = clWorkspaceManager::Get().GetWorkspace();
    for (const auto& [file_path, breakpoints_arr] : dap_source_breakpoints) {
        wxString source_path = (workspace && workspace->IsRemote()) ? file_path : wxFileName{file_path}.GetFullPath();
        DAP_DEBUG() << "Applying breakpoints for file:" << source_path << endl;
        for (const auto& bp : breakpoints_arr) {
            DAP_DEBUG() << "Line:" << bp.line << ". Condition: " << bp.condition << endl;
        }
        source_path = NormalisePathForSend(source_path);
        m_client.SetBreakpointsFile(source_path, breakpoints_arr);
    }

    if (!dap_function_breakpoints.empty()) {
        DAP_DEBUG() << "Applying function breakpoints:" << endl;
        for (const auto& bp : dap_function_breakpoints) {
            DAP_DEBUG() << "Function name:" << bp.name << ". Condition: " << bp.condition << endl;
        }
        m_client.SetFunctionBreakpoints(dap_function_breakpoints);
    }
}

wxString BreakpointsHelper::NormalisePathForSend(const wxString& path) const
{
    auto workspace = clWorkspaceManager::Get().GetWorkspace();
    if (workspace && workspace->IsRemote()) {
        return path;
    }

    wxFileName fn(path);

    // easy path
    if (m_session.dap_server.UseRelativePath()) {
        return fn.GetFullName();
    }

    const auto& dap = m_session.dap_server;

    // attempt to make it fullpath
    if (fn.IsRelative() && !dap.UseRelativePath()) {
        fn.MakeAbsolute(m_session.working_directory);
    }

    if (!dap.UseVolume()) {
        // no volume
        fn.SetVolume(wxEmptyString);
    }

    wxString fullpath = fn.GetFullPath();
    if (dap.UseForwardSlash()) {
        fullpath.Replace(R"(\)", "/");
    }
    return fullpath;
}
