#include "TextFile.hpp"

#include "fileutils.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <wx/ffile.h>
#include <wx/log.h>
#include <wx/strconv.h>

namespace
{
constexpr char32_t kWrongCharacter = 0xFFFD;

size_t UnitSize(wxFontEncoding encoding)
{
    return encoding == wxFONTENCODING_UTF32LE || encoding == wxFONTENCODING_UTF32BE ? 4 : 2;
}

bool IsBigEndian(wxFontEncoding encoding)
{
    return encoding == wxFONTENCODING_UTF16BE || encoding == wxFONTENCODING_UTF32BE;
}

void AppendUnit(std::string& bytes, uint32_t unit, size_t size, bool is_big_endian)
{
    for (size_t i = 0; i < size; ++i) {
        const size_t shift = 8 * (is_big_endian ? size - 1 - i : i);
        bytes += static_cast<char>((unit >> shift) & 0xFF);
    }
}

bool IsHighSurrogate(uint32_t unit) { return unit >= 0xD800 && unit < 0xDC00; }
bool IsLowSurrogate(uint32_t unit) { return unit >= 0xDC00 && unit < 0xE000; }

std::string EncodeWide(const wxString& text, wxFontEncoding encoding)
{
    const std::wstring source = text.ToStdWstring();
    const size_t size = UnitSize(encoding);
    const bool is_big_endian = IsBigEndian(encoding);
    std::string bytes;
    bytes.reserve(source.length() * size);
    for (size_t i = 0; i < source.length(); ++i) {
        uint32_t c = static_cast<uint32_t>(source[i]);
        // On Windows a wchar_t is already UTF-16
        if (IsHighSurrogate(c) && i + 1 < source.length() && IsLowSurrogate(static_cast<uint32_t>(source[i + 1]))) {
            c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<uint32_t>(source[++i]) - 0xDC00);
        }
        if (size == 2 && c > 0xFFFF) {
            AppendUnit(bytes, 0xD800 + ((c - 0x10000) >> 10), size, is_big_endian);
            AppendUnit(bytes, 0xDC00 + ((c - 0x10000) & 0x3FF), size, is_big_endian);
        } else {
            AppendUnit(bytes, c, size, is_big_endian);
        }
    }
    return bytes;
}

/// UTF-16 without a mark: source code is mostly ASCII, so every second byte is mostly zero, and the others never
bool LooksLikeUtf16(const char* bytes, size_t length, wxFontEncoding encoding)
{
    if (length < 4 || length % 2 != 0) {
        return false;
    }
    const size_t high = IsBigEndian(encoding) ? 0 : 1;
    size_t ascii = 0;
    for (size_t i = 0; i < length; i += 2) {
        const auto low_byte = static_cast<unsigned char>(bytes[i + 1 - high]);
        if (bytes[i + high] == 0) {
            const bool is_text = (low_byte >= 0x20 && low_byte != 0x7F) || (low_byte >= '\t' && low_byte <= '\r');
            if (!is_text) {
                return false;
            }
            ++ascii;
        }
    }
    if (ascii * 5 < length / 2) {
        return false;
    }
    bool is_exact = false;
    TextFile::DecodeUnicode(bytes, length, encoding, &is_exact);
    return is_exact;
}
} // namespace

bool TextFile::IsWideEncoding(wxFontEncoding encoding)
{
    return encoding == wxFONTENCODING_UTF16LE || encoding == wxFONTENCODING_UTF16BE ||
           encoding == wxFONTENCODING_UTF32LE || encoding == wxFONTENCODING_UTF32BE;
}

wxFontEncoding TextFile::DetectUnicode(const char* bytes, size_t length, size_t* mark_length)
{
    using namespace std::string_view_literals;
    const std::string_view start{bytes, std::min<size_t>(length, 4)};
    // UTF-32LE starts like UTF-16LE, so it comes first
    for (const auto& [mark, encoding] : {std::pair{"\xFF\xFE\0\0"sv, wxFONTENCODING_UTF32LE},
                                         std::pair{"\0\0\xFE\xFF"sv, wxFONTENCODING_UTF32BE},
                                         std::pair{"\xFF\xFE"sv, wxFONTENCODING_UTF16LE},
                                         std::pair{"\xFE\xFF"sv, wxFONTENCODING_UTF16BE},
                                         std::pair{"\xEF\xBB\xBF"sv, wxFONTENCODING_UTF8}}) {
        if (start.starts_with(mark)) {
            if (mark_length) {
                *mark_length = mark.length();
            }
            return encoding;
        }
    }
    if (mark_length) {
        *mark_length = 0;
    }
    for (const wxFontEncoding encoding : {wxFONTENCODING_UTF16LE, wxFONTENCODING_UTF16BE}) {
        if (LooksLikeUtf16(bytes, length, encoding)) {
            return encoding;
        }
    }
    return wxFONTENCODING_DEFAULT;
}

wxString TextFile::DecodeUnicode(const char* bytes, size_t length, wxFontEncoding encoding, bool* is_exact)
{
    const size_t size = UnitSize(encoding);
    const bool is_big_endian = IsBigEndian(encoding);
    const auto get_unit = [&](size_t where) {
        uint32_t unit = 0;
        for (size_t i = 0; i < size; ++i) {
            const auto byte = static_cast<unsigned char>(bytes[where + (is_big_endian ? i : size - 1 - i)]);
            unit = (unit << 8) | byte;
        }
        return unit;
    };

    bool is_ok = length % size == 0;
    std::wstring text;
    text.reserve(length / size);
    for (size_t i = 0; i + size <= length; i += size) {
        uint32_t c = get_unit(i);
        if (size == 2 && IsHighSurrogate(c) && i + 4 <= length && IsLowSurrogate(get_unit(i + 2))) {
            i += 2;
            c = 0x10000 + ((c - 0xD800) << 10) + (get_unit(i) - 0xDC00);
        } else if (IsHighSurrogate(c) || IsLowSurrogate(c) || c > 0x10FFFF) {
            c = kWrongCharacter;
            is_ok = false;
        }
        if (sizeof(wchar_t) == 2 && c > 0xFFFF) {
            text += static_cast<wchar_t>(0xD800 + ((c - 0x10000) >> 10));
            text += static_cast<wchar_t>(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            text += static_cast<wchar_t>(c);
        }
    }
    if (length % size != 0) {
        text += static_cast<wchar_t>(kWrongCharacter);
    }
    if (is_exact) {
        *is_exact = is_ok;
    }
    return text;
}

bool TextFile::Encode(const wxString& text, wxFontEncoding encoding, std::string& bytes)
{
    if (IsWideEncoding(encoding)) {
        bytes = EncodeWide(text, encoding);
        return true;
    }
    const wxCSConv conv(encoding);
    if (!conv.IsOk()) {
        return false;
    }
    const wxCharBuffer buffer = encoding == wxFONTENCODING_UTF8 ? text.mb_str(wxConvUTF8) : text.mb_str(conv);
    bytes.assign(buffer.data() ? buffer.data() : "", buffer.length());
    return text.empty() || !bytes.empty();
}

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

    if (const wxFontEncoding unicode = DetectUnicode(bytes.data(), bytes.length()); IsWideEncoding(unicode)) {
        bool is_exact = false;
        const wxString text = DecodeUnicode(bytes.data(), bytes.length(), unicode, &is_exact);
        if (!is_exact) {
            return false;
        }
        data = text;
        encoding = unicode;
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
        if (!text.empty() && Encode(text, candidate, again) && again == bytes) {
            data = text;
            encoding = candidate;
            return true;
        }
    }
    return false;
}

bool TextFile::ReadIfWide(const wxFileName& fn, wxString& data)
{
    {
        wxLogNull no_log;
        wxFFile fp(fn.GetFullPath(), "rb");
        char start[4] = {};
        const size_t length = fp.IsOpened() ? fp.Read(start, sizeof(start)) : 0;
        const std::string_view text{start, length};
        // Without a mark: one of the first two letters is an ASCII letter
        if (!IsWideEncoding(DetectUnicode(start, length)) && text.find('\0') == std::string_view::npos) {
            return false;
        }
    }
    wxFontEncoding encoding = wxFONTENCODING_UTF8;
    return Read(fn, data, encoding) && IsWideEncoding(encoding);
}

bool TextFile::Write(const wxFileName& fn, const wxString& data, wxFontEncoding encoding)
{
    std::string bytes;
    if (!Encode(data, encoding, bytes)) {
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
