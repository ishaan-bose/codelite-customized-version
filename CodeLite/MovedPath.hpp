#pragma once

#include <optional>
#include <wx/filename.h>
#include <wx/string.h>

/// `from` (a file or a folder) was moved to `to`. Return the new path of `path` when it is the moved file, or a file
/// inside the moved folder
inline std::optional<wxString> GetMovedPath(const wxString& path, const wxString& from, const wxString& to)
{
    if (from.empty()) {
        return std::nullopt;
    }
    if (path == from) {
        return to;
    }
    wxString rest;
    if (path.StartsWith(from + wxFileName::GetPathSeparator(), &rest)) {
        return to + wxFileName::GetPathSeparator() + rest;
    }
    return std::nullopt;
}
