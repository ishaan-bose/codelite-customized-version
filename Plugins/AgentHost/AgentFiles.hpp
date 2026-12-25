#pragma once

#include <optional>
#include <string>
#include <wx/string.h>

/// Reading and writing files in folders that an agent can change. An agent could put a link there that leads to a file
/// of the user, so no link inside the folder is followed.
namespace AgentFiles
{
/// Write `root`/`relative`, and make the missing folders. False if a link is in the way, or it does not work
bool WriteInside(const wxString& root, const wxString& relative, const std::string& content);

/// The content of `root`/`relative`, or nullopt if it is not a normal file, is too large or a link is in the way
std::optional<std::string>
ReadInside(const wxString& root, const wxString& relative, size_t max_size = 4 * 1024 * 1024);

/// Make a folder that only the user can read. False if it exists and belongs to somebody else, or is a link
bool MakePrivateFolder(const wxString& path);
} // namespace AgentFiles
