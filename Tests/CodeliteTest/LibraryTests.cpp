#include "clLibraryCatalog.hpp"
#include "clXmakeFile.hpp"

#include <algorithm>
#include <assistant/common/json.hpp>
#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <set>

namespace
{
clCppLibrary Make(const std::string& package)
{
    clCppLibrary library;
    library.name = package;
    library.package = package;
    library.install = clCppLibrary::Install::kAuto;
    return library;
}

const std::string kProject = R"(add_rules("mode.debug", "mode.release")
set_languages("c++20")

target("app")
    set_kind("binary")
    add_files("src/*.cpp")
)";

const std::filesystem::path kData = std::filesystem::path{CL_SOURCE_DIR} / "Runtime/cpp-libraries";
} // namespace

TEST_CASE("xmake.lua: add a library")
{
    const clXmakeFile file{kProject};
    REQUIRE(file.GetTargets() == std::vector<std::string>{"app"});
    const auto text = file.AddLibrary("app", Make("fmt"), {});
    REQUIRE(text);
    CHECK(*text == R"(add_rules("mode.debug", "mode.release")
set_languages("c++20")
add_requires("fmt")

target("app")
    set_kind("binary")
    add_files("src/*.cpp")
    add_packages("fmt")
)");

    const clXmakeFile second{*text};
    CHECK(second.HasLibrary("app", Make("fmt")));
    CHECK(second.HasRequires(Make("fmt")));
    CHECK_FALSE(second.HasLibrary("app", Make("zlib")));
    // Adding it again changes nothing
    CHECK(second.AddLibrary("app", Make("fmt"), {}) == *text);

    const auto more = second.AddLibrary("app", Make("vcpkg::muparser"), {});
    REQUIRE(more);
    CHECK(more->find("add_requires(\"fmt\")\nadd_requires(\"vcpkg::muparser\", {alias = \"muparser\"})\n") !=
          std::string::npos);
    CHECK(more->find("    add_packages(\"fmt\")\n    add_packages(\"muparser\")\n") != std::string::npos);
}

TEST_CASE("xmake.lua: options of a library")
{
    auto library = Make("sfml");
    CHECK(clXmakeFile::GetLines(library, {"2.6.x", clXmakeFile::Linking::kShared}).requires_line ==
          "add_requires(\"sfml 2.6.x\", {configs = {shared = true}})");
    // A version that would break the file is ignored
    CHECK(clXmakeFile::GetLines(library, {"1\")", {}}).requires_line == "add_requires(\"sfml\")");
    const auto own = clXmakeFile::GetLines(library, {"2.6.x", {}, "My Game"});
    CHECK(own.requires_line == "add_requires(\"sfml~My-Game 2.6.x\", {alias = \"sfml\"})");
    CHECK(own.target_lines == std::vector<std::string>{"add_packages(\"sfml\")"});
    CHECK(clXmakeFile{own.requires_line}.HasRequires(library));
    CHECK(clXmakeFile::GetLines(Make("vcpkg::muparser"), {"", {}, "My Game"}).requires_line ==
          "add_requires(\"vcpkg::muparser\", {alias = \"muparser\"})");
    library = Make("gtk4");
    library.system_copy = true;
    CHECK(clXmakeFile::GetLines(library, {}).requires_line == "add_requires(\"gtk4\", {system = true})");
    library = Make("apt::libi2c-dev");
    library.links = {"i2c"};
    const auto lines = clXmakeFile::GetLines(library, {});
    CHECK(lines.requires_line == "add_requires(\"apt::libi2c-dev\", {alias = \"libi2c-dev\"})");
    CHECK(lines.target_lines == std::vector<std::string>{"add_packages(\"libi2c-dev\")", "add_syslinks(\"i2c\")"});
}

TEST_CASE("xmake.lua: other ways to write it")
{
    SUBCASE("two targets, comments, blocks and Windows line ends")
    {
        const std::string text = "-- target(\"no\")\r\n--[[ target(\"no2\") ]]\r\ntarget(\"lib\")\r\n"
                                 "  add_files(\"lib/*.cpp\",\r\n    \"more/*.cpp\") -- all of them\r\n"
                                 "  if is_plat(\"linux\") then\r\n    add_packages(\"zlib\")\r\n  end\r\n"
                                 "target_end()\r\ntarget('app')\r\n  add_files('main.cpp')\r\n  add_deps('lib')";
        const clXmakeFile file{text};
        CHECK(file.GetTargets() == std::vector<std::string>{"lib", "app"});
        CHECK(file.HasLibrary("lib", Make("zlib")));
        const auto lib = file.AddLibrary("lib", Make("fmt"), {});
        REQUIRE(lib);
        CHECK(lib->starts_with("add_requires(\"fmt\")\r\n-- target"));
        CHECK(lib->find("\"more/*.cpp\") -- all of them\r\n  add_packages(\"fmt\")\r\n  if") != std::string::npos);
        const auto app = file.AddLibrary("app", Make("fmt"), {});
        REQUIRE(app);
        CHECK(app->ends_with("  add_files('main.cpp')\r\n  add_packages(\"fmt\")\r\n  add_deps('lib')"));
    }
    SUBCASE("settings of an option are not the settings of the file")
    {
        const clXmakeFile file{"option(\"x\")\n    set_default(true)\ntarget(\"a\")\n    set_kind(\"binary\")\n"};
        const auto text = file.AddLibrary("a", Make("fmt"), {});
        REQUIRE(text);
        CHECK(text->starts_with("add_requires(\"fmt\")\noption"));
        CHECK(text->find("target(\"a\")\n    add_packages(\"fmt\")\n") != std::string::npos);
    }
    SUBCASE("not changed when it is not clear")
    {
        for (const char* text : {"",
                                 "set_languages(\"c++20\")\n",
                                 "target(\"a\", function ()\n    add_files(\"x.cpp\")\nend)\n",
                                 "target \"a\"\n",
                                 "target(\"a\")\n    add_files(\"x.cpp\n",
                                 "target(\"a\")\n    add_files(\"x.cpp\"\n"}) {
            CAPTURE(text);
            CHECK_FALSE(clXmakeFile{text}.AddLibrary("a", Make("fmt"), {}));
        }
    }
    SUBCASE("only the lines for the target are missing")
    {
        const clXmakeFile file{"add_requires(\"fmt 11.x\", \"zlib\")\ntarget(\"a\")\n    add_files(\"x.cpp\")\n"};
        CHECK(file.AddLibrary("a", Make("fmt"), {}) ==
              "add_requires(\"fmt 11.x\", \"zlib\")\ntarget(\"a\")\n    add_files(\"x.cpp\")\n    "
              "add_packages(\"fmt\")\n");
    }
}

TEST_CASE("The packages of other Linux systems")
{
    const auto find = [](const clLibraryCatalog& catalog, const std::string& name) {
        const auto& libraries = catalog.GetLibraries();
        const auto where = std::ranges::find(libraries, name, &clCppLibrary::name);
        REQUIRE(where != libraries.end());
        return *where;
    };
    for (const std::string system : {"rpm", "pacman"}) {
        CAPTURE(system);
        clLibraryCatalog catalog;
        REQUIRE(catalog.Load(kData) == "");
        catalog.UseSystem(kData, system);

        size_t count = 0;
        for (const auto& library : catalog.GetLibraries()) {
            CAPTURE(library.name);
            if (library.install != clCppLibrary::Install::kAuto) {
                continue;
            }
            CHECK_FALSE(library.package.starts_with("apt::"));
            const bool is_system = library.GetSource() == clCppLibrary::Source::kSystem;
            count += is_system;
            CHECK((!is_system || !library.system_packages.empty()));
            for (const auto& package : library.system_packages) {
                CHECK_FALSE(package.ends_with("-dev"));
            }
        }
        CHECK(count > 80);

        const auto notify = find(catalog, "libnotify");
        CHECK(notify.package == "pkgconfig::libnotify");
        CHECK(notify.system_packages ==
              std::vector<std::string>{system == "rpm" ? "pkgconfig(libnotify)" : "libnotify"});
        // Nobody knows the name: the user has to do it
        const auto i2c = find(catalog, "I2C tools library");
        CHECK(i2c.install == clCppLibrary::Install::kByHand);
        CHECK(i2c.note.find("libi2c-dev") != std::string::npos);
        // Fedora has no package, Arch has
        const auto ctemplate = find(catalog, "ctemplate");
        CHECK((ctemplate.install == clCppLibrary::Install::kByHand) == (system == "rpm"));
    }

    clLibraryCatalog ubuntu;
    REQUIRE(ubuntu.Load(kData) == "");
    ubuntu.UseSystem(kData, "apt");
    CHECK(find(ubuntu, "I2C tools library").package == "apt::libi2c-dev");
}

TEST_CASE("The libraries that Linux has ready built")
{
    const std::vector<std::string> names{"PCL",
                                         "VTK",
                                         "gRPC",
                                         "ITK",
                                         "Open CASCADE",
                                         "CGAL",
                                         "OpenBLAS",
                                         "GMP",
                                         "libvips",
                                         "poppler",
                                         "Magick++ / ImageMagick",
                                         "Dlib"};
    for (const std::string system : {"apt", "rpm", "pacman"}) {
        CAPTURE(system);
        clLibraryCatalog catalog;
        REQUIRE(catalog.Load(kData) == "");
        catalog.UseSystem(kData, system);
        std::string project = kProject;
        std::vector<clCppLibrary> added;
        for (const auto& name : names) {
            CAPTURE(name);
            const auto found = std::ranges::find(catalog.GetLibraries(), name, &clCppLibrary::name);
            REQUIRE(found != catalog.GetLibraries().end());
            // These four have folders of their own, which are only known for Debian and Ubuntu
            const bool is_apt_only = name == "PCL" || name == "VTK" || name == "ITK" || name == "Open CASCADE";
            CHECK((found->GetSource() == clCppLibrary::Source::kSystem) == (system == "apt" || !is_apt_only));
            CHECK(found->install == clCppLibrary::Install::kAuto);
            const auto text = clXmakeFile{project}.AddLibrary("app", *found, {});
            REQUIRE(text);
            project = *text;
            added.push_back(*found);
        }
        // All of them in one target, and each is still found there
        for (const auto& library : added) {
            CAPTURE(library.name);
            CHECK(clXmakeFile{project}.HasLibrary("app", library));
        }
    }

    // Windows is as before
    clLibraryCatalog windows;
    REQUIRE(windows.Load(kData) == "");
    windows.UseSystem(kData, "msys2");
    CHECK(std::ranges::find(windows.GetLibraries(), std::string{"Dlib"}, &clCppLibrary::name)->package == "dlib");
}

TEST_CASE("The list of the libraries on Windows")
{
    clLibraryCatalog catalog;
    REQUIRE(catalog.Load(kData) == "");
    catalog.UseSystem(kData, "msys2");
    const auto& libraries = catalog.GetLibraries();
    const auto find = [&libraries](const std::string& name) {
        const auto where = std::ranges::find(libraries, name, &clCppLibrary::name);
        REQUIRE(where != libraries.end());
        return *where;
    };

    for (const auto& library : libraries) {
        CAPTURE(library.name);
        if (library.install == clCppLibrary::Install::kAuto) {
            CHECK_FALSE(library.package.starts_with("apt::"));
            for (const auto& package : library.system_packages) {
                CHECK_FALSE(package.ends_with("-dev"));
            }
        }
    }

    // Ready in MSYS2
    const auto opencv = find("OpenCV");
    CHECK(opencv.package == "pkgconfig::opencv5");
    CHECK(opencv.GetSource() == clCppLibrary::Source::kSystem);
    CHECK(opencv.system_packages == std::vector<std::string>{"mingw-w64-ucrt-x86_64-opencv"});
    // No advice for Ubuntu in the notes
    for (const auto& library : libraries) {
        CAPTURE(library.name);
        CHECK(library.note.find("sudo ") == std::string::npos);
    }
    CHECK(find("GMP").note.find("cpp_api") != std::string::npos);
    // Made for Linux
    const auto alsa = find("ALSA");
    CHECK(alsa.install == clCppLibrary::Install::kByHand);
    CHECK(alsa.note.find("Windows") != std::string::npos);
    // Built by Xmake, as on Linux
    CHECK(find("fmt").install == clCppLibrary::Install::kAuto);
    CHECK(find("fmt").package == "fmt");

    // The other file names only libraries that are in the list
    std::ifstream file{kData / "windows-libraries.json"};
    const auto windows = nlohmann::json::parse(file);
    for (const char* list : {"ready", "unavailable"}) {
        for (const auto& [name, value] : windows.at(list).items()) {
            CAPTURE(name);
            CHECK(std::ranges::find(libraries, name, &clCppLibrary::name) != libraries.end());
        }
    }
}

TEST_CASE("xmake.lua: switches of a package")
{
    auto thread = Make("boost");
    thread.configs = {{"thread", true}};
    auto json = Make("boost");
    json.configs = {{"json", true}};

    const auto first = clXmakeFile{kProject}.AddLibrary("app", thread, {"1.86.0", {}, {}});
    REQUIRE(first);
    CHECK(first->find("add_requires(\"boost 1.86.0\", {configs = {thread = true}})\n") != std::string::npos);
    CHECK(clXmakeFile{*first}.HasLibrary("app", thread));
    CHECK_FALSE(clXmakeFile{*first}.HasLibrary("app", json));

    // The switches come together in one line, and the version stays
    const auto both = clXmakeFile{*first}.AddLibrary("app", json, {});
    REQUIRE(both);
    CHECK(both->find("add_requires(\"boost 1.86.0\", {configs = {json = true, thread = true}})\n") !=
          std::string::npos);
    CHECK(both->find("add_requires", both->find("add_requires") + 1) == std::string::npos);
    CHECK(both->find("add_packages", both->find("add_packages") + 1) == std::string::npos);
    CHECK(clXmakeFile{*both}.HasLibrary("app", thread));
    CHECK(clXmakeFile{*both}.HasLibrary("app", json));

    // Something that CodeLite does not write is not changed, and does not leave the lock of the AI
    for (const char* call : {"add_requires(\"boost\", {configs = {cxflags = os.getenv(\"X\")}})",
                             "add_requires(\"boost\", {configs = get_configs()})",
                             "add_requires(\"boost\", {on_load = function () os.exec(\"x\") end})"}) {
        CAPTURE(call);
        const clXmakeFile file{std::string(call) + "\n" + kProject};
        CHECK_FALSE(file.GetNewLines(json, {}));
        CHECK_FALSE(file.AddLibrary("app", json, {}));
    }
}

TEST_CASE("xmake.lua: libraries without a package")
{
    clCppLibrary copied;
    copied.name = "CTPL";
    copied.copy = "ctpl";
    copied.install = clCppLibrary::Install::kAuto;
    CHECK(copied.GetSource() == clCppLibrary::Source::kCopy);
    const auto text = clXmakeFile{kProject}.AddLibrary("app", copied, {});
    REQUIRE(text);
    CHECK(text->find("add_requires") == std::string::npos);
    CHECK(text->ends_with("    add_files(\"src/*.cpp\")\n    add_sysincludedirs(\"libs/ctpl\")\n"));
    CHECK(clXmakeFile{*text}.HasLibrary("app", copied));

    clCppLibrary part = copied;
    part.parts = {{"More", {"more.h"}, false, {}, {"add_defines(\"MORE\")"}, {}, {}}};
    CHECK(part.GetFirstParts("more.h") == std::vector<size_t>{0});
    CHECK(part.GetFirstParts("").empty());
    CHECK_FALSE(clXmakeFile{*text}.HasLibrary("app", part.WithParts({0})));
}

TEST_CASE("The list of the libraries")
{
    clLibraryCatalog catalog;
    REQUIRE(catalog.Load(kData) == "");
    const auto& libraries = catalog.GetLibraries();
    CHECK(libraries.size() > 2000);

    std::set<std::string> names;
    for (const auto& library : libraries) {
        CAPTURE(library.name);
        CHECK(names.insert(library.name).second);
        CHECK_FALSE(library.description.empty());
        if (library.install == clCppLibrary::Install::kAuto) {
            CHECK(library.only_for != "windows");
            const auto source = library.GetSource();
            CHECK((source == clCppLibrary::Source::kSystem || !catalog.GetDownloads(library).empty()));
            CHECK((source != clCppLibrary::Source::kSystem || !library.system_packages.empty()));
            CHECK((source != clCppLibrary::Source::kCopy || catalog.GetCopy(library)));
            // Alone, with the parts that are on at first, and with all parts
            std::vector<size_t> all;
            for (size_t i = 0; i < library.parts.size(); ++i) {
                all.push_back(i);
            }
            for (const auto& chosen : {library, library.WithParts(library.GetFirstParts({})), library.WithParts(all)}) {
                const auto text = clXmakeFile{kProject}.AddLibrary("app", chosen, {});
                REQUIRE(text);
                CHECK(clXmakeFile{*text}.HasLibrary("app", chosen));
                CHECK(clXmakeFile{*text}.AddLibrary("app", chosen, {}) == *text);
            }
        }
    }

    REQUIRE_FALSE(catalog.Search("fmt").empty());
    CHECK(catalog.Search("fmt")[0]->package == "fmt");
    CHECK(catalog.Search("json")[0]->name.find("nlohmann") != std::string::npos);
    CHECK(catalog.Search("").size() == libraries.size());
    CHECK(catalog.Search("no such library at all").empty());

    REQUIRE_FALSE(catalog.FindByHeader("fmt/core.h").empty());
    CHECK(catalog.FindByHeader("fmt/core.h")[0]->package == "fmt");
    CHECK(catalog.FindByHeader("SFML/Nothing.hpp")[0]->package == "sfml");
    CHECK(catalog.FindByHeader("gtk/gtk.h").size() >= 2);
    CHECK(catalog.FindByHeader("my_own_header.h").empty());
}

TEST_CASE("The user's own list of libraries")
{
    const auto file = std::filesystem::temp_directory_path() / "codelite-test-cpp-libraries.json";
    clLibraryCatalog catalog;
    {
        std::ofstream{file} << R"([{"name": "fmt", "install": "auto", "package": "myfmt"},
                                   {"name": "Mine", "headers": ["mine.h"], "install": "auto", "package": "mine"},
                                   {"name": "Bad", "install": "auto", "package": "x; rm -rf ~"}])";
    }
    CHECK(catalog.Load(kData, file).find("Bad") != std::string::npos);
    REQUIRE(catalog.FindByHeader("mine.h").size() == 1);
    CHECK(catalog.GetDownloads(*catalog.FindByHeader("mine.h")[0]).at(0).mb < 0);
    CHECK(std::ranges::none_of(catalog.GetLibraries(), [](const auto& library) { return library.name == "Bad"; }));
    CHECK(catalog.Search("myfmt")[0]->name == "fmt");

    std::ofstream{file} << "[{";
    CHECK_FALSE(catalog.Load(kData, file).empty());
    CHECK(catalog.GetLibraries().size() > 2000); // the list of CodeLite still works
    std::filesystem::remove(file);
}

TEST_CASE("The names in add_requires()")
{
    const clXmakeFile file{R"(add_requires("fmt", "sfml 2.6.x")
-- add_requires("no")
add_requires("vcpkg::muparser", {alias = "muparser", configs = {shared = true}})
add_requires("zlib", {system = false})
target("app")
    add_packages("fmt")
)"};
    CHECK(file.GetRequires() == std::vector<std::string>{"fmt", "sfml 2.6.x", "vcpkg::muparser", "zlib"});
    CHECK(clXmakeFile{"target(\"app\")\n"}.GetRequires().empty());
}
