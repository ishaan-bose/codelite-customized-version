#include "ClangFormatFile.hpp"
#include "EditorView/InlayHintsText.hpp"
#include "LSP/ClangdConfigWatcher.hpp"

#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using InlayHintsText::Hint;

namespace
{
constexpr auto kType = Hint::Kind::Type;
constexpr auto kParameter = Hint::Kind::Parameter;

/// A folder that is deleted at the end of the test
struct TempFolder {
    fs::path path;
    explicit TempFolder(const std::string& name)
        : path(fs::temp_directory_path() / ("codelite-test-" + name))
    {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempFolder() { fs::remove_all(path); }
    void Write(const std::string& name, const std::string& content) const
    {
        fs::create_directories((path / name).parent_path());
        std::ofstream{path / name, std::ios::binary} << content;
    }
};
} // namespace

TEST_CASE("Inlay hints: the text of a line")
{
    using InlayHintsText::GetLineText;
    const std::string line = "    auto v = add(1, true);\n";
    CHECK(GetLineText(line, {{10, ": int", kType}, {17, "count:", kParameter}, {20, "verbose:", kParameter}}) ==
          "v: int, count: 1, verbose: true");
    CHECK(GetLineText(line, {}).empty());

    // Structured bindings and lambdas
    CHECK(GetLineText("auto [a, b] = p;", {{7, ": int", kType}, {10, ": char", kType}}) == "a: int, b: char");
    CHECK(GetLineText("auto f = [](int a) { return a; };", {{6, ": (lambda)", kType}, {18, "-> int", kType}}) ==
          "-> int");
}

TEST_CASE("Inlay hints: the text of an argument")
{
    using InlayHintsText::GetArgument;
    CHECK(GetArgument("f(g(1, 2), 3)", 2) == "g(1, 2)");
    CHECK(GetArgument("f(\"a, b)\", 3)", 2) == "\"a, b)\"");
    CHECK(GetArgument("f('\\'', 3)", 2) == "'\\''");
    CHECK(GetArgument("f(1'000, 3)", 2) == "1'000");
    CHECK(GetArgument("f({1, 2}, 3)", 2) == "{1, 2}");
    CHECK(GetArgument("f(std::pair<int, int>{}, 3)", 2) == "std::pair<int, int>{}");
    CHECK(GetArgument("f(a < b, c > d)", 2) == "a < b");
    // The argument continues on the next line
    CHECK(GetArgument("f(value +\n", 2) == "value +");
    CHECK(GetArgument("f(", 2).empty());
    CHECK(GetArgument("f(", 20).empty());
    CHECK(GetArgument("f(\"no end\\", 2) == "\"no end\\");
}

TEST_CASE("Inlay hints: long texts are cut between two characters")
{
    using InlayHintsText::Shorten;
    CHECK(Shorten("short", 5) == "short");
    CHECK(Shorten("longer", 4) == "long\xE2\x80\xA6");
    CHECK(Shorten("ab\xE2\x82\xAC", 3) == "ab\xE2\x80\xA6");
}

TEST_CASE("clang-format file: find it in the folder or above")
{
    TempFolder folder{"clang-format"};
    folder.Write(".clang-format", "IndentWidth: 3\n");
    folder.Write("a/b/main.cpp", "");
    CHECK(ClangFormatFile::Find(folder.path / "a/b") == folder.path / ".clang-format");
    folder.Write("a/_clang-format", "IndentWidth: 5\n");
    CHECK(ClangFormatFile::Find(folder.path / "a/b") == folder.path / "a/_clang-format");
    CHECK(ClangFormatFile::Find({}).empty());
}

TEST_CASE("clang-format file: read the indentation")
{
    using ClangFormatFile::GetIndentation;
    using Indentation = ClangFormatFile::Indentation;
    CHECK(GetIndentation("BasedOnStyle: Google\n") == Indentation{2, false});
    CHECK(GetIndentation("---\r\nBasedOnStyle: WebKit\r\nUseTab: Never # no tabs\r\n...\r\n") == Indentation{4, false});
    CHECK(GetIndentation("IndentWidth: 8\nUseTab: ForIndentation\n") == Indentation{8, true});
    // Only the part for C++ counts
    CHECK(GetIndentation("---\nLanguage: JavaScript\nIndentWidth: 1\n---\nLanguage: Cpp\nIndentWidth: 3\n") ==
          Indentation{3, false});
    CHECK(GetIndentation("Language: JavaScript\nIndentWidth: 1\n") == std::nullopt);
    // A part of another option
    CHECK(GetIndentation("BraceWrapping:\n  IndentWidth: 9\n") == Indentation{2, false});
    CHECK(GetIndentation("DisableFormat: true\nIndentWidth: 4\n") == std::nullopt);
    CHECK(GetIndentation("BasedOnStyle: InheritParentConfig\n") == std::nullopt);
    CHECK(GetIndentation("") == std::nullopt);
}

TEST_CASE("clangd settings: find the changes")
{
    TempFolder folder{"clangd"};
    folder.Write("src/main.cpp", "");
    folder.Write("compile_flags.txt", "-DA\n");
    const std::set<fs::path> sources{folder.path / "src"};

    ClangdConfigWatcher watcher;
    // The first check only reads the files
    CHECK_FALSE(watcher.Check(sources));
    CHECK_FALSE(watcher.Check(sources));

    // A change is reported once, when the file did not change between two checks
    folder.Write("compile_flags.txt", "-DA\n-DB\n");
    CHECK_FALSE(watcher.Check(sources));
    CHECK(watcher.Check(sources));
    CHECK_FALSE(watcher.Check(sources));

    // The same content again: CMake can do this
    fs::last_write_time(folder.path / "compile_flags.txt", fs::file_time_type::clock::now() + std::chrono::hours{1});
    CHECK_FALSE(watcher.Check(sources));
    CHECK_FALSE(watcher.Check(sources));

    // New and deleted files
    folder.Write("build/compile_commands.json", "[]");
    CHECK_FALSE(watcher.Check(sources));
    CHECK(watcher.Check(sources));
    fs::remove(folder.path / "compile_flags.txt");
    CHECK_FALSE(watcher.Check(sources));
    CHECK(watcher.Check(sources));

    // A folder that is new to the watcher is not a change
    folder.Write("other/.clangd", "x");
    CHECK_FALSE(watcher.Check({folder.path / "src", folder.path / "other"}));
    CHECK_FALSE(watcher.Check({folder.path / "src", folder.path / "other"}));

    // The configuration file of the user is in another folder
    const fs::path user_config = folder.path / "home" / "config.yaml";
    CHECK_FALSE(watcher.Check(sources, {}, user_config));
    folder.Write("home/config.yaml", "x");
    CHECK_FALSE(watcher.Check(sources, {}, user_config));
    CHECK(watcher.Check(sources, {}, user_config));
}
