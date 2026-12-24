#include "clProcessLock.hpp"

#include <algorithm>
#include <wx/crt.h>

namespace
{
clProcessLock* g_lock = nullptr;
} // namespace

wxString clProcessLock::Quote(const wxString& arg)
{
    const auto is_plain = [](wxUniChar c) { return c.IsAscii() && (wxIsalnum(c) || wxStrchr("/._-+=:", c)); };
    if (!arg.empty() && std::all_of(arg.begin(), arg.end(), is_plain)) {
        return arg;
    }
    wxString text = arg;
    text.Replace("'", R"('\'')");
    return "'" + text + "'";
}

clProcessLock* clProcessLock::Get() { return g_lock; }

void clProcessLock::Set(clProcessLock* lock) { g_lock = lock; }

bool clProcessLock::CanStart(Purpose purpose) { return g_lock == nullptr || g_lock->MayStart(purpose); }

bool clProcessLock::Apply(wxArrayString& args, const wxString& working_directory, Purpose purpose, wxString& why)
{
    return g_lock == nullptr || g_lock->Wrap(args, working_directory, purpose, why);
}

bool clProcessLock::ApplyToShellCommand(wxString& command, const wxString& working_directory, wxString& why)
{
    if (g_lock == nullptr) {
        return true;
    }
    wxArrayString args;
    args.Add("/bin/bash");
    args.Add("-c");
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
