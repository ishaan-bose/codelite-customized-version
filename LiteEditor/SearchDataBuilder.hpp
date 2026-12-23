#pragma once

#include "search_thread.h"
#include "sessionmanager.h"

/// Makes the request for the search thread from the choices of the user. Used by the Search view and by the "Find in
/// Files" window
namespace SearchDataBuilder
{
/// The places for "Search in" that have a name, for example "<Workspace Folder>", in the language of the user
wxArrayString GetNamedPlaces();

/// The folders in `where` that do not exist. Build() ignores them
wxArrayString GetMissingFolders(const wxString& where);

/// Make the request. `where` is a list of folders and places, with a semicolon between them. An entry that starts with
/// a minus is a pattern to exclude
SearchData Build(const FindInFilesSession& options, const wxString& where);
} // namespace SearchDataBuilder
