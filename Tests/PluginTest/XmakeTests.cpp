#include "Xmake/clXmake.hpp"
#include "clTempFile.hpp"
#include "fileutils.h"

#include <doctest.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

namespace
{
/// A folder with a space in its name, deleted at the end
struct TempFolder {
    wxString path = wxFileName::GetTempDir() + wxString::Format("/xmake test %lu", wxGetProcessId());
    TempFolder() { wxFileName::Mkdir(path, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL); }
    ~TempFolder() { wxFileName::Rmdir(path, wxPATH_RMDIR_RECURSIVE); }
};

wxString Read(const wxString& path)
{
    wxString text;
    FileUtils::ReadFileContent(wxFileName(path), text);
    return text;
}
} // namespace

TEST_CASE("Xmake: version")
{
    const auto version = clXmake::ParseVersion("xmake v3.1.3+20261225, A cross-platform build utility based on Lua");
    REQUIRE(version);
    CHECK(version->first == 3);
    CHECK(version->second == 1);
    CHECK_FALSE(clXmake::ParseVersion("sh: 1: xmake: not found"));
}

TEST_CASE("Xmake: project names")
{
    CHECK(clXmake::CheckProjectName("My Project-2").empty());
    CHECK(clXmake::CheckProjectName(wxString::FromUTF8("Größe")).empty());
    for (const char* name : {"", "  ", "a/b", "a\"b", "a%b", "$(x)", ".hidden", "-x", "a\nb"}) {
        CAPTURE(name);
        CHECK_FALSE(clXmake::CheckProjectName(name).empty());
    }
    CHECK(clXmake::GetTargetName(" My Project ") == "My-Project");
}

TEST_CASE("Xmake: create and find a project")
{
    const TempFolder temp;
    const wxString folder = temp.path + "/My Game";
    wxString error;
    const wxString source = clXmake::CreateProject(folder, "My Game", clXmake::Language::kCxx, error);
    CHECK(error.empty());
    CHECK(source == folder + "/src/main.cpp");
    CHECK(Read(source).Contains("int main()"));
    CHECK(Read(folder + "/xmake.lua").Contains("target(\"My-Game\")"));
    CHECK(Read(folder + "/xmake.lua").Contains("add_files(\"src/**.cpp\")"));

    // The files of the user are never replaced
    CHECK(clXmake::CreateProject(folder, "My Game", clXmake::Language::kCxx, error).empty());
    CHECK_FALSE(error.empty());

    CHECK(clXmake::IsProject(folder));
    CHECK_FALSE(clXmake::IsProject(temp.path));
    CHECK(clXmake::FindProject(source) == folder);
    CHECK(clXmake::FindProject(source, folder) == folder);
    CHECK(clXmake::FindProject(source, folder + "/src").empty());

    const wxString c_source = clXmake::CreateProject(temp.path + "/c", "c", clXmake::Language::kC, error);
    CHECK(c_source.EndsWith("/src/main.c"));
    CHECK(Read(temp.path + "/c/xmake.lua").Contains("set_languages(\"c17\")"));
}

TEST_CASE("Xmake: the program to start")
{
    // An empty list of Lua is an empty object
    const auto info = clXmake::ParseInfo(R"({"missing":{},"targets":[
        {"name":"core","kind":"static","file":"/p/libcore.a","default":true,"sources":["/p/core.cpp"]},
        {"name":"tests","kind":"binary","file":"/p/tests","default":false,"sources":["/p/t.cpp"]},
        {"name":"app","kind":"binary","file":"/p/my app","default":true,"sources":["/p/a.cpp","/p/b.cpp"]}]})");
    REQUIRE(info);
    CHECK(info->missing.empty());
    REQUIRE(clXmake::FindTargetToRun(*info, "") != nullptr);
    CHECK(clXmake::FindTargetToRun(*info, "")->file == "/p/my app");
    CHECK(clXmake::FindTargetToRun(*info, "/p/core.cpp")->name == "app");
    CHECK(clXmake::FindTargetToRun(*info, "/p/t.cpp")->name == "tests");
    CHECK(clXmake::HasSource(*info, "/p/b.cpp"));
    CHECK_FALSE(clXmake::HasSource(*info, "/p/c.cpp"));

    const auto library =
        clXmake::ParseInfo(R"({"missing":["fmt","sdl2 >=2.0"],"targets":[{"name":"l","kind":"shared"}]})");
    REQUIRE(library);
    CHECK(library->missing.size() == 2);
    CHECK(clXmake::FindTargetToRun(*library, "") == nullptr);

    CHECK_FALSE(clXmake::ParseInfo(""));
    CHECK_FALSE(clXmake::ParseInfo("error: something"));
    CHECK_FALSE(clXmake::ParseInfo("[]"));
}
