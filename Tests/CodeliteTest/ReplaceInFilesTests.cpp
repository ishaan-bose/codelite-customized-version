#include "TextFile.hpp"
#include "fileutils.h"
#include "search_thread.h"

#include <doctest.h>
#include <fstream>
#include <iterator>
#include <string>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <vector>
#include <wx/filename.h>

namespace
{
using Columns_t = std::vector<std::pair<size_t, size_t>>;

Columns_t FindColumns(const wxString& pattern, const wxString& line)
{
    RegexLineSearch search;
    REQUIRE(search.Compile(pattern, true));
    Columns_t result;
    for (const auto& match : search.FindAll(line)) {
        result.emplace_back(match.column, match.length);
    }
    return result;
}

struct TempFile {
    wxString path = wxFileName::CreateTempFileName("cltest");
    explicit TempFile(const std::string& bytes) { std::ofstream{path.ToStdString(), std::ios::binary} << bytes; }
    ~TempFile() { ::wxRemoveFile(path); }
    std::string GetBytes() const
    {
        std::ifstream in{path.ToStdString(), std::ios::binary};
        return {std::istreambuf_iterator<char>{in}, {}};
    }
};
} // namespace

TEST_CASE("Regex search in a line: ^ is only the start of the line")
{
    CHECK(FindColumns("^ ", "    x") == Columns_t{{0, 1}});
    CHECK(FindColumns("^a", "aaa") == Columns_t{{0, 1}});
    CHECK(FindColumns("^a|b", "aabab") == Columns_t{{0, 1}, {2, 1}, {4, 1}});
}

TEST_CASE("Regex search in a line: the next match sees the text before it")
{
    CHECK(FindColumns("\\b\\w", "word two") == Columns_t{{0, 1}, {5, 1}});
    CHECK(FindColumns("a", "aaa") == Columns_t{{0, 1}, {1, 1}, {2, 1}});
    CHECK(FindColumns("x$", "xxx") == Columns_t{{2, 1}});
}

TEST_CASE("Regex search in a line: empty matches end, groups are kept")
{
    CHECK(FindColumns("x*", "axxb") == Columns_t{{1, 2}});
    CHECK(FindColumns("x*", "").empty());
    CHECK(FindColumns("^", "abc").empty());

    RegexLineSearch search;
    REQUIRE(search.Compile("(\\w)=(\\d)", true));
    const auto matches = search.FindAll("a=1 b=2");
    REQUIRE(matches.size() == 2);
    REQUIRE(matches[1].captures.size() == 3);
    CHECK(matches[1].captures[1] == "b");
    CHECK(matches[1].captures[2] == "2");
    CHECK_FALSE(search.Compile("(", true));
    CHECK(search.FindAll("(").empty());
}

TEST_CASE("TextFile: the bytes that are not changed stay the same")
{
    const std::string latin1 = "caf\xe9 = 1\r\nfoo\n";
    const std::string utf8 = "\xef\xbb\xbf"
                             "caf\xc3\xa9 foo\n";
    for (const std::string& bytes : {latin1, utf8}) {
        TempFile file{bytes};
        wxString text;
        wxFontEncoding encoding = wxFONTENCODING_UTF8;
        REQUIRE(TextFile::Read(file.path, text, encoding));
        CHECK(encoding == (bytes == latin1 ? wxFONTENCODING_ISO8859_1 : wxFONTENCODING_UTF8));

        text.Replace("foo", "bar");
        REQUIRE(TextFile::Write(file.path, text, encoding));
        std::string expected = bytes;
        expected.replace(expected.find("foo"), 3, "bar");
        CHECK(file.GetBytes() == expected);
    }
}

TEST_CASE("TextFile: a character that the encoding does not have is refused")
{
    TempFile file{"caf\xe9"};
    wxString text;
    wxFontEncoding encoding = wxFONTENCODING_UTF8;
    REQUIRE(TextFile::Read(file.path, text, encoding));
    CHECK_FALSE(TextFile::Write(file.path, text + wxString::FromUTF8("\xe2\x82\xac"), encoding));
    CHECK(file.GetBytes() == "caf\xe9");
}

#ifndef __WXMSW__
TEST_CASE("TextFile: permissions and links are kept")
{
    TempFile file{"foo"};
    const wxString link = file.path + ".link";
    REQUIRE(::symlink(file.path.mb_str().data(), link.mb_str().data()) == 0);
    REQUIRE(::chmod(file.path.mb_str().data(), 0755) == 0);
    REQUIRE(TextFile::Write(link, "bar", wxFONTENCODING_UTF8));
    CHECK(FileUtils::IsSymlink(link));
    CHECK(file.GetBytes() == "bar");
    mode_t mode = 0;
    REQUIRE(FileUtils::GetFilePermissions(file.path, mode));
    CHECK((mode & 0777) == 0755);
    ::wxRemoveFile(link);
}
#endif

#ifndef _WIN32
namespace
{
std::string ToBytes(const std::u16string& text, bool is_big_endian)
{
    std::string bytes;
    for (const char16_t unit : text) {
        const char low = static_cast<char>(unit & 0xFF);
        const char high = static_cast<char>(unit >> 8);
        bytes += is_big_endian ? high : low;
        bytes += is_big_endian ? low : high;
    }
    return bytes;
}
} // namespace

TEST_CASE("UTF-16 files: reading and writing gives the same bytes")
{
    // ASCII, two bytes, three bytes and a character outside of the first 65536
    const std::u16string text = u"int main()\r\n{ return 0; } // \u00E9 \u4F60 \U0001F600\r\n";
    for (const bool is_big_endian : {false, true}) {
        for (const bool has_mark : {false, true}) {
            CAPTURE(is_big_endian);
            CAPTURE(has_mark);
            TempFile file{ToBytes(has_mark ? u"\uFEFF" + text : text, is_big_endian)};
            const std::string before = file.GetBytes();
            wxString data;
            wxFontEncoding encoding = wxFONTENCODING_UTF8;
            REQUIRE(TextFile::Read(file.path, data, encoding));
            CHECK(encoding == (is_big_endian ? wxFONTENCODING_UTF16BE : wxFONTENCODING_UTF16LE));
            CHECK(data.Contains(wxString::FromUTF8("return 0; } // \xC3\xA9 \xE4\xBD\xA0 \xF0\x9F\x98\x80")));
            CHECK(TextFile::ReadIfWide(file.path, data));
            REQUIRE(TextFile::Write(file.path, data, encoding));
            CHECK(file.GetBytes() == before);
        }
    }
}

TEST_CASE("UTF-32 files with a mark: reading and writing gives the same bytes")
{
    using namespace std::string_literals;
    TempFile file{"\xFF\xFE\0\0a\0\0\0\x00\xF6\x01\0"s};
    const std::string before = file.GetBytes();
    wxString data;
    wxFontEncoding encoding = wxFONTENCODING_UTF8;
    REQUIRE(TextFile::Read(file.path, data, encoding));
    CHECK(encoding == wxFONTENCODING_UTF32LE);
    REQUIRE(TextFile::Write(file.path, data, encoding));
    CHECK(file.GetBytes() == before);
}

TEST_CASE("Unicode detection does not take other files for UTF-16")
{
    using namespace std::string_literals;
    const auto detect = [](const std::string& bytes) { return TextFile::DetectUnicode(bytes.data(), bytes.length()); };
    CHECK(detect("") == wxFONTENCODING_DEFAULT);
    CHECK(detect("a") == wxFONTENCODING_DEFAULT);
    CHECK(detect("int main() {}\n") == wxFONTENCODING_DEFAULT);
    CHECK(detect("text with one zero\0 in it."s) == wxFONTENCODING_DEFAULT);
    CHECK(detect("\x7F"
                 "ELF\2\1\1\0\0\0\0\0\0\0\0\0"s) == wxFONTENCODING_DEFAULT);
    CHECK(detect("\1\0\2\0\3\0\4\0"s) == wxFONTENCODING_DEFAULT);
    CHECK(detect("\xEF\xBB\xBFhello") == wxFONTENCODING_UTF8);
    CHECK(detect("\xFF\xFE") == wxFONTENCODING_UTF16LE);
    CHECK(detect("h\0i\0\n\0"s) == wxFONTENCODING_UTF16LE);
}

TEST_CASE("UTF-16 with a wrong place: the rest is kept, and the file is not changed silently")
{
    using namespace std::string_literals;
    bool is_exact = true;
    const std::string bytes = "a\0\x00\xD8"
                              "b\0c"s;
    const wxString text = TextFile::DecodeUnicode(bytes.data(), bytes.length(), wxFONTENCODING_UTF16LE, &is_exact);
    CHECK_FALSE(is_exact);
    CHECK(text == wxString(L"a\uFFFDb\uFFFD"));

    TempFile file{"\xFF\xFE"s + bytes};
    wxString data;
    wxFontEncoding encoding = wxFONTENCODING_UTF8;
    CHECK_FALSE(TextFile::Read(file.path, data, encoding));
}
#endif
