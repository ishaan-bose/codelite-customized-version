#include "AsyncProcess/asyncprocess.h"
#include "clWindowsSetup.hpp"

#include <algorithm>
#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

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

TEST_CASE("Windows setup: a half installed MSYS2 is installed again")
{
    const auto tools = std::filesystem::temp_directory_path() / "codelite-test-half";
    std::filesystem::remove_all(tools);
#ifdef _WIN32
    const auto msys = tools / "msys64";
#else
    // The name of the folder has a backslash, so on Linux it is a folder next to `tools`
    const std::filesystem::path msys = tools.string() + "\\msys64";
#endif
    std::filesystem::create_directories(tools);
    std::filesystem::create_directories(msys);
    const wxString folder = wxString::FromUTF8(tools.string());
    const std::string half = Join(clWindowsSetup::GetCppSteps(folder, true));
    CHECK(half.find("rmdir") != std::string::npos);
    CHECK(half.find("rm -f /var/lib/pacman/db.lck") != std::string::npos);
    CHECK(half.find(clWindowsSetup::kMsysUrl) != std::string::npos);
    // A complete one stays
#ifdef _WIN32
    const auto ready = tools / "msys64" / clWindowsSetup::kMsysReadyFile;
#else
    const std::string ready = (tools.string() + "\\msys64") + "\\" + clWindowsSetup::kMsysReadyFile;
#endif
    std::ofstream{ready} << "x";
    const std::string whole = Join(clWindowsSetup::GetCppSteps(folder, true));
    CHECK(whole.find(clWindowsSetup::kMsysUrl) == std::string::npos);
    CHECK(whole.find("rm -f /var/lib/pacman/db.lck") != std::string::npos);
    std::filesystem::remove(ready);
    std::filesystem::remove_all(msys);
    std::filesystem::remove_all(tools);
}

#ifdef _WIN32
TEST_CASE("Windows: Terminate() ends also the programs of the program")
{
    const auto file = std::filesystem::temp_directory_path() / "codelite-test-kill.txt";
    std::filesystem::remove(file);
    // The first cmd starts a second one, which writes the file after about 3 seconds
    IProcess* process = ::CreateAsyncProcess(
        nullptr,
        std::vector<wxString>{
            "cmd", "/c", "cmd /c \"ping -n 4 127.0.0.1 >nul & echo x >%TEMP%\\codelite-test-kill.txt\""},
        IProcessCreateDefault | IProcessCreateSync | IProcessKillTree);
    REQUIRE(process != nullptr);
    std::this_thread::sleep_for(std::chrono::seconds(1));
    process->Terminate();
    std::this_thread::sleep_for(std::chrono::seconds(4));
    CHECK_FALSE(std::filesystem::exists(file));
    delete process;
}
#endif

TEST_CASE("Windows setup: only what did not finish is removed")
{
    const auto folder = std::filesystem::temp_directory_path() / "codelite-test-cleanup";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder / "half");
    std::ofstream{folder / "done.exe"} << "x";
    const wxString half = wxString::FromUTF8((folder / "half").string());
    const wxString done = wxString::FromUTF8((folder / "done.exe").string());
    const wxString missing = wxString::FromUTF8((folder / "missing.exe").string());

    CHECK(clWindowsSetup::GetCleanupSteps({{{half}, {done}}}).empty());
    const auto steps = clWindowsSetup::GetCleanupSteps({{{half, missing}, {missing}}});
    REQUIRE(steps.size() == 1);
    CHECK(steps[0].command.back() == half);
    std::filesystem::remove_all(folder);
}
