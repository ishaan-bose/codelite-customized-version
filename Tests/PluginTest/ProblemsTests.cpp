#include "LSP/ClangdChecks.hpp"
#include "Problems/ProblemsModel.hpp"
#include "Problems/RunErrors.hpp"

#include <doctest.h>

namespace
{
LSP::Diagnostic MakeDiagnostic(int line, int severity, const std::string& message, const std::string& source = "clang")
{
    nlohmann::json json = {
        {"range", {{"start", {{"line", line}, {"character", 1}}}, {"end", {{"line", line}, {"character", 4}}}}},
        {"message", message},
        {"severity", severity}};
    if (!source.empty()) {
        json["source"] = source;
    }
    LSP::Diagnostic diagnostic;
    diagnostic.FromJSON(json);
    return diagnostic;
}

Problem MakeBuildProblem(const wxString& path, int line, Problem::Kind kind = Problem::Kind::ERROR_KIND)
{
    Problem problem;
    problem.kind = kind;
    problem.origin = Problem::Origin::BUILD;
    problem.path = path;
    problem.range = LSP::Range{{line, 0}, {line, 0}};
    problem.message = "from the build";
    return problem;
}
} // namespace

TEST_CASE("RunErrors: a Python exception")
{
    // The last line of the user's code is reported, not the line of the library
    const auto errors = RunErrors::Parse("$ python3 /home/me/a.py\n"
                                         "Traceback (most recent call last):\n"
                                         "  File \"/home/me/a.py\", line 9, in <module>\n"
                                         "    load()\n"
                                         "  File \"/home/me/my lib/b.py\", line 4, in load\n"
                                         "    json.loads(text)\n"
                                         "  File \"/usr/lib/python3.12/json/__init__.py\", line 346, in loads\n"
                                         "    return _default_decoder.decode(s)\n"
                                         "json.decoder.JSONDecodeError: Expecting value: line 1 column 1 (char 0)\n"
                                         "$ \n");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].file == "/home/me/my lib/b.py");
    CHECK(errors[0].line == 4);
    CHECK(errors[0].message == "json.decoder.JSONDecodeError: Expecting value: line 1 column 1 (char 0)");
}

TEST_CASE("RunErrors: other Python output")
{
    const auto syntax =
        RunErrors::Parse("  File \"/a.py\", line 2\n    x = (\n        ^\nSyntaxError: '(' was never closed\n");
    REQUIRE(syntax.size() == 1);
    CHECK(syntax[0].line == 2);

    // An exception without a text
    CHECK(RunErrors::Parse("Traceback (most recent call last):\n  File \"/a.py\", line 1, in f\nAssertionError\n")
              .size() == 1);
    // Two exceptions, "During handling of the above exception..."
    CHECK(RunErrors::Parse("Traceback (most recent call last):\n  File \"/a.py\", line 1, in f\nKeyError: 'a'\n\n"
                           "During handling of the above exception, another exception occurred:\n\n"
                           "Traceback (most recent call last):\n  File \"/a.py\", line 3, in f\nValueError: b\n")
              .size() == 2);
    // The user stopped the program
    CHECK(RunErrors::Parse("Traceback (most recent call last):\n  File \"/a.py\", line 1, in f\nKeyboardInterrupt\n")
              .empty());
    // The traceback is not complete yet
    CHECK(RunErrors::Parse("Traceback (most recent call last):\n  File \"/a.py\", line 1, in f\n").empty());
    CHECK(RunErrors::Parse("Hello\n  world\nValueError: only printed\n").empty());
    CHECK(RunErrors::Parse("").empty());
    CHECK(RunErrors::Parse(std::string(100000, 'a')).empty());
}

TEST_CASE("RunErrors: C and C++")
{
    const auto errors = RunErrors::Parse("a: /tmp/a.cpp:7: int main(): Assertion `x == 2' failed.\n"
                                         "/tmp/b.cpp:3:9: runtime error: division by zero\n"
                                         "/tmp/b.cpp:3:9: runtime error: division by zero\n");
    REQUIRE(errors.size() == 2);
    CHECK(errors[0] == RunErrors::Error{"/tmp/a.cpp", 7, 0, "Assertion `x == 2' failed"});
    CHECK(errors[1] == RunErrors::Error{"/tmp/b.cpp", 3, 9, "runtime error: division by zero"});
}

TEST_CASE("ProblemsModel: order and duplicates")
{
    ProblemsModel model;
    model.SetLive("/b", {MakeDiagnostic(5, 4, "hint"), MakeDiagnostic(9, 1, "error"), MakeDiagnostic(1, 2, "warning")});
    model.SetLive("/a", {MakeDiagnostic(3, 3, "a note of an error", ""), MakeDiagnostic(2, 1, "first")});
    // The build prints an error in a header many times
    model.SetBuild({MakeBuildProblem("/h", 1), MakeBuildProblem("/h", 1)});

    const auto problems = model.GetProblems();
    REQUIRE(problems.size() == 5);
    CHECK(problems[0].message == "first");
    CHECK(problems[1].message == "error");
    CHECK(problems[2].path == "/h");
    CHECK(problems[3].kind == Problem::Kind::WARNING);
    CHECK(problems[4].kind == Problem::Kind::HINT);

    model.ClearLive("/b");
    CHECK(model.GetProblems().size() == 2);
    model.ForgetLive();
    CHECK(model.GetProblems().size() == 1);
}

TEST_CASE("ProblemsModel: a live problem replaces the one of the build")
{
    ProblemsModel model;
    model.SetLive("/a", {MakeDiagnostic(5, 1, "live"), MakeDiagnostic(7, 4, "only a hint")});
    model.SetBuild({MakeBuildProblem("/a", 5), MakeBuildProblem("/a", 7), MakeBuildProblem("/b", 5)});
    CHECK(model.GetProblems().size() == 4);

    // The user fixed line 5: the old error of the build does not come back
    model.SetLive("/a", {});
    const auto problems = model.GetProblems();
    REQUIRE(problems.size() == 2);
    CHECK(problems[0].GetLine() == 7);
    CHECK(problems[1].path == "/b");
}

TEST_CASE("ProblemsModel: the problems of the build come back when the file is closed")
{
    ProblemsModel model;
    model.SetBuild({MakeBuildProblem("/a", 5), MakeBuildProblem("/a", 7)});
    model.SetLive("/a", {MakeDiagnostic(5, 1, "live"), MakeDiagnostic(7, 1, "live")});
    // The user fixes line 5 and closes the file
    model.SetLive("/a", {MakeDiagnostic(7, 1, "live")});
    model.ForgetLive("/a");
    auto problems = model.GetProblems();
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].GetLine() == 7);
    CHECK(problems[0].origin == Problem::Origin::BUILD);

    // The same after the file is opened again, and when the language server is restarted
    model.SetLive("/a", {MakeDiagnostic(7, 1, "live")});
    CHECK(model.GetProblems().size() == 1);
    model.ForgetLive();
    CHECK(model.GetProblems().size() == 1);

    // Now the last error is fixed
    model.SetLive("/a", {MakeDiagnostic(7, 1, "live")});
    model.ClearLive("/a");
    model.ForgetLive("/a");
    CHECK(model.GetProblems().empty());
}

TEST_CASE("ProblemsModel: the problems of the build stay when one of two servers is stopped")
{
    ProblemsModel model;
    model.SetBuild({MakeBuildProblem("/a", 5)});
    model.SetLive("/a", {MakeDiagnostic(5, 1, "live"), MakeDiagnostic(9, 1, "other server")});
    // The "Problems" tab does this when the server of line 5 is stopped
    model.ForgetLive("/a");
    model.SetLive("/a", {MakeDiagnostic(9, 1, "other server")});
    model.ForgetLive("/a");
    REQUIRE(model.GetProblems().size() == 1);
    CHECK(model.GetProblems()[0].origin == Problem::Origin::BUILD);
}

TEST_CASE("ProblemsModel::GetBuildMessage")
{
    CHECK(ProblemsModel::GetBuildMessage("a.cpp:1:2: error: no x") == "no x");
    CHECK(ProblemsModel::GetBuildMessage("a.cpp:1:2: fatal error: b.h: No such file") == "b.h: No such file");
    CHECK(ProblemsModel::GetBuildMessage("a.cpp:1:2: warning: unused [-Wunused]") == "unused [-Wunused]");
    CHECK(ProblemsModel::GetBuildMessage(" undefined reference to `f()' ") == "undefined reference to `f()'");
    CHECK(ProblemsModel::GetBuildMessage("/usr/bin/ld: a.cpp:(.text+0x9): undefined reference to `f()'") ==
          "undefined reference to `f()'");
    CHECK(ProblemsModel::IsBuildNote("a.cpp:1:2: note: declared here"));
    CHECK(ProblemsModel::IsBuildNote("In file included from a.cpp:1:"));
    CHECK(ProblemsModel::IsBuildNote("make[1]: *** [Makefile:3: a.o] Error 1"));
    CHECK_FALSE(ProblemsModel::IsBuildNote("a.cpp:1:2: error: no x"));
}

TEST_CASE("ClangdChecks::BuildConfig")
{
    ClangdChecks::Options options;
    options.unused_code = false;
    options.common_mistakes = false;
    CHECK_FALSE(ClangdChecks::BuildConfig(options, "").Contains("\nDiagnostics"));

    options.unused_code = true;
    options.missing_includes = true;
    options.bugs = true;
    options.modernize = true;
    const wxString config = ClangdChecks::BuildConfig(options, "Index:\n  Background: Skip\n");
    CHECK(config.Contains("  Add: [-Wunused, -Wno-error=unused]\n"));
    CHECK(config.Contains("  MissingIncludes: Strict\n"));
    CHECK(config.Contains("    Add: [bugprone-*, modernize-*]\n"));
    CHECK_FALSE(config.Contains("performance"));
    CHECK(config.EndsWith("---\nIndex:\n  Background: Skip\n"));

    wxArrayString command;
    CHECK_FALSE(ClangdChecks::IsClangd(command));
    command.Add("\"/usr/bin/clangd-21\"");
    CHECK(ClangdChecks::IsClangd(command));
    command[0] = "/usr/bin/env";
    command.Add("XDG_CONFIG_HOME=/tmp/config");
    command.Add("/usr/bin/clangd");
    CHECK(ClangdChecks::IsClangd(command));
    command.Clear();
    command.Add("/usr/bin/pylsp");
    CHECK_FALSE(ClangdChecks::IsClangd(command));
}

TEST_CASE("Run errors with Windows paths")
{
    const auto errors = RunErrors::Parse("Assertion failed: x > 0, file C:\\Users\\bo\\main.cpp, line 5\n"
                                         "C:\\Users\\bo\\main.cpp:7:3: runtime error: division by zero\n"
                                         "thread 'main' panicked at src\\main.rs:2:5:\n"
                                         "boom\n");
    REQUIRE(errors.size() == 3);
    CHECK(errors[0].file == "C:\\Users\\bo\\main.cpp");
    CHECK(errors[0].line == 5);
    CHECK(errors[1].line == 7);
    CHECK(errors[2].file == "src\\main.rs");
}

TEST_CASE("clangd: the marked part in the file of the user on Windows")
{
    const wxString user = "CompileFlags:\n  Add: [-DMINE]\n";
    const wxString ours = "# a comment\nDiagnostics:\n  MissingIncludes: Strict\n";
    const wxString merged = ClangdChecks::MergeIntoUserConfig(user, ours);
    CHECK(merged.Contains("MissingIncludes"));
    CHECK(!merged.Contains("# a comment"));
    CHECK(merged.EndsWith("---\n# <<< CodeLite\n" + user));
    // Writing it again changes nothing, and without checks the file is as before
    CHECK(ClangdChecks::MergeIntoUserConfig(merged, ours) == merged);
    CHECK(ClangdChecks::MergeIntoUserConfig(merged, "# only comments\n") == user);
    // Without lines of the user there is no empty part
    CHECK(!ClangdChecks::MergeIntoUserConfig("", ours).Contains("---"));
}
