#pragma once

#include "codelite_exports.h"

#include <string>
#include <wx/filename.h>
#include <wx/fontenc.h>
#include <wx/string.h>

/// Change a text file that is not open in an editor, without damage to the rest of its text
namespace TextFile
{
/**
 * @brief find UTF-8, UTF-16 and UTF-32 by the mark at the start of the file (BOM), and UTF-16 also without a mark
 * @param mark_length [output] the length of the mark, or 0 when there is none
 * @return wxFONTENCODING_DEFAULT when it is something else, for example UTF-8 without a mark
 */
WXDLLIMPEXP_CL wxFontEncoding DetectUnicode(const char* bytes, size_t length, size_t* mark_length = nullptr);

/**
 * @brief change bytes in UTF-16 or UTF-32 into text. A wrong place in the file becomes the character U+FFFD, the rest
 * of the text is kept
 * @param is_exact [output] false when there was such a place
 */
WXDLLIMPEXP_CL wxString DecodeUnicode(const char* bytes,
                                      size_t length,
                                      wxFontEncoding encoding,
                                      bool* is_exact = nullptr);

/// Returns false if `encoding` does not have all the characters. The bytes can contain zeros (UTF-16, UTF-32)
WXDLLIMPEXP_CL bool Encode(const wxString& text, wxFontEncoding encoding, std::string& bytes);

/// UTF-16 or UTF-32, big or little endian
WXDLLIMPEXP_CL bool IsWideEncoding(wxFontEncoding encoding);

/**
 * @brief read a file that will be changed and written again. Tries UTF-16 and UTF-32 if the file looks like it (a mark
 * at the start stays in the text), `encoding`, then UTF-8 and then ISO-8859-1. An
 * encoding is used only if it gives back exactly the same bytes, so the text that is not changed stays the same on the
 * disk
 * @param encoding [input/output] the preferred encoding, and then the one that was used. Pass it to Write()
 */
WXDLLIMPEXP_CL bool Read(const wxFileName& fn, wxString& data, wxFontEncoding& encoding);

/// Read the file only if it is UTF-16 or UTF-32. This is quick for all the other files
WXDLLIMPEXP_CL bool ReadIfWide(const wxFileName& fn, wxString& data);

/**
 * @brief write a file that was read with Read(). The permissions of the file are kept, and a symbolic link stays a
 * link. Returns false, and does not touch the file, if `encoding` does not have all the characters
 */
WXDLLIMPEXP_CL bool Write(const wxFileName& fn, const wxString& data, wxFontEncoding encoding);
} // namespace TextFile
