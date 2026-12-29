#include "clWindowsSetup.hpp"

#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/utils.h>

namespace
{
const wxString kRustComponents = "rust-analyzer,rust-src,rustfmt,clippy";

wxString Join(const wxString& folder, const wxString& name) { return folder + "\\" + name; }

wxString GetSystemRoot()
{
    wxString root;
    if (!::wxGetEnv("SystemRoot", &root) || root.empty()) {
        root = "C:\\Windows";
    }
    return root;
}

wxString GetPowerShell() { return GetSystemRoot() + "\\System32\\WindowsPowerShell\\v1.0\\powershell.exe"; }

/// A text between single quotes of PowerShell
wxString Quote(const wxString& text)
{
    wxString quoted = text;
    quoted.Replace("'", "''");
    return "'" + quoted + "'";
}

clPython::Step Remove(const wxString& text, const wxString& file)
{
    return {
        text, {GetPowerShell(), "-NoProfile", "-Command", "Remove-Item -Force -LiteralPath " + Quote(file)}, {}, {}};
}
} // namespace

namespace clWindowsSetup
{
wxString GetSystemProgram(const wxString& name) { return GetSystemRoot() + "\\System32\\" + name; }

bool HasCppTools(const wxString& msys)
{
    if (msys.empty()) {
        return false;
    }
    for (const char* name : {"g++.exe", "gdb.exe", "mingw32-make.exe", "clangd.exe", "xmake.exe"}) {
        if (!wxFileName::FileExists(Join(msys, "ucrt64\\bin\\" + wxString(name)))) {
            return false;
        }
    }
    return true;
}

std::vector<clPython::Step>
GetDownloadSteps(const wxString& text, const wxString& url, const wxString& sha256, const wxString& file)
{
    // A file with another sum is removed, so the next step finds no file and the setup stops
    const wxString check = "if ((Get-FileHash -Algorithm SHA256 -LiteralPath " + Quote(file) + ").Hash -ne " +
                           Quote(sha256) + ") { Remove-Item -Force -LiteralPath " + Quote(file) +
                           "; Write-Output 'This file is not the expected one, so it is not used.' }";
    return {
        {text, {GetSystemProgram("curl.exe"), "-fL", "--retry", "2", "-o", file, url}, file, {}},
        {_("Checking the file..."), {GetPowerShell(), "-NoProfile", "-Command", check}, file, {}},
    };
}

std::vector<clPython::Step> GetCppSteps(const wxString& tools, bool with_git)
{
    std::vector<clPython::Step> steps;
    const wxString msys = Join(tools, "msys64");
    const wxString bash = Join(msys, "usr\\bin\\bash.exe");
    const auto run = [&bash](const wxString& command) { return std::vector<wxString>{bash, "-lc", command}; };
    // A lock that a stopped pacman left behind stops every later one. It stays while a pacman of this MSYS2 runs
    const wxString unlock = "ps -e | grep -q /pacman || rm -f /var/lib/pacman/db.lck; ";
    // Written when MSYS2 was unpacked and started once. Without it, a stop or a full disk left a half MSYS2
    const wxString ready = Join(msys, kMsysReadyFile);
    if (!wxFileName::FileExists(ready)) {
        wxFileName::Mkdir(tools, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        const wxString installer = Join(tools, "msys2-base.sfx.exe");
        steps = GetDownloadSteps(
            _("Downloading MSYS2, the home of the compiler (43 MB)..."), kMsysUrl, kMsysSha256, installer);
        if (wxFileName::DirExists(msys)) {
            steps.insert(steps.begin(),
                         {_("Removing a half installed MSYS2..."),
                          {GetSystemProgram("cmd.exe"), "/c", "rmdir", "/s", "/q", msys},
                          {},
                          {}});
        }
        steps.push_back({_("Unpacking MSYS2..."), {installer, "-y", "-o" + tools + "\\"}, bash, {}});
        steps.push_back(Remove(_("Unpacking MSYS2..."), installer));
        // The first start prepares MSYS2. Then it updates itself, twice as its documentation says
        steps.push_back({_("Starting MSYS2 for the first time..."), run("true"), {}, {}});
        steps.push_back({_("Starting MSYS2 for the first time..."),
                         run("[ -s /etc/pacman.d/gnupg/pubring.gpg ] && touch /" + wxString(kMsysReadyFile)),
                         {},
                         {}});
        steps.push_back({_("Updating MSYS2..."), run(unlock + "pacman --noconfirm -Syuu"), {}, {}});
        steps.push_back({_("Updating MSYS2..."), run(unlock + "pacman --noconfirm -Syuu"), {}, {}});
    }
    wxString command = "pacman --noconfirm -Syu --needed";
    for (const char* name : {"gcc", "gdb", "make", "clang-tools-extra", "xmake", "pkgconf"}) {
        command << " mingw-w64-ucrt-x86_64-" << name;
    }
    if (with_git) {
        command << " mingw-w64-ucrt-x86_64-git";
    }
    steps.push_back({_("Downloading the compiler, debugger and tools (about 400 MB, this takes a while)..."),
                     run(unlock + command),
                     Join(msys, "ucrt64\\bin\\xmake.exe"),
                     {}});
    return steps;
}

std::vector<clPython::Step>
GetRustSteps(const wxString& tools, const wxString& cargo_home, const wxString& toolchain, bool has_visual_studio)
{
    std::vector<clPython::Step> steps;
    const wxString rustup = Join(cargo_home, "bin\\rustup.exe");
    const wxString analyzer = Join(cargo_home, "bin\\rust-analyzer.exe");
    if (wxFileName::FileExists(rustup)) {
        // Rust is there, only a part of it is missing
        const bool needs_gnu = toolchain.empty() || (toolchain.Contains("windows-msvc") && !has_visual_studio);
        if (needs_gnu) {
            steps.push_back({_("Downloading Rust..."),
                             {rustup, "toolchain", "install", kRustToolchain, "--profile", "minimal"},
                             {},
                             {}});
            steps.push_back({_("Downloading Rust..."), {rustup, "default", kRustToolchain}, {}, {}});
        }
        std::vector<wxString> add = {rustup, "component", "add"};
        for (const char* name : {"rust-analyzer", "rust-src", "rustfmt", "clippy"}) {
            add.push_back(name);
        }
        steps.push_back({_("Downloading the missing tools..."), add, analyzer, {}});
        return steps;
    }
    wxFileName::Mkdir(tools, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    const wxString installer = Join(tools, "rustup-init.exe");
    steps = GetDownloadSteps(_("Downloading the installer of Rust..."), kRustupUrl, kRustupSha256, installer);
    steps.push_back({_("Downloading and installing Rust, this takes a few minutes..."),
                     {installer,
                      "-y",
                      "--default-host",
                      "x86_64-pc-windows-gnu",
                      "--profile",
                      "minimal",
                      "--component",
                      kRustComponents},
                     analyzer,
                     {}});
    steps.push_back(Remove(_("Cleaning up..."), installer));
    return steps;
}
} // namespace clWindowsSetup
