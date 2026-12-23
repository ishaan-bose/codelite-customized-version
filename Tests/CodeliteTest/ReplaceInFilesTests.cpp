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
