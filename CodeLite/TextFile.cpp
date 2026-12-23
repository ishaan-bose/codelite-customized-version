#include "TextFile.hpp"

#include "fileutils.h"

#include <cstdlib>
#include <string>
#include <wx/ffile.h>
#include <wx/log.h>
#include <wx/strconv.h>

namespace
{
bool EncodeText(const wxString& text, wxFontEncoding encoding, std::string& bytes)
{
    const wxCSConv conv(encoding);
    if (!conv.IsOk()) {
        return false;
    }
    const wxCharBuffer buffer = encoding == wxFONTENCODING_UTF8 ? text.mb_str(wxConvUTF8) : text.mb_str(conv);
    bytes.assign(buffer.data() ? buffer.data() : "", buffer.length());
    return text.empty() || !bytes.empty();
}
} // namespace

bool TextFile::Read(const wxFileName& fn, wxString& data, wxFontEncoding& encoding)
{
    wxLogNull no_log;
    data.clear();
    wxFFile fp(fn.GetFullPath(), "rb");
    if (!fp.IsOpened() || fp.Length() < 0 || fp.Length() > (100 << 20)) {
        return false;
    }
    std::string bytes(static_cast<size_t>(fp.Length()), '\0');
    if (fp.Read(bytes.data(), bytes.length()) != bytes.length()) {
        return false;
    }
    if (bytes.empty()) {
        return true;
    }

    for (const wxFontEncoding candidate : {encoding, wxFONTENCODING_UTF8, wxFONTENCODING_ISO8859_1}) {
        const wxCSConv conv(candidate);
        if (!conv.IsOk()) {
            continue;
        }
        const wxString text = candidate == wxFONTENCODING_UTF8 ? wxString(bytes.data(), wxConvUTF8, bytes.length())
                                                               : wxString(bytes.data(), conv, bytes.length());
        std::string again;
        if (!text.empty() && EncodeText(text, candidate, again) && again == bytes) {
            data = text;
            encoding = candidate;
            return true;
        }
    }
    return false;
}

bool TextFile::Write(const wxFileName& fn, const wxString& data, wxFontEncoding encoding)
{
    std::string bytes;
    if (!EncodeText(data, encoding, bytes)) {
        return false;
    }

    // The new file replaces the old one: do not replace a link with a file, and keep the permissions
    wxFileName target = fn;
#ifndef __WXMSW__
    if (char* real_path = ::realpath(fn.GetFullPath().mb_str(wxConvUTF8).data(), nullptr)) {
        target = wxFileName(wxString::FromUTF8(real_path));
        ::free(real_path);
    }
#endif
    mode_t permissions = 0;
    const bool has_permissions = FileUtils::GetFilePermissions(target, permissions);
    if (!FileUtils::WriteFileContentRaw(target, bytes)) {
        return false;
    }
    if (has_permissions) {
        FileUtils::SetFilePermissions(target, permissions);
    }
    return true;
}
