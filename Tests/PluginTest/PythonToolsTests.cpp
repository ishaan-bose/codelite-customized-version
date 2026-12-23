#include "LSP/PythonTools.hpp"

#include <doctest.h>
#include <wx/ffile.h>
#include <wx/filename.h>

namespace
{
void CreateFile(const wxString& path)
{
    REQUIRE(wxFileName::Mkdir(wxFileName(path).GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL));
    wxFFile file(path, "w");
    REQUIRE(file.IsOpened());
}
} // namespace

TEST_CASE("Python tools: configuration section")
{
    const wxString options = R"({"basedpyright": {"analysis": {"typeCheckingMode": "basic"}}})";
    CHECK(PythonTools::GetConfigurationSection(options, "basedpyright.analysis.typeCheckingMode") == "basic");
    CHECK(PythonTools::GetConfigurationSection(options, "basedpyright").contains("analysis"));
    CHECK(PythonTools::GetConfigurationSection(options, "").contains("basedpyright"));

    // unknown sections, a value that is not an object, and broken options
    CHECK(PythonTools::GetConfigurationSection(options, "python").is_null());
    CHECK(PythonTools::GetConfigurationSection(options, "basedpyright.analysis.typeCheckingMode.x").is_null());
    CHECK(PythonTools::GetConfigurationSection("", "python").is_null());
    CHECK(PythonTools::GetConfigurationSection("{", "").is_null());
}

#ifndef __WXMSW__
TEST_CASE("Python tools: find the virtual environment")
{
    const wxString root = wxFileName::CreateTempFileName("cl-python");
    REQUIRE(wxRemoveFile(root));
    CreateFile(root + "/app/.venv/bin/python");
    CreateFile(root + "/app/src/pkg/a.py");
    CreateFile(root + "/other/b.py");

    CHECK(PythonTools::FindVirtualEnvironment(root + "/app") == root + "/app/.venv/bin/python");
    CHECK(PythonTools::FindVirtualEnvironment(root + "/app/src/pkg") == root + "/app/.venv/bin/python");
    CHECK(PythonTools::FindVirtualEnvironment(root + "/other").empty());
    CHECK(PythonTools::FindVirtualEnvironment("").empty());

    // The project of the virtual environment
    CHECK(PythonTools::GetProjectFolder(root + "/app", root + "/app/.venv/bin/python") == root + "/app");
    CHECK(PythonTools::GetProjectFolder(root + "/app/src/pkg", root + "/app/.venv/bin/python") == root + "/app");
    CHECK(PythonTools::GetProjectFolder(root + "/app", "/usr/bin/python3").empty());
    CHECK(PythonTools::GetProjectFolder(root + "/other", "").empty());

    wxFileName::Rmdir(root, wxPATH_RMDIR_RECURSIVE);
}
#endif
