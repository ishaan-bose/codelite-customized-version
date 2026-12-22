#pragma once

#include <wx/string.h>

/// Writes the list of everything that the user can reach: the menu bar, the right-click menus, the commands of the
/// keyboard shortcuts dialog and the settings. Used by scripts/reachability to check that no option gets lost
namespace CommandDump
{
/// Write the list to `path`, one tab separated entry per line. Call it after the plugins are loaded
bool Write(const wxString& path);
} // namespace CommandDump
