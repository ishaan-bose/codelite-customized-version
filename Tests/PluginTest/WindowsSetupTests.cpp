#include "clWindowsSetup.hpp"

#include <algorithm>
#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{
std::string Join(const std::vector<clPython::Step>& steps)
{
    std::string text;
    for (const auto& step : steps) {
        for (const auto& argument : step.command) {
            text += argument.ToStdString(wxConvUTF8) + " ";
        }
        text += "\n";
    }
    return text;
}
} // namespace

TEST_CASE("Windows setup: every download is checked before it is used")
{
    const auto tools = std::filesystem::temp_directory_path() / "codelite-test-tools";
    std::filesystem::remove_all(tools);
    const auto steps = clWindowsSetup::GetCppSteps(wxString::FromUTF8(tools.string()), true);
    REQUIRE(steps.size() > 4);
    const std::string text = Join(steps);
    CHECK(text.find(clWindowsSetup::kMsysUrl) != std::string::npos);
    // The check comes right after the download, before the file is started
    CHECK(steps[1].command.back().Contains(clWindowsSetup::kMsysSha256));
    CHECK(steps[1].file == steps[0].file);
    CHECK(text.find("mingw-w64-ucrt-x86_64-xmake") != std::string::npos);
    CHECK(text.find("mingw-w64-ucrt-x86_64-git") != std::string::npos);
    CHECK(Join(clWindowsSetup::GetCppSteps(wxString::FromUTF8(tools.string()), false)).find("x86_64-git") ==
          std::string::npos);
    std::filesystem::remove_all(tools);
}

TEST_CASE("Windows setup: an own Rust for the Microsoft compiler stays")
{
    const auto home = std::filesystem::temp_directory_path() / "codelite-test-cargo";
    std::filesystem::create_directories(home);
    const wxString cargo = wxString::FromUTF8(home.string());
    const wxString msvc = "stable-x86_64-pc-windows-msvc";

    // Nothing yet: rustup is downloaded and checked
    CHECK(Join(clWindowsSetup::GetRustSteps(cargo, cargo, "", false)).find(clWindowsSetup::kRustupSha256) !=
          std::string::npos);

#ifdef _WIN32
    const auto rustup = home / "bin" / "rustup.exe";
    std::filesystem::create_directories(rustup.parent_path());
#else
    // The name of the file has a backslash, so on Linux it is a file in the temporary folder
    const std::string rustup = home.string() + "\\bin\\rustup.exe";
#endif
    std::ofstream{rustup} << "x";
    CHECK(Join(clWindowsSetup::GetRustSteps(cargo, cargo, msvc, true)).find(" default ") == std::string::npos);
    CHECK(Join(clWindowsSetup::GetRustSteps(cargo, cargo, msvc, false)).find(" default ") != std::string::npos);
    std::filesystem::remove(rustup);
    std::filesystem::remove_all(home);
}

TEST_CASE("Windows setup: the tools must all be there")
{
    CHECK_FALSE(clWindowsSetup::HasCppTools(""));
    CHECK_FALSE(clWindowsSetup::HasCppTools("/no/such/folder"));
}
