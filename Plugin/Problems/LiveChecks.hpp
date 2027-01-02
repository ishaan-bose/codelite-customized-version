#pragma once

#include "LSP/basic_types.h"
#include "codelite_exports.h"

#include <string>
#include <vector>
#include <wx/string.h>

/// What CodeLite adds to the problems that the language server finds while the user types
namespace LiveChecks
{
/// Add the problems of SillyChecks and mark the first cause of other problems. Only for C and C++ files that are open
WXDLLIMPEXP_SDK void Add(const wxString& path, std::vector<LSP::Diagnostic>& diagnostics);

/// Mark "Start here" on a problem that others follow from. `lines` are the lines of the file
WXDLLIMPEXP_SDK void MarkFirstCauses(const std::vector<std::string>& lines,
                                     std::vector<LSP::Diagnostic>& diagnostics);
} // namespace LiveChecks
