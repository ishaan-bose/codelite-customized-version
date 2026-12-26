#include "clSystemPackages.hpp"

#include <doctest.h>

using clSystemPackages::Manager;

TEST_CASE("System packages: which package manager")
{
    using clSystemPackages::FindManager;
    CHECK(FindManager("NAME=\"Ubuntu\"\nID=ubuntu\nID_LIKE=debian\n", {"apt-get"}) == Manager::kApt);
    CHECK(FindManager("ID=linuxmint\nID_LIKE=\"ubuntu debian\"\n", {"apt-get"}) == Manager::kApt);
    // Fedora also offers apt and zypper as programs
    CHECK(FindManager("ID=fedora\n", {"apt-get", "dnf", "zypper"}) == Manager::kDnf);
    CHECK(FindManager("ID=\"opensuse-tumbleweed\"\nID_LIKE=\"opensuse suse\"\n", {"dnf", "zypper"}) ==
          Manager::kZypper);
    CHECK(FindManager("ID=manjaro\nID_LIKE=arch\n", {"pacman"}) == Manager::kPacman);
    CHECK(FindManager("ID=void\n", {}) == Manager::kNone);
    CHECK(FindManager("", {"pacman"}) == Manager::kPacman);
}

TEST_CASE("System packages: the command")
{
    using clSystemPackages::GetInstallCommand;
    CHECK(GetInstallCommand({"c++", "make", "gdb"}, Manager::kApt) == "sudo apt install build-essential gdb");
    CHECK(GetInstallCommand({"c++", "clangd"}, Manager::kDnf) == "sudo dnf install gcc-c++ make clang-tools-extra");
    CHECK(GetInstallCommand({"debugpy"}, Manager::kDnf).empty()); // Fedora has no package for it
    CHECK(GetInstallCommand({"python3", "clangd"}, Manager::kPacman) == "sudo pacman -S --needed python clang");
    CHECK(GetInstallCommand({"gdb"}, Manager::kNone) == "");
}
