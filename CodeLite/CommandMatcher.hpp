#pragma once

#include "codelite_exports.h"

#include <optional>
#include <wx/arrstr.h>
#include <wx/string.h>

/// Matching and ranking for the lists that the user filters by typing words, like the Command Palette
namespace CommandMatcher
{
/// The number of letters to change, add, remove or swap to make `a` from `b`. Stops above `limit`: the result is then
/// `limit + 1`
WXDLLIMPEXP_CL size_t EditDistance(const wxString& a, const wxString& b, size_t limit);

/// Does an entry match what the user typed? Return its score (a higher one is a better match), or nothing.
///
/// The case does not matter, the words can be in any order, and small typing errors are forgiven.
/// @param query what the user typed
/// @param name the name of the command, for example "Zoom In"
/// @param path where it is, for example "View > Appearance"
/// @param aliases other names that find it too, for example its name in an older version
WXDLLIMPEXP_CL std::optional<int>
Match(const wxString& query, const wxString& name, const wxString& path, const wxArrayString& aliases = {});
} // namespace CommandMatcher
