#pragma once

#include "LSP/LanguageServerEntry.h"
#include "clEnvironment.hpp"
#include "codelite_exports.h"

#include <optional>
#include <wx/string.h>

class IEditor;

/// The language server of Rust. CodeLite sets it up by itself when Rust is on this computer.
///
/// It runs code of the project as soon as it starts: the build scripts and the macros. So it starts only in a project
/// that the user trusts, see clCargoProject::MayStartTools().
namespace RustAnalyzer
{
/// The name of the server in the language servers configuration
WXDLLIMPEXP_SDK extern const wxString NAME;

/// Where the server works
struct Place {
    wxString folder;
    wxString file; // a file without a project. Then `folder` is an empty folder: nothing in it is run
    bool operator==(const Place&) const = default;
};

/// Write the server to the language servers configuration. A server that the user chose stays. `enable`: also when it
/// was switched off, because Rust is new on this computer. Returns true when something changed
WXDLLIMPEXP_SDK bool Configure(bool enable);

/// The place for the open workspace, or for this editor (can be nullptr). Nothing: there is no Rust project or file, or
/// the file belongs to a library, and then the server that runs already knows it
WXDLLIMPEXP_SDK std::optional<Place> FindPlace(IEditor* editor);

/// The options for the start of the server. The ones of the user (JSON) win
WXDLLIMPEXP_SDK wxString GetInitOptions(const Place& place, const wxString& user_options);

/// Its environment: where Rust is, and no internet
WXDLLIMPEXP_SDK void AddEnvironment(clEnvList_t& environment);
} // namespace RustAnalyzer
