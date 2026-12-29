#pragma once

#include "Python/clPython.hpp"
#include "codelite_exports.h"

#include <vector>
#include <wx/string.h>

/// The one-click setup of the tools on Windows. The "Set Up" windows start these programs one after the other. No
/// shell, no administrator password, and nothing outside the home folder (clWindowsTools::GetToolsFolder()). Every
/// download is a fixed version with its SHA-256, except what pacman and rustup download: these two check it themselves.
/// The functions only make the list, they are the same on all systems, so that they can be tested
namespace clWindowsSetup
{
/// The installer of MSYS2 from repo.msys2.org
constexpr const char* kMsysUrl = "https://repo.msys2.org/distrib/x86_64/msys2-base-x86_64-20261216.sfx.exe";
constexpr const char* kMsysSha256 = "a05733f07e50a41649316ed7d850f50ecaf1750b2a1bfba3fd31f9d9dfe41024";
/// The installer of Rust, from static.rust-lang.org
constexpr const char* kRustupUrl =
    "https://static.rust-lang.org/rustup/archive/1.29.4/x86_64-pc-windows-gnu/rustup-init.exe";
constexpr const char* kRustupSha256 = "3363f8d4543cb7fc4fccd01acfd3cab48d17d6c2243e4fd8e8cc82db71ad5def";
/// The Rust that builds with MinGW, as the C and C++ projects do
constexpr const char* kRustToolchain = "stable-x86_64-pc-windows-gnu";

/// In the MSYS2 of CodeLite: it was set up completely
constexpr const char* kMsysReadyFile = ".codelite-ready";
/// Xmake in the folder ucrt64 of MSYS2. The package has only scripts in bin, the program is here
constexpr const char* kXmakeFile = "share\\xmake\\xmake.exe";
/// In the folder of Cargo: CodeLite installed this Rust, so the uninstaller may offer to remove it
constexpr const char* kOwnRustFile = ".codelite-installed";

/// One thing that a setup installs
struct Part {
    std::vector<wxString> created; ///< files and folders that were not complete before the setup
    std::vector<wxString> proof;   ///< all of these are there: the part is finished
};

/// Call before a setup. What it names can be removed when the part does not finish
WXDLLIMPEXP_SDK std::vector<Part>
FindParts(const wxString& tools, const wxString& cargo_home, const wxString& rustup_home, const wxString& data_dir);
/// The steps that remove the parts that did not finish
WXDLLIMPEXP_SDK std::vector<clPython::Step> GetCleanupSteps(const std::vector<Part>& parts);

/// How much room the C and C++ tools need, in GB
constexpr int kCppNeededGb = 4;

/// Is there a Visual Studio with the C++ tools? A Rust for the Microsoft compiler needs its linker
WXDLLIMPEXP_SDK bool HasMsvcTools();

/// Are g++, gdb, make, clangd and Xmake in this MSYS2?
WXDLLIMPEXP_SDK bool HasCppTools(const wxString& msys);

/// Download `url` to `file`, and keep it only when its SHA-256 is `sha256`
WXDLLIMPEXP_SDK std::vector<clPython::Step>
GetDownloadSteps(const wxString& text, const wxString& url, const wxString& sha256, const wxString& file);

/// MSYS2 (when `tools` has none) and the MinGW tools for C and C++ with git. `with_git`: false when the computer has
/// Git
WXDLLIMPEXP_SDK std::vector<clPython::Step> GetCppSteps(const wxString& tools, bool with_git);

/// Rust with rust-analyzer, rustfmt and clippy. `cargo_home`: the folder ".cargo". `toolchain`: the default one of
/// rustup, or empty when there is none. `has_msvc_tools`: then a Rust for the Microsoft compiler stays the default
WXDLLIMPEXP_SDK std::vector<clPython::Step>
GetRustSteps(const wxString& tools, const wxString& cargo_home, const wxString& toolchain, bool has_msvc_tools);

/// A program of Windows itself, for example "curl.exe". The PATH can have others with the same name
WXDLLIMPEXP_SDK wxString GetSystemProgram(const wxString& name);
} // namespace clWindowsSetup
