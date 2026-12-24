#include <doctest.h>

#ifdef __linux__
// clang-format off
#include "Rules.hpp"
// clang-format on

#include <fstream>
#include <stdlib.h>

namespace fs = std::filesystem;
using namespace AgentRules;

namespace
{
/// A home folder for one test, deleted at the end
struct Home {
    fs::path root;
    Home()
    {
        std::string name = (fs::temp_directory_path() / "agent-rules-XXXXXX").string();
        REQUIRE(::mkdtemp(name.data()) != nullptr);
        root = fs::canonical(name);
        fs::create_directories(root / "home/project/.git");
        fs::create_directories(root / "home/project-two");
        fs::create_directories(root / "home/.ssh");
        std::ofstream(root / "home/private.txt") << "secret";
        std::ofstream(root / "home/project/main.cpp") << "int main() {}";
    }
    ~Home() { fs::remove_all(root); }
    fs::path home() const { return root / "home"; }
    fs::path project() const { return home() / "project"; }
    bool May(const fs::path& path, Share share) const
    {
        std::string why;
        const bool ok = CheckFolder(path.string(), home(), share, why).has_value();
        CHECK(ok == why.empty());
        return ok;
    }
};
} // namespace

TEST_SUITE("AgentRules")
{
    TEST_CASE("IsInside compares whole names")
    {
        CHECK(IsInside("/home/a/project", "/home/a/project"));
        CHECK(IsInside("/home/a/project/src", "/home/a/project"));
        CHECK_FALSE(IsInside("/home/a/project-two", "/home/a/project"));
        CHECK_FALSE(IsInside("/home/a", "/home/a/project"));
    }

    TEST_CASE("Only a project folder may be permitted")
    {
        Home test;
        CHECK(test.May(test.project(), Share::kWritable));
        CHECK_FALSE(test.May(test.home(), Share::kWritable));
        CHECK_FALSE(test.May("/", Share::kWritable));
        CHECK_FALSE(test.May("/etc", Share::kWritable));
        CHECK_FALSE(test.May("/usr", Share::kWritable));
        CHECK_FALSE(test.May(test.home() / ".ssh", Share::kWritable));
        CHECK_FALSE(test.May(test.home() / ".ssh", Share::kReadOnly));
        CHECK_FALSE(test.May("project", Share::kWritable));
        CHECK_FALSE(test.May("", Share::kWritable));
        CHECK_FALSE(test.May(test.home() / "missing", Share::kWritable));
        // A link must not hide what is behind it
        fs::create_symlink(test.home() / ".ssh", test.project() / "keys");
        CHECK_FALSE(test.May(test.project() / "keys", Share::kReadOnly));
        fs::create_symlink(test.home(), test.project() / "up");
        CHECK_FALSE(test.May(test.project() / "up", Share::kWritable));
    }

    TEST_CASE("ResolveInside does not leave the folders")
    {
        Home test;
        const std::vector<fs::path> folders = {test.project()};
        CHECK(ResolveInside("main.cpp", folders) == test.project() / "main.cpp");
        CHECK(ResolveInside((test.project() / "main.cpp").string(), folders) == test.project() / "main.cpp");
        CHECK_FALSE(ResolveInside("../private.txt", folders));
        CHECK_FALSE(ResolveInside((test.home() / "private.txt").string(), folders));
        CHECK_FALSE(ResolveInside("missing.cpp", folders));
        CHECK_FALSE(ResolveInside("main.cpp", {}));
        fs::create_symlink(test.home() / "private.txt", test.project() / "link.txt");
        CHECK_FALSE(ResolveInside("link.txt", folders));
        fs::create_symlink(test.home(), test.project() / "up");
        CHECK_FALSE(ResolveInside("up/private.txt", folders));
    }

    TEST_CASE("FindGitFolders finds nested ones and says when it stopped early")
    {
        Home test;
        fs::create_directories(test.project() / "libs/one/.git");
        std::ofstream(test.project() / "libs/.git") << "gitdir: x";
        bool complete = false;
        CHECK(FindGitFolders(test.project(), 1000, complete).size() == 3);
        CHECK(complete);
        FindGitFolders(test.project(), 1, complete);
        CHECK_FALSE(complete);
    }

    TEST_CASE("IsHostName refuses addresses and tricks")
    {
        CHECK(IsHostName("api.anthropic.com"));
        for (const char* host : {"",
                                 "localhost",
                                 "127.0.0.1",
                                 "2130706433",
                                 "[::1]",
                                 "a.com/x",
                                 "a.com:80",
                                 "*.com",
                                 "user@a.com",
                                 "a..com",
                                 "a.com\nb.com"}) {
            CHECK_MESSAGE(!IsHostName(host), host);
        }
    }

    TEST_CASE("MakeVisible shows hidden characters")
    {
        CHECK(MakeVisible("git status", false) == "git status");
        CHECK(MakeVisible("a\x1b[2Kb", false).find('\x1b') == std::string::npos);
        CHECK(MakeVisible("a\rb", true).find('\r') == std::string::npos);
        CHECK(MakeVisible("a\u202eb", false) == "a<U+202E>b");
        CHECK(MakeVisible("a\nb", true) == "a\nb");
        CHECK(MakeVisible("a\nb", false).find('\n') == std::string::npos);
    }
}
#endif
