//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2014 Eran Ifrah
// file name            : clDebuggerTerminal.cpp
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

#include "clDebuggerTerminal.h"

#include "file_logger.h"

#include <tuple>

#ifndef __WXMSW__
#include "Console/clConsoleBase.h"
#include "procutils.h"

#include <sys/wait.h>
#endif

#ifdef __linux__
#include "cl_standard_paths.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <memory>
#include <terminal_view.h>
#include <wx/stopwatch.h>
#include <wx/weakref.h>
#endif

namespace
{
#ifdef __linux__
// Keeps a terminal open for a program that a debugger starts, and writes "<pid> <tty>" to the file $1.
// The shell of the terminal must exit: only then can the program get the terminal as its own (for Ctrl+C). The loop
// runs in another session and keeps the terminal open. It ends when the tab is closed
constexpr const char* kHoldTerminalScript = R"SH(#!/bin/sh
if [ -z "$2" ]; then
    setsid /bin/sh "$0" "$1" $$ <&1 &
    while [ ! -e "$1.ready" ]; do sleep 0.01; done
    exit 0
fi
trap '' HUP INT
: > "$1.ready"
while [ -e "/proc/$2" ] && ! grep -q '^State:.Z' "/proc/$2/status"; do sleep 0.01; done
echo "$$ $(tty)" > "$1.tmp"
mv "$1.tmp" "$1"
while [ -t 1 ]; do sleep 2; done
)SH";

/// The terminal control starts its program in a later event, but the debugger needs it now. Handle the events of this
/// control only, up to a last one that we add
void StartNow(wxTerminalViewCtrl* ctrl)
{
    constexpr int kMaxEvents = 100;
    if (ctrl->GetClientSize().GetWidth() < ctrl->FromDIP(100) ||
        ctrl->GetClientSize().GetHeight() < ctrl->FromDIP(50)) {
        // It waits until it has a size. The next layout gives it the real one
        ctrl->SetSize(ctrl->FromDIP(wxSize(800, 300)));
    }
    ctrl->EnsureStarted();
    auto is_done = std::make_shared<bool>(false);
    ctrl->CallAfter([is_done]() { *is_done = true; });
    for (int i = 0; i < kMaxEvents && !*is_done; ++i) {
        // wxWindow hides this function, wxEvtHandler does not
        static_cast<wxEvtHandler*>(ctrl)->ProcessPendingEvents();
    }
}

/// Open the "Debug" tab in the Terminal pane. It replaces the tab of the previous debug session
std::pair<wxString /*tty*/, long /*pid*/> LaunchBuiltinTerminal()
{
    constexpr long kTimeoutMs = 2000;
    auto terminals = clGetManager()->GetTerminalManager();
    wxFileName script(clStandardPaths::Get().GetUserDataDir(), "debug-terminal.sh");
    script.AppendDir("run");
    script.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    if (!terminals || !FileUtils::WriteFileContent(script, kHoldTerminalScript)) {
        return {"", wxNOT_FOUND};
    }

    const wxString reply = wxFileName::CreateTempFileName("codelite-tty");
    FileUtils::RemoveFile(reply);

    // Remember the tab and not its title: the user can have a terminal with the same title
    static wxWeakRef<TerminalHost> last_terminal;
    terminals->CloseTerminal(last_terminal.get());
    const wxString title = _("Debug");
    auto terminal = terminals->AddTerminal(
        wxString::Format("/bin/sh \"%s\" \"%s\"", script.GetFullPath(), reply), wxEmptyString, std::nullopt, title);
    if (!terminal) {
        return {"", wxNOT_FOUND};
    }
    last_terminal = terminal;
    StartNow(terminal->GetCtrl());

    // This normally takes a few milliseconds
    std::pair<wxString, long> result{"", wxNOT_FOUND};
    wxStopWatch timer;
    while (timer.Time() < kTimeoutMs && !wxFileName::FileExists(reply)) {
        wxMilliSleep(5);
        // The event that the shell ended: there will be no answer, so do not wait for it
        // It must never be called without a pending event: wxWidgets keeps the lock of the list then
        wxEvtHandler* handler = terminal->GetCtrl();
        handler->CallAfter([]() {});
        handler->ProcessPendingEvents();
        if (terminal->IsEnded()) {
            clWARNING() << "The shell of the debug terminal ended" << endl;
            break;
        }
    }
    wxString content;
    if (wxFileName::FileExists(reply) && FileUtils::ReadFileContent(reply, content)) {
        content.Trim();
        content.BeforeFirst(' ').ToCLong(&result.second);
        result.first = content.AfterFirst(' ');
        FileUtils::RemoveFile(reply);
    }
    FileUtils::RemoveFile(reply + ".ready");
    clDEBUG() << "The debug terminal took" << timer.Time() << "ms. tty:" << result.first << endl;
    return result;
}
#endif // __linux__

std::pair<wxString /*realPts*/, long /*pid*/> LaunchTerminalForDebugger([[maybe_unused]] const wxString& title)
{
#if defined(__linux__)
    return LaunchBuiltinTerminal();
#elif !defined(__WXMSW__)
    // Non Windows machines
    clConsoleBase::Ptr_t console = clConsoleBase::GetTerminal();
    if (console->StartForDebugger()) {
        return {console->GetRealPts(), console->GetPid()};
    }
#endif // !__WXMSW__
    return {"", wxNOT_FOUND};
}
} // namespace

void clDebuggerTerminalPOSIX::Launch(const wxString& title)
{
    m_title = title;
    std::tie(m_tty, m_pid) = ::LaunchTerminalForDebugger(m_title);

    if (IsValid()) {
        clDEBUG() << "clDebuggerTerminalPOSIX successfully started. Process " << m_pid << " tty: " << m_tty << endl;
    }
}

bool clDebuggerTerminalPOSIX::IsValid() const
{
#ifdef __WXMAC__
    return !m_tty.IsEmpty();
#else
    return m_pid != wxNOT_FOUND && !m_tty.IsEmpty();
#endif
}

void clDebuggerTerminalPOSIX::Clear()
{
#if !defined(__WXMSW__) && !defined(__linux__)
    if (m_pid != wxNOT_FOUND) {
        // konsole and and its descendent qterminal hang on exit
        // That's because we made them call /bin/sleep, which becomes the process stored in m_pid
        // Killing 'sleep' makes other terminals self-close, but not these two
        // (At least for konsole, it displays "Warning: Program '/bin/sleep' crashed" instead)
        // I can't find any way to prevent this, so grab the real terminal pid so in this situation we can kill it too
        bool killParent(false); // There's no need to kill most terminals
        wxString command(wxString::Format("ps -o ppid= -p %i", (int)m_pid));
        wxString result = ProcUtils::SafeExecuteCommand(command);
        long parentID;
        if (result.Trim().ToLong(&parentID)) {
            wxString command(wxString::Format("ps -o command= -p %i", (int)parentID));
            wxString name = ProcUtils::SafeExecuteCommand(command);
            if (name.Contains("--separate") || name.Contains("qterminal")) {
                killParent = true; // as it _is_ konsole, which will have been launched with --separate as an option, or
                                   // qterminal
            }
        }

        // terminate the process
        ::wxKill(m_pid, wxSIGTERM);

        if (killParent) {
            ::wxKill(parentID, wxSIGTERM);
        }
    }
#endif
    m_pid = wxNOT_FOUND;
    m_tty.Clear();
    m_title.Clear();
}

wxString clDebuggerTerminalPOSIX::MakeExeTitle(const wxString& exePath, const wxString& args)
{
    return wxString(wxT("Debugging: ")) << exePath << wxT(" ") << args;
}

wxString clDebuggerTerminalPOSIX::MakeCoreTitle(const wxString& coreFile)
{
    return wxString(wxT("Debugging core: ")) << coreFile;
}

wxString clDebuggerTerminalPOSIX::MakePidTitle(const int pid)
{
    return wxString(wxT("Debugging console pid: ")) << pid;
}
