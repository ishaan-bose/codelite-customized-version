#pragma once

#include "DebugSession.hpp"
#include "cl_command_event.h"
#include "dap/Client.hpp"
#include "dap/dap.hpp"
#include "globals.h"
#include "imanager.h"

#include <unordered_map>
#include <unordered_set>

/// Owns the breakpoints while a debug session is running: the breakpoints manager of CodeLite is empty then
class BreakpointsHelper : public wxEvtHandler
{
    std::unordered_map<wxString, clDebuggerBreakpoint::Vec_t> m_ui_breakpoints;
    /// Watchpoints, breakpoints of functions etc. This plugin does not use them, only keeps them
    clDebuggerBreakpoint::Vec_t m_other_breakpoints;
    dap::Client& m_client;
    const DebugSession& m_session;

protected:
    void OnToggleBreakpoint(clDebugEvent& event);
    void OnMoveBreakpoint(clDebugEvent& event);
    void OnGetBreakpoint(clDebugEvent& event);
    void OnSetBreakpoint(clDebugEvent& event);
    void OnDeleteAllBreakpoints(clDebugEvent& event);
    void OnEnableAllBreakpoints(clDebugEvent& event);
    void OnDisableAllBreakpoints(clDebugEvent& event);
    void OnGetAllBreakpoints(clDebugEvent& event);
    void EnableAllBreakpoints(bool enable);
    clDebuggerBreakpoint::Vec_t GetAllBreakpoints() const;
    void OnPathMoved(clFileSystemEvent& event);
    /// The list of this file. A new file gets an empty list
    clDebuggerBreakpoint::Vec_t& GetFileBreakpoints(wxString& path);
    /// Tell the user when this debugger can not do what the breakpoint asks
    void CheckSupported(const clDebuggerBreakpoint::Vec_t& breakpoints) const;
    wxString NormalisePathForSend(const wxString& path) const;

public:
    BreakpointsHelper(dap::Client& client, const DebugSession& session);
    ~BreakpointsHelper() override;
    /// apply breakpoints. if path is empty, apply all breakpoints, to all the sources
    void ApplyBreakpoints(const wxString& path);
    /// Lines were added to or removed from an editor (see wxStyledTextEvent). `line` starts from 0
    void OnLinesChanged(const wxString& path, int line, bool is_line_start, int lines_added);
    /// The disabled breakpoints. The debugger does not know them
    clDebuggerBreakpoint::Vec_t GetDisabledBreakpoints() const;
};
