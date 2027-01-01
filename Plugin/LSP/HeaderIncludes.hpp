// clangd offers "#include" only for headers that it has indexed (a header that no source file includes yet is not), and
// only for the first 5 unknown names of a file. This looks up such a name in the headers of the project itself
#pragma once

#include "codelite_exports.h"

#include <map>
#include <set>
#include <vector>
#include <wx/string.h>

namespace HeaderIncludes
{
/// A name that the compiler does not know
struct UnknownName {
    wxString name;
    wxString scope; ///< the namespace that it was looked up in ("a::b"), empty when none was written
};

/// A name that a text declares, at the top level or in a namespace
struct Symbol {
    wxString name;
    wxString scope; ///< "a::b"
};

/// What the code at some place can use without "::"
struct Context {
    std::set<wxString> scopes; ///< the namespaces around it, and those of "using namespace"
};

/// The name that a message of clangd misses. `rest` is the text of the line from the start of the problem on
WXDLLIMPEXP_SDK bool ParseMessage(const wxString& message, const wxString& rest, UnknownName* name);

/// The classes, enums, aliases, functions, variables and macros that `text` declares. Members of classes and forward
/// declarations are not listed
WXDLLIMPEXP_SDK std::vector<Symbol> ParseSymbols(const wxString& text);

/// The context at the end of `text`
WXDLLIMPEXP_SDK Context ParseContext(const wxString& text);

/// The line of `text` (from 0) before which a new "#include" belongs
WXDLLIMPEXP_SDK int GetIncludeLine(const wxString& text);

/// The headers below `root_dir` that declare `name`, each as it is written in an #include of `file`. Headers that
/// `file_text` includes already are left out
WXDLLIMPEXP_SDK std::vector<wxString>
Find(const wxString& root_dir, const wxString& file, const wxString& file_text, const UnknownName& name, int line);
} // namespace HeaderIncludes
