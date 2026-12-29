#include "clProcessLock.hpp"

#include "StringUtils.h"
#include "procutils.h"

#include <algorithm>
#include <wx/crt.h>
#include <wx/utils.h>

namespace
{
clProcessLock* g_lock = nullptr;
} // namespace

wxString clProcessLock::Quote(const wxString& arg)
{
#ifdef __WXMSW__
    // As Windows programs split their command line. Backslashes are special only before a quote
    if (!arg.empty() && arg.find_first_of(" \t\"&|<>^()") == wxString::npos) {
        return arg;
    }
    wxString quoted = "\"";
    size_t slashes = 0;
    for (const wxUniChar c : arg) {
        if (c == '\\') {
            ++slashes;
            continue;
        }
        quoted.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
        slashes = 0;
        quoted << c;
    }
    quoted.append(slashes * 2, '\\');
    return quoted + "\"";
#else
    const auto is_plain = [](wxUniChar c) { return c.IsAscii() && (wxIsalnum(c) || wxStrchr("/._-+=:", c)); };
    if (!arg.empty() && std::all_of(arg.begin(), arg.end(), is_plain)) {
        return arg;
    }
    wxString text = arg;
    text.Replace("'", R"('\'')");
    return "'" + text + "'";
#endif
}

clProcessLock* clProcessLock::Get() { return g_lock; }

void clProcessLock::Set(clProcessLock* lock) { g_lock = lock; }

bool clProcessLock::CanStart(Purpose purpose) { return g_lock == nullptr || g_lock->MayStart(purpose); }

bool clProcessLock::Apply(wxArrayString& args, const wxString& working_directory, Purpose purpose, wxString& why)
{
    return g_lock == nullptr || g_lock->Wrap(args, working_directory, purpose, why);
}

wxString clProcessLock::GetRealPath(const wxString& path)
{
    const wxString home = g_lock ? g_lock->GetHomeOfBuilds() : wxString();
    wxString rest;
    wxString unix_path = path;
    wxString user_home = ::wxGetHomeDir();
#ifdef __WXMSW__
    unix_path.Replace("\\", "/");
    user_home.Replace("\\", "/");
#endif
    if (home.empty() || !unix_path.StartsWith(user_home + "/", &rest)) {
        return path;
    }
    const wxArrayString shared = g_lock->GetLibraryFolders();
    const bool is_shared = std::any_of(shared.begin(), shared.end(), [&](const wxString& folder) {
        wxString unix_folder = folder;
#ifdef __WXMSW__
        unix_folder.Replace("\\", "/");
#endif
        return unix_path == unix_folder || unix_path.StartsWith(unix_folder + "/");
    });
    return is_shared ? path : home + "/" + rest;
}

bool clProcessLock::IsBuildLocked() { return g_lock != nullptr && !g_lock->GetHomeOfBuilds().empty(); }

wxString clProcessLock::ExecuteOfProject(const wxString& command)
{
    if (g_lock == nullptr) {
        return ProcUtils::SafeExecuteCommand(command);
    }
    const wxArrayString before = StringUtils::BuildArgv(command);
    wxArrayString args = before;
    wxString why;
    if (args.empty() || !g_lock->Wrap(args, ::wxGetCwd(), Purpose::kBuild, why)) {
        return {};
    }
    if (args == before) {
        return ProcUtils::SafeExecuteCommand(command);
    }
    wxString locked;
    for (const wxString& arg : args) {
        locked << (locked.empty() ? "" : " ") << Quote(arg);
    }
    return ProcUtils::SafeExecuteCommand(locked);
}

bool clProcessLock::ApplyToShellCommand(wxString& command, const wxString& working_directory, wxString& why)
{
    if (g_lock == nullptr) {
        return true;
    }
    wxArrayString args;
#ifdef __WXMSW__
    wxString shell;
    ::wxGetEnv("ComSpec", &shell);
    args.Add(shell);
    args.Add("/d");
    args.Add("/s");
    args.Add("/c");
#else
    args.Add("/bin/bash");
    args.Add("-c");
#endif
    args.Add(command);
    const wxArrayString before = args;
    if (!g_lock->Wrap(args, working_directory, Purpose::kRun, why)) {
        return false;
    }
    if (args != before) {
        command.clear();
        for (const wxString& arg : args) {
            command << (command.empty() ? "" : " ") << Quote(arg);
        }
    }
    return true;
}
