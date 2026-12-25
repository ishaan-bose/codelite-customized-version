#pragma once

#include "clDapSettingsStore.hpp"
#include "clEnvironment.hpp"
#include "dap/dap.hpp"
#include "ssh/ssh_account_info.h"

#include <vector>
#include <wx/string.h>

struct DebugSession {
    std::vector<wxString> command;
    wxString working_directory;
    clEnvList_t environment;
    bool need_to_set_breakpoints = false;
    bool debug_over_ssh = false;
    SSHAccountInfo ssh_account;
    DapEntry dap_server;
    bool break_at_main = true;
    bool run_script = false; // debug one Python file, in a terminal
    bool in_lock = false;    // an AI agent started it: the debugger and the program run in its lock
    int m_pid = wxNOT_FOUND; // when attaching to process, this holds the process ID

    void Clear()
    {
        need_to_set_breakpoints = false;
        working_directory.clear();
        debug_over_ssh = false;
        ssh_account = {};
        command.clear();
        environment.clear();
        dap_server = {};
        break_at_main = true;
        run_script = false;
        in_lock = false;
        m_pid = wxNOT_FOUND;
    }

    bool IsDebugpy() const { return dap_server.GetCommand(false).Contains("debugpy"); }

    dap::Environment MakeEnvironment()
    {
        dap::Environment dap_env;
        dap_env.format = dap_server.GetEnvFormat();
        if (dap_env.format != dap::EnvFormat::NONE) {
            for (const auto& p : environment) {
                dap_env.vars.insert({p.first, p.second});
            }
        }
        return dap_env;
    }
};
