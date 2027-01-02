#pragma once

#include "codelite_exports.h"

#include <wx/arrstr.h>
#include <wx/string.h>

/// The extra checks of clangd that the user can switch on in the preferences.
///
/// clangd reads them only from a configuration file. CodeLite does not change the file of the user
/// (~/.config/clangd/config.yaml), because other editors use it too: it writes its own file, which has the checks and
/// then the content of the user's file, and starts clangd with that file.
///
/// Windows: clangd can not be told where its configuration file is, so CodeLite keeps a marked part at the start of
/// %LocalAppData%\clangd\config.yaml. Other editors read that file too, so it is only written when there was no file,
/// or when the user switched on a check. Nothing is written on macOS
namespace ClangdChecks
{
struct Options {
    bool unused_code = true;
    bool common_mistakes = true; // warnings for silly mistakes, and CodeLite's own checks
    bool bugs = false;
    bool performance = false;
    bool modernize = false;
    bool missing_includes = false;
};

WXDLLIMPEXP_SDK Options ReadOptions();

/// The content of the configuration file
WXDLLIMPEXP_SDK wxString BuildConfig(const Options& options, const wxString& user_config);

/// `file` with the marked part of CodeLite replaced by `config`. The lines of the user stay as they are, after it, so
/// they win. An empty `config` removes the part
WXDLLIMPEXP_SDK wxString MergeIntoUserConfig(const wxString& file, const wxString& config);

/// True if the first word of `command` is clangd
WXDLLIMPEXP_SDK bool IsClangd(const wxArrayString& command);

/// The file of the user, that is copied to the configuration file. Empty when CodeLite does not write one
WXDLLIMPEXP_SDK wxString GetUserConfigFile();

/// Write the configuration file. Return true if its content changed (clangd must be restarted)
WXDLLIMPEXP_SDK bool WriteConfig();

/// Change the command, so clangd uses the configuration file
WXDLLIMPEXP_SDK void AddConfigToCommand(wxArrayString& command);
} // namespace ClangdChecks
