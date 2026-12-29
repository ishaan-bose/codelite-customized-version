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
    return {text,
            {GetPowerShell(), "-NoProfile", "-Command", "Remove-Item -Force -LiteralPath " + Quote(file)},
            {},
            {},
            true};
}
} // namespace

namespace clWindowsSetup
{
wxString GetSystemProgram(const wxString& name) { return GetSystemRoot() + "\\System32\\" + name; }

bool HasMsvcTools()
{
    static int answer = -1; // asked often, and it starts a program
    if (answer == -1) {
        wxString programs;
        ::wxGetEnv("ProgramFiles(x86)", &programs);
        const wxString vswhere = programs + "\\Microsoft Visual Studio\\Installer\\vswhere.exe";
        wxArrayString output, errors;
        answer = wxFileName::FileExists(vswhere) &&
                 wxExecute("\"" + vswhere +
                               "\" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 "
                               "-property installationPath",
                           output,
                           errors,
                           wxEXEC_SYNC | wxEXEC_NOEVENTS) == 0 &&
                 !output.empty();
    }
    return answer == 1;
}

bool HasCppTools(const wxString& msys)
{
    if (msys.empty()) {
        return false;
    }
    for (const char* name : {"bin\\g++.exe", "bin\\gdb.exe", "bin\\mingw32-make.exe", "bin\\clangd.exe", kXmakeFile}) {
        if (!wxFileName::FileExists(Join(msys, "ucrt64\\" + wxString(name)))) {
            return false;
        }
    }
    return true;
}

std::vector<Part>
FindParts(const wxString& tools, const wxString& cargo_home, const wxString& rustup_home, const wxString& data_dir)
{
    std::vector<Part> parts;
    const auto exists = [](const wxString& path) { return wxFileName::Exists(path); };

    // C and C++. A MSYS2 that was complete before stays: it can hold libraries that were added later
    const wxString msys = Join(tools, "msys64");
    if (!exists(Join(msys, kMsysReadyFile))) {
        Part cpp{{msys, Join(tools, "msys2-base.sfx.exe")}, {}};
        for (const char* name :
             {"bin\\g++.exe", "bin\\gdb.exe", "bin\\mingw32-make.exe", "bin\\clangd.exe", kXmakeFile}) {
            cpp.proof.push_back(Join(msys, "ucrt64\\" + wxString(name)));
        }
        parts.push_back(cpp);
    }
    // Rust: only when there was none at all. A Rust of the user is never removed
    if (!exists(cargo_home) && !exists(rustup_home)) {
        parts.push_back(
            {{cargo_home, rustup_home, Join(tools, "rustup-init.exe")}, {Join(cargo_home, "bin\\rust-analyzer.exe")}});
    }
    // Python: the folders of CodeLite that are not there yet
    Part python{{}, {Join(data_dir, "python-tools\\Scripts\\ruff.exe"), Join(data_dir, "python-debugger\\debugpy")}};
    for (const char* name : {"uv", "python-tools", "python-debugger"}) {
        if (!exists(Join(data_dir, name))) {
            python.created.push_back(Join(data_dir, name));
        }
    }
    parts.push_back(python);
    return parts;
}

std::vector<clPython::Step> GetCleanupSteps(const std::vector<Part>& parts)
{
    std::vector<clPython::Step> steps;
    const wxString text = _("Removing the partly installed files...");
    for (const Part& part : parts) {
        bool finished = !part.proof.empty();
        for (const wxString& file : part.proof) {
            finished = finished && wxFileName::Exists(file);
        }
        if (finished) {
            continue;
        }
        for (const wxString& path : part.created) {
            if (wxFileName::DirExists(path)) {
                // Programs of MSYS2 that stay running in the background would keep their files
                const wxString bash = Join(path, "usr\\bin\\bash.exe");
                if (wxFileName::FileExists(bash)) {
                    steps.push_back({text, {bash, "-lc", "gpgconf --kill all"}, {}, {}, true});
                }
                steps.push_back({text, {GetSystemProgram("cmd.exe"), "/c", "rmdir", "/s", "/q", path}, {}, {}, true});
            } else if (wxFileName::FileExists(path)) {
                steps.push_back(Remove(text, path));
            }
        }
    }
    return steps;
}

std::vector<clPython::Step>
GetDownloadSteps(const wxString& text, const wxString& url, const wxString& sha256, const wxString& file)
{
    // A file with another sum is removed, so the next step finds no file and the setup stops
    // Not Get-FileHash: Windows PowerShell does not find it when CodeLite is started from PowerShell 7
    const wxString check = "if ([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash("
                           "[IO.File]::ReadAllBytes(" +
                           Quote(file) + "))).Replace('-','') -ne " + Quote(sha256) +
                           ") { Remove-Item -Force -LiteralPath " + Quote(file) +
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
        std::vector<clPython::Step> protect;
        wxString user, domain;
        if (tools.StartsWith("C:\\CodeLiteTools") && ::wxGetEnv("USERNAME", &user) &&
            ::wxGetEnv("USERDOMAIN", &domain)) {
            // A folder in C:\ can be changed by every user of the computer, and it holds programs
            protect.push_back({_("Protecting the folder of the tools..."),
                               {GetSystemProgram("icacls.exe"),
                                tools,
                                "/inheritance:r",
                                "/grant:r",
                                domain + "\\" + user + ":(OI)(CI)F",
                                "*S-1-5-18:(OI)(CI)F",
                                "*S-1-5-32-544:(OI)(CI)F"},
                               {},
                               {},
                               true});
        }
        steps = GetDownloadSteps(
            _("Downloading MSYS2, the home of the compiler (43 MB)..."), kMsysUrl, kMsysSha256, installer);
        if (wxFileName::DirExists(msys)) {
            steps.insert(steps.begin(),
                         {_("Removing a half installed MSYS2..."),
                          {GetSystemProgram("cmd.exe"), "/c", "rmdir", "/s", "/q", msys},
                          {},
                          {},
                          true});
        }
        steps.insert(steps.begin(), protect.begin(), protect.end());
        steps.push_back({_("Unpacking MSYS2..."), {installer, "-y", "-o" + tools + "\\"}, bash, {}});
        steps.push_back(Remove(_("Unpacking MSYS2..."), installer));
        // The first start prepares MSYS2. Then it updates itself, twice as its documentation says
        steps.push_back({_("Starting MSYS2 for the first time..."), run("true"), {}, {}});
        steps.push_back({_("Starting MSYS2 for the first time..."),
                         run("[ -s /etc/pacman.d/gnupg/pubring.gpg ] && touch /" + wxString(kMsysReadyFile)),
                         {},
                         {},
                         true});
        // The first update can end with an error when it updates MSYS2 itself
        steps.push_back({_("Updating MSYS2..."), run(unlock + "pacman --noconfirm -Syuu"), {}, {}, true});
        steps.push_back({_("Updating MSYS2..."), run(unlock + "pacman --noconfirm -Syuu"), {}, {}, true});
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
                     Join(msys, "ucrt64\\" + wxString(kXmakeFile)),
                     {}});
    return steps;
}

std::vector<clPython::Step>
GetRustSteps(const wxString& tools, const wxString& cargo_home, const wxString& toolchain, bool has_msvc_tools)
{
    std::vector<clPython::Step> steps;
    const wxString rustup = Join(cargo_home, "bin\\rustup.exe");
    const wxString analyzer = Join(cargo_home, "bin\\rust-analyzer.exe");
    if (wxFileName::FileExists(rustup)) {
        // Rust is there, only a part of it is missing. gdb can debug only what the Rust for MinGW builds, so it is
        // added next to one for the Microsoft compiler
        const bool needs_gnu = toolchain.empty() || toolchain.Contains("windows-msvc");
        if (needs_gnu) {
            steps.push_back({_("Downloading Rust..."),
                             {rustup, "toolchain", "install", kRustToolchain, "--profile", "minimal"},
                             {},
                             {}});
            // A Rust for the Microsoft compiler that works stays the default
            if (toolchain.empty() || !has_msvc_tools) {
                steps.push_back({_("Downloading Rust..."), {rustup, "default", kRustToolchain}, {}, {}});
            }
        }
        std::vector<wxString> add = {
            rustup, "component", "add", "--toolchain", needs_gnu ? wxString(kRustToolchain) : toolchain};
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
