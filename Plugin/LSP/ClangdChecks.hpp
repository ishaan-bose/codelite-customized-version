#pragma once

#include "codelite_exports.h"

#include <wx/arrstr.h>
#include <wx/string.h>

/// The extra checks of clangd that the user can switch on in the preferences.
///
/// clangd reads them only from a configuration file. CodeLite does not change the file of the user
/// (~/.config/clangd/config.yaml), because other editors use it too: it writes its own file, which has the checks and
/// then the content of the user's file, and starts clangd with that file.
/// Only for Linux: on the other systems clangd can not be told where its configuration file is
namespace ClangdChecks
{
struct Options {
    bool unused_code = true;
    bool bugs = false;
    bool performance = false;
    bool modernize = false;
    bool missing_includes = false;
};

WXDLLIMPEXP_SDK Options ReadOptions();

/// The content of the configuration file
WXDLLIMPEXP_SDK wxString BuildConfig(const Options& options, const wxString& user_config);

/// True if the first word of `command` is clangd
WXDLLIMPEXP_SDK bool IsClangd(const wxArrayString& command);

/// The file of the user, that is copied to the configuration file. Empty when CodeLite does not write one
WXDLLIMPEXP_SDK wxString GetUserConfigFile();

/// Write the configuration file. Return true if its content changed (clangd must be restarted)
WXDLLIMPEXP_SDK bool WriteConfig();

/// Change the command, so clangd uses the configuration file
WXDLLIMPEXP_SDK void AddConfigToCommand(wxArrayString& command);
} // namespace ClangdChecks
