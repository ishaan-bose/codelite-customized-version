#include "Problems/RunErrors.hpp"
#include "RunDebug/SourceScan.hpp"
#include "Rust/clCargo.hpp"
#include "Rust/clRustOutput.hpp"
#include "fileutils.h"

#include <doctest.h>
#include <wx/filename.h>
#include <wx/utils.h>

namespace
{
/// A folder with a space in its name, deleted at the end
struct TempFolder {
    wxString path = wxFileName::GetTempDir() + wxString::Format("/cargo test %lu", wxGetProcessId());
    TempFolder()
    {
        path = wxFileName(path).GetFullPath(); // the separators of the system, as the code under test returns them
        wxFileName::Mkdir(path, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    }
    ~TempFolder() { wxFileName::Rmdir(path, wxPATH_RMDIR_RECURSIVE); }

    wxString Write(const wxString& name, const wxString& text) const
    {
        const wxFileName file(path + "/" + name);
        file.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        CHECK(FileUtils::WriteFileContent(file, text));
        return file.GetFullPath();
    }
};

const char* const kMetadata = R"json({
  "packages": [{
    "name": "my-app", "id": "path+file:///p#my-app@0.1.0", "manifest_path": "/p/Cargo.toml",
    "default_run": null, "dependencies": [],
    "targets": [
      {"kind": ["lib"], "crate_types": ["lib"], "name": "my_app", "src_path": "/p/src/lib.rs"},
      {"kind": ["bin"], "crate_types": ["bin"], "name": "my-app", "src_path": "/p/src/main.rs"},
      {"kind": ["bin"], "crate_types": ["bin"], "name": "tool", "src_path": "/p/src/bin/tool.rs"},
      {"kind": ["test"], "crate_types": ["bin"], "name": "t1", "src_path": "/p/tests/t1.rs"}
    ]}],
  "workspace_members": ["path+file:///p#my-app@0.1.0"],
  "workspace_default_members": ["path+file:///p#my-app@0.1.0"],
  "workspace_root": "/p", "target_directory": "/p/target", "version": 1})json";
} // namespace

TEST_CASE("Cargo: names, editions and toolchains")
{
    CHECK(clCargo::CheckProjectName("my_project").empty());
    CHECK(clCargo::CheckProjectName("my-project2").empty());
    CHECK_FALSE(clCargo::CheckProjectName("").empty());
    CHECK_FALSE(clCargo::CheckProjectName("2nd").empty());
    CHECK_FALSE(clCargo::CheckProjectName("my project").empty());
    CHECK_FALSE(clCargo::CheckProjectName("fn").empty());
    CHECK_FALSE(clCargo::CheckProjectName("test").empty());

    CHECK_EQ(clCargo::GetCrateName("my-project"), "my_project");
    CHECK_EQ(clCargo::GetMainFunction("/p/target/debug/my-app"), "my_app::main");

    CHECK_EQ(clCargo::ParseEdition("[package]\nname = \"a\"\nedition = \"2018\"\n"), "2018");
    CHECK(clCargo::ParseEdition("[package]\nname = \"a\"\n").empty());
    CHECK_EQ(
        clCargo::ParseDefaultToolchain("version = \"12\"\ndefault_toolchain = \"stable-x86_64-unknown-linux-gnu\"\n"),
        "stable-x86_64-unknown-linux-gnu");
}

TEST_CASE("Cargo: the folders of a project")
{
    TempFolder folder;
    folder.Write("Cargo.toml", "[package]\nname = \"a\"\nedition = \"2021\"\n");
    const wxString source = folder.Write("src/main.rs", "fn main() {}\n");
    CHECK(clCargo::IsProject(folder.path));
    CHECK_FALSE(clCargo::IsProject(folder.path + "/src"));
    CHECK_EQ(clCargo::FindProject(source), folder.path);
    CHECK(clCargo::FindProject(source, folder.path + "/src").empty());
    CHECK(clCargo::HasProjectCode(folder.path));
    CHECK_EQ(clCargo::GetEdition(source), "2021");
    CHECK_EQ(clCargo::GetEdition("/nowhere/a.rs"), "2024");
}

TEST_CASE("Cargo: what a project contains")
{
    CHECK_FALSE(clCargo::ParseInfo("error: something"));
    const auto info = clCargo::ParseInfo(kMetadata);
    REQUIRE(info);
    CHECK_EQ(info->workspace_root, "/p");
    CHECK_EQ(info->targets.size(), 4);

    const auto* target = clCargo::FindTargetToRun(*info, "/p/src/bin/tool.rs");
    REQUIRE(target);
    CHECK_EQ(target->name, "tool");
#ifdef __WXMSW__
    const wxString exe = ".exe";
#else
    const wxString exe;
#endif
    CHECK_EQ(clCargo::GetUsualProgram(*info, *target, false), "/p/target/debug/tool" + exe);
    CHECK_EQ(clCargo::GetUsualProgram(*info, *target, true), "/p/target/release/tool" + exe);

    target = clCargo::FindTestTarget(*info, "/p/tests/t1.rs");
    REQUIRE(target);
    CHECK_EQ(target->name, "t1");
    CHECK(clCargo::HasSource(*info, "/p/src/main.rs"));
    CHECK_FALSE(clCargo::HasSource(*info, "/q/src/main.rs"));
}

TEST_CASE("Cargo: the program that a build made")
{
    const auto info = clCargo::ParseInfo(kMetadata);
    REQUIRE(info);
    const auto* target = clCargo::FindTargetToRun(*info, "/p/src/main.rs");
    REQUIRE(target);
    const wxString message =
        R"json({"reason":"compiler-artifact","package_id":"path+file:///p#my-app@0.1.0",)json"
        R"json("manifest_path":"/p/Cargo.toml","target":{"kind":["bin"],"crate_types":["bin"],)json"
        R"json("name":"my-app","src_path":"/p/src/main.rs"},"profile":{"test":false},)json"
        R"json("filenames":["/x/my-app"],"executable":"/x/my-app","fresh":false})json";
    CHECK_EQ(clCargo::ParseProgram(message + "\n{\"reason\":\"build-finished\",\"success\":true}\n", *target, false),
             "/x/my-app");
    CHECK(clCargo::ParseProgram(message, *target, true).empty());
    CHECK(clCargo::ParseProgram("text\n", *target, false).empty());
}

TEST_CASE("Rust output: errors and warnings with their places")
{
    using Kind = clRustOutput::Kind;
    clRustOutput output;
    CHECK(output.Add("   Compiling demo v0.1.0 (/p)").kind == Kind::kOther);
    CHECK(output.Add("error[E0308]: mismatched types").kind == Kind::kError);
    auto line = output.Add("  --> src/main.rs:4:21");
    CHECK(line.kind == Kind::kPlace);
    CHECK_EQ(line.file, "src/main.rs");
    CHECK_EQ(line.line, 4);
    CHECK_EQ(line.column, 21);
    CHECK(output.Add("   |").kind == Kind::kOther);
    CHECK(output.Add("warning: unused variable: `x`").kind == Kind::kWarning);
    CHECK(output.Add(" --> src/main.rs:2:9").kind == Kind::kPlace);
    // The summaries are not errors of their own
    CHECK(output.Add("error: could not compile `demo` (bin \"demo\") due to 1 previous error").kind == Kind::kOther);
    CHECK_FALSE(output.HasTests());
}

TEST_CASE("Rust output: tests")
{
    clRustOutput output;
    output.Add("test result: ok. 3 passed; 0 failed; 0 ignored; 0 measured; 0 filtered out; finished in 0.00s");
    output.Add("test result: FAILED. 1 passed; 2 failed; 0 ignored; 0 measured; 0 filtered out; finished in 0.00s");
    CHECK(output.HasTests());
    CHECK_EQ(output.GetPassedTests(), 4);
    CHECK_EQ(output.GetFailedTests(), 2);
}

TEST_CASE("RunErrors: a Rust panic")
{
    const auto errors = RunErrors::Parse("thread 'main' (12345) panicked at src/main.rs:3:9:\n"
                                         "index out of bounds: the len is 3 but the index is 7\n"
                                         "note: run with `RUST_BACKTRACE=1` environment variable\n"
                                         "thread 'main' panicked at /p/a.rs:8:1:\n"
                                         "oh no\n"
                                         "thread 'main' panicked at /rustc/abc/library/core/src/x.rs:1:1:\n"
                                         "hidden\n");
    REQUIRE_EQ(errors.size(), 2);
    CHECK_EQ(errors[0].file, "src/main.rs");
    CHECK_EQ(errors[0].line, 3);
    CHECK_EQ(errors[0].column, 9);
    CHECK_EQ(errors[0].message, "index out of bounds: the len is 3 but the index is 7");
    CHECK_EQ(errors[1].message, "oh no");
}

TEST_CASE("SourceScan: Rust")
{
    using namespace SourceScan;
    CHECK(GetLanguage("a.rs") == Language::RUST);
    const std::string text = "// fn main() {}\n"
                             "const S: &str = r#\"fn main() \"quoted\" \"#;\n"
                             "fn life<'a>(x: &'a str) -> char { '\"' }\n"
                             "async fn helper() {}\n"
                             "fn main() {\n"
                             "}\n"
                             "#[cfg(test)]\n"
                             "mod tests {\n"
                             "    #[test]\n"
                             "    fn works() {}\n"
                             "    #[tokio::test]\n"
                             "    async fn waits() {}\n"
                             "    // #[test]\n"
                             "    fn no_test() {}\n"
                             "}\n"
                             "#[test]\n"
                             "#[should_panic(expected = \"x\")]\n"
                             "fn top() {}\n";
    CHECK_EQ(FindMainLine(text, Language::RUST), 4);
    CHECK_EQ(FindMainLine("fn my_main() {}\n", Language::RUST), -1);
    const auto tests = FindRustTests(text);
    REQUIRE_EQ(tests.size(), 3);
    CHECK_EQ(tests[0].name, "tests::works");
    CHECK_EQ(tests[0].line, 9);
    CHECK_EQ(tests[1].name, "tests::waits");
    CHECK_EQ(tests[2].name, "top");
    CHECK_EQ(tests[2].line, 17);
}
