#include "AgentLibraries.hpp"

#include <doctest.h>
#include <fstream>
#include <unistd.h>

namespace fs = std::filesystem;

namespace
{
struct TempFolder {
    TempFolder()
        : path(fs::temp_directory_path() / ("codelite-libraries-" + std::to_string(::getpid())))
    {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempFolder() { fs::remove_all(path); }

    void Write(const std::string& name, const std::string& text) const
    {
        fs::create_directories((path / name).parent_path());
        std::ofstream{path / name} << text;
    }

    fs::path path;
};
} // namespace

TEST_CASE("The installed libraries of Xmake")
{
    const TempFolder folder;
    folder.Write("f/fmt/11.0.2/0a1b/manifest.txt", "{}");
    folder.Write("f/fmt/10.2.1/ffff/manifest.txt", "{}");
    folder.Write("f/fmt/9.0.0/1234/source.tar", "not finished");
    folder.Write("z/zlib/v1.3.1/5678/manifest.txt", "{}");
    CHECK(AgentLibraries::ReadXmake(folder.path) ==
          AgentLibraries::List{{"fmt", {"10.2.1", "11.0.2"}}, {"zlib", {"v1.3.1"}}});
    CHECK(AgentLibraries::ReadXmake(folder.path / "nothing").empty());
}

TEST_CASE("The installed libraries of the system and of vcpkg")
{
    const TempFolder folder;
    folder.Write(
        "status",
        "Package: libhunspell-dev\nStatus: install ok installed\nVersion: 1.7.2\nDescription: spell\n checker\n"
        "\nPackage: old\nStatus: deinstall ok config-files\nVersion: 1\n"
        "\nPackage: muparser\nVersion: 2.3.4\nStatus: install ok installed\n"
        "\nPackage: muparser\nFeature: openmp\nStatus: install ok installed\n"
        "\nPackage: last\nVersion: 3\nStatus: install ok installed");
    auto list = AgentLibraries::ReadStatusFile(folder.path / "status");
    CHECK(list == AgentLibraries::List{{"last", {"3"}}, {"libhunspell-dev", {"1.7.2"}}, {"muparser", {"2.3.4"}}});

    folder.Write("updates/0000000001", "Package: last\nVersion: 4\nStatus: install ok installed\n");
    folder.Write("updates/0000000002", "Package: muparser\nVersion: 2.3.4\nStatus: purge ok not-installed\n");
    AgentLibraries::ReadStatusFolder(folder.path / "updates", list);
    CHECK(list == AgentLibraries::List{{"last", {"4"}}, {"libhunspell-dev", {"1.7.2"}}});
}
