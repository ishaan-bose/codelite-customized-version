#pragma once

#include "codelite_exports.h"

#include <wx/filename.h>
#include <wx/fontenc.h>
#include <wx/string.h>

/// Change a text file that is not open in an editor, without damage to the rest of its text
namespace TextFile
{
/**
 * @brief read a file that will be changed and written again. Tries `encoding`, then UTF-8 and then ISO-8859-1. An
 * encoding is used only if it gives back exactly the same bytes, so the text that is not changed stays the same on the
 * disk
 * @param encoding [input/output] the preferred encoding, and then the one that was used. Pass it to Write()
 */
WXDLLIMPEXP_CL bool Read(const wxFileName& fn, wxString& data, wxFontEncoding& encoding);

/**
 * @brief write a file that was read with Read(). The permissions of the file are kept, and a symbolic link stays a
 * link. Returns false, and does not touch the file, if `encoding` does not have all the characters
 */
WXDLLIMPEXP_CL bool Write(const wxFileName& fn, const wxString& data, wxFontEncoding encoding);
} // namespace TextFile
