#include "LocalHistory/clLocalHistoryStore.hpp"

#include <doctest.h>
#include <fstream>
#include <iterator>
#include <random>

namespace fs = std::filesystem;
using Kind = clLocalHistoryStore::Kind;

namespace
{
struct TempFolder {
    fs::path path = fs::temp_directory_path() / ("local-history-test-" + std::to_string(std::random_device{}()));
    TempFolder() { fs::create_directories(path); }
    ~TempFolder()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void Write(const std::string& path, const std::string& text)
{
    std::ofstream{clLocalHistoryStore::ToPath(path), std::ios::binary} << text;
}

std::string Read(const fs::path& path)
{
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, {}};
}
} // namespace

TEST_CASE("Local history follows a folder that is renamed")
{
    TempFolder temp;
    clLocalHistoryStore store{temp.path / "history"};
    const std::string root = temp.path.string();
    for (const char* folder : {"/src/deep", "/src2"}) {
        fs::create_directories(root + folder);
    }
    for (const char* file : {"/src/a.cpp", "/src/deep/b.cpp", "/src2/c.cpp"}) {
        Write(root + file, file);
        REQUIRE(store.Add(root + file, Kind::kSaved, 1000));
    }

    store.RenameFolder(root + "/src", root + "/new");
    CHECK(store.GetVersions(root + "/src/a.cpp").empty());
    REQUIRE(store.GetVersions(root + "/new/a.cpp").size() == 1);
    CHECK(Read(store.GetVersions(root + "/new/a.cpp")[0].file) == "/src/a.cpp");
    CHECK(store.GetVersions(root + "/new/deep/b.cpp").size() == 1);
    CHECK(store.GetVersions(root + "/src2/c.cpp").size() == 1); // only the start of the name is the same
    CHECK(store.GetFiles().size() == 3);
}

TEST_CASE("Local history keeps each version once, the newest first")
{
    TempFolder temp;
    clLocalHistoryStore store{temp.path / "history"};
    const std::string file = (temp.path / "a.cpp").string();

    CHECK_FALSE(store.Add(file, Kind::kSaved, 1000)); // does not exist
    CHECK(store.GetVersions(file).empty());

    Write(file, "one\r\n");
    CHECK(store.Add(file, Kind::kBeforeSave, 1000));
    CHECK_FALSE(store.Add(file, Kind::kSaved, 1001)); // no change
    Write(file, "two\n");
    CHECK(store.Add(file, Kind::kSaved, 1000)); // the same time
    Write(file, "");
    CHECK(store.Add(file, Kind::kSaved, 500)); // the clock went back

    const auto versions = store.GetVersions(file);
    REQUIRE(versions.size() == 3);
    CHECK(Read(versions[0].file).empty());
    CHECK(Read(versions[1].file) == "two\n");
    CHECK(Read(versions[2].file) == "one\r\n");
    CHECK(versions[2].kind == Kind::kBeforeSave);
    CHECK(versions[2].time_ms == 1000);
    CHECK(versions[1].kind == Kind::kSaved);
    CHECK(versions[0].file.extension() == ".cpp");
}

TEST_CASE("Local history restores a deleted file and does not overwrite")
{
    TempFolder temp;
    clLocalHistoryStore store{temp.path / "history"};
    const std::string file = (temp.path / "sub" / "script.sh").string();
    fs::create_directories(temp.path / "sub");
    const std::string content("#!/bin/sh\n\0\xff end", 15);
    Write(file, content);
#ifndef _WIN32
    fs::permissions(file, fs::perms::owner_all);
#endif
    REQUIRE(store.Add(file, Kind::kSaved, 1000));
    fs::remove_all(temp.path / "sub");

    const auto files = store.GetFiles();
    REQUIRE(files.size() == 1);
    CHECK(files[0].path == file);
    const auto version = store.GetVersions(file).at(0);
    CHECK(clLocalHistoryStore::RestoreFile(version, file));
    CHECK(Read(file) == content);
#ifndef _WIN32
    CHECK(fs::status(file).permissions() == fs::perms::owner_all);
    CHECK(fs::status(temp.path / "history").permissions() == fs::perms::owner_all);
#endif

    Write(file, "new");
    CHECK_FALSE(clLocalHistoryStore::RestoreFile(version, file));
    CHECK(Read(file) == "new");
}

TEST_CASE("Local history follows a renamed file")
{
    TempFolder temp;
    clLocalHistoryStore store{temp.path / "history"};
    const std::string from = (temp.path / "from.cpp").string();
    const std::string to = (temp.path / "to.cpp").string();
    Write(from, "1");
    store.Add(from, Kind::kSaved, 1000);
    Write(to, "old");
    store.Add(to, Kind::kSaved, 900);

    store.Rename(from, to);
    CHECK(store.GetVersions(from).empty());
    CHECK(store.GetVersions(to).size() == 2);
    CHECK(store.GetFiles().size() == 1);
    store.Rename("/no/history", to);
    store.Rename(to, to);
    CHECK(store.GetVersions(to).size() == 2);
}

TEST_CASE("Local history has limits")
{
    TempFolder temp;
    clLocalHistoryStore::Limits limits;
    limits.max_file_size = 10;
    limits.max_versions_per_file = 3;
    limits.max_age_ms = 1000;
    limits.max_total_size = 12;
    clLocalHistoryStore store{temp.path / "history", limits};
    const std::string a = (temp.path / "a").string();
    const std::string b = (temp.path / "b").string();

    Write(a, "12345678901");
    CHECK_FALSE(store.Add(a, Kind::kSaved, 1)); // too big

    for (int i = 0; i < 6; ++i) {
        Write(a, "aaaa" + std::to_string(i));
        CHECK(store.Add(a, Kind::kSaved, 100 + i));
    }
    REQUIRE(store.GetVersions(a).size() == 3);
    CHECK(Read(store.GetVersions(a)[2].file) == "aaaa3");

    // 4 versions of 5 bytes, only 2 fit: the oldest go first
    Write(b, "bbbbb");
    CHECK(store.Add(b, Kind::kSaved, 200));
    store.Prune(300);
    CHECK(store.GetVersions(b).size() == 1);
    REQUIRE(store.GetVersions(a).size() == 1);
    CHECK(Read(store.GetVersions(a)[0].file) == "aaaa5");

    store.Prune(1150); // the version of `a` is too old
    CHECK(store.GetVersions(a).empty());
    CHECK(store.GetVersions(b).size() == 1);
    store.Prune(5000);
    CHECK(store.GetFiles().empty());
    CHECK(fs::is_empty(temp.path / "history"));
}

TEST_CASE("Local history accepts long and non ASCII names")
{
    TempFolder temp;
    clLocalHistoryStore store{temp.path / "history"};
    std::string name;
    for (int i = 0; i < 80; ++i) {
        name += "\xD7\xA9"; // a letter of 2 bytes
    }
    const std::string file = temp.path.string() + "/x" + name + ".txt";
    Write(file, "text");
    REQUIRE(store.Add(file, Kind::kSaved, 1000));
    REQUIRE(store.GetVersions(file).size() == 1);
    CHECK(store.GetVersions(file)[0].file.extension() == ".txt");
}
