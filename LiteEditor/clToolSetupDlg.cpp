#include "clToolSetupDlg.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "LSP/PythonTools.hpp"
#include "Platform/Platform.hpp"
#include "Rust/clCargo.hpp"
#include "Rust/clCargoProject.hpp"
#include "StringUtils.h"
#include "Theme/clTheme.hpp"
#include "Xmake/clXmake.hpp"
#include "Xmake/clXmakeProject.hpp"
#include "clSystemPackages.hpp"
#include "clWindowsSetup.hpp"
#include "clWindowsTools.hpp"
#include "cl_standard_paths.h"
#include "event_notifier.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"
#include "terminal_view.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <algorithm>
#include <vector>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/datetime.h>
#include <wx/display.h>
#include <wx/filename.h>
#include <wx/gauge.h>
#include <wx/log.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>
#include <wx/textctrl.h>
#include <wx/utils.h>
#include <wx/weakref.h>

namespace
{
// Windows has no shell for the scripts below: there, the windows start programs one by one, see clWindowsSetup
#ifdef __WXMSW__
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif
constexpr int kCheckIntervalMs = 1000;
const wxString kTerminalTitle = "Install programs";

// The file of the release page on GitHub, and what it must contain
const char* const kUrl = "https://github.com/xmake-io/xmake/releases/download/v%s/xmake-v%s.tar.gz";
const char* const kSha256 = "b995cc16378bc826661537e1caed2d5b9c25d10581370e80086670b85d6b71ed";

const char* const kXmakeScript = R"sh(
rm -f "$0"
set -e
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' INT TERM
cd "$work"
echo "@Downloading Xmake..."
if command -v curl >/dev/null; then
    curl -fsSL --retry 2 -o xmake.tar.gz "$1"
else
    wget -nv -O xmake.tar.gz "$1"
fi
echo "$2  xmake.tar.gz" | sha256sum -c - || { echo "The file is damaged, or it is not the expected one."; exit 1; }
tar xzf xmake.tar.gz
cd xmake-*/
echo "@Building Xmake, this takes about a minute..."
./configure --prefix="$HOME/.local"
make -j"$(getconf _NPROCESSORS_ONLN)"
echo "@Installing Xmake..."
make install PREFIX="$HOME/.local"
"$HOME/.local/bin/xmake" --version
)sh";

// The official installer of Rust. "$1": the folder of its page for this kind of computer, "$2": the tools
const char* const kRustUrl = "https://static.rust-lang.org/rustup/dist/";
const char* const kRustTools = "rust-analyzer,rust-src,rustfmt,clippy";
const char* const kRustScript = R"sh(
rm -f "$0"
set -e
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' INT TERM
cd "$work"
cargo_home="${CARGO_HOME:-$HOME/.cargo}"
if [ -x "$cargo_home/bin/rustup" ]; then
    # Rust is there, only a part of it is missing
    rustup="$cargo_home/bin/rustup"
    if ! "$rustup" show active-toolchain >/dev/null 2>&1; then
        echo "@Downloading Rust..."
        "$rustup" default stable --profile minimal 2>&1 || "$rustup" default stable
    fi
    echo "@Downloading the missing tools..."
    "$rustup" component add $(echo "$2" | tr , ' ')
else
    if command -v ldd >/dev/null && ldd --version 2>&1 | grep -qi musl; then libc=musl; else libc=gnu; fi
    url="$1$(uname -m)-unknown-linux-$libc/rustup-init"
    echo "@Downloading the installer of Rust..."
    if command -v curl >/dev/null; then
        curl -fsSL --retry 2 -o rustup-init "$url"
        curl -fsSL --retry 2 -o rustup-init.sha256 "$url.sha256"
    else
        wget -nv -O rustup-init "$url"
        wget -nv -O rustup-init.sha256 "$url.sha256"
    fi
    sha256sum -c rustup-init.sha256 || { echo "The file is damaged, or it is not the expected one."; exit 1; }
    chmod +x rustup-init
    echo "@Downloading and installing Rust, this takes a few minutes..."
    # Another Rust, for example one of the system, stays as it is
    RUSTUP_INIT_SKIP_PATH_CHECK=yes ./rustup-init -y --profile minimal --component "$2"
fi
"$cargo_home/bin/cargo" --version
"$cargo_home/bin/rust-analyzer" --version
)sh";

// The official installers of the AI agents. "$1": the address, "$2": the shell that it is written for
const char* const kAgentScript = R"sh(
rm -f "$0"
set -e
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' INT TERM
cd "$work"
echo "@Downloading and installing the AI agent, this takes a few minutes..."
# The whole file first: half of an installer must not run
if command -v curl >/dev/null; then
    curl -fsSL --retry 2 -o install.sh "$1"
else
    wget -nv -O install.sh "$1"
fi
CODEX_NON_INTERACTIVE=1 "$2" install.sh </dev/null
)sh";

bool HasCppTools() { return clWindowsSetup::HasCppTools(clWindowsTools::GetMsysRoot()); }

std::vector<clPython::Step> GetWindowsCppSteps()
{
    return clWindowsSetup::GetCppSteps(clWindowsTools::GetToolsFolder(), !ThePlatform->Which("git"));
}

std::vector<clPython::Step> GetWindowsRustSteps()
{
    // rustup stops when it finds another Rust in the PATH. That one stays as it is
    ::wxSetEnv("RUSTUP_INIT_SKIP_PATH_CHECK", "yes");
    return clWindowsSetup::GetRustSteps(clWindowsTools::GetToolsFolder(),
                                        clCargo::GetCargoHome(),
                                        wxFileName(clCargo::GetToolchain()).GetFullName(),
                                        clWindowsSetup::HasMsvcTools());
}

/// Windows: a Rust project is debugged with gdb, and some libraries compile C code with gcc
bool HasGnuTools() { return !kWindows || (ThePlatform->Which("gcc") && ThePlatform->Which("gdb")); }

/// Is there something of Rust itself to download?
bool NeedsRustDownload()
{
    return !clCargo::GetMissingTools().empty() ||
           (kWindows && wxFileName(clCargo::GetToolchain()).GetFullName().EndsWith("-msvc"));
}

/// What the C and C++ tools of Windows are, and a warning when the disk is nearly full
wxString GetWindowsCppText()
{
    const wxString folder = clWindowsTools::GetToolsFolder();
    wxString text;
    text << L"\n  \u2022 " << _("downloads MSYS2 from repo.msys2.org (43 MB), if it is not there yet") << L"\n  \u2022 "
         << _("downloads with it the compiler g++, the debugger gdb, make, clangd, Xmake and Git (about 400 MB)")
         << L"\n  \u2022 " << wxString::Format(_("puts all of this into the folder %s (about 2.5 GB)"), folder);
    wxLongLong free;
    if (wxGetDiskSpace(folder.BeforeFirst('\\') + "\\", nullptr, &free) &&
        free < wxLongLong(clWindowsSetup::kCppNeededGb) * 1024 * 1024 * 1024) {
        text << "\n\n"
             << wxString::Format(
                    _("This disk has less than %d GB free. That may not be enough."), clWindowsSetup::kCppNeededGb);
    }
    return text;
}

wxString GetWindowsRustText()
{
    wxString text;
    text << L"\n  \u2022 "
         << _("downloads Rust for MinGW with rustup, its official installer, from static.rust-lang.org (about "
              "175 MB), with rust-analyzer, rustfmt and clippy")
         << L"\n  \u2022 "
         << _("puts it into the folders .cargo and .rustup in your user folder (about 800 MB), and adds "
              ".cargo to your PATH");
    return text;
}

bool HasAny(std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        if (ThePlatform->Which(name)) {
            return true;
        }
    }
    return false;
}

using Programs = std::vector<wxString>;

void AddMissing(Programs& missing, std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        if (!HasAny({name})) {
            missing.push_back(name);
        }
    }
}

Programs GetMissingForXmake(bool needed)
{
    Programs missing;
    if (kWindows) {
        return missing;
    }
    if (needed) {
        if (!HasAny({"cc", "gcc", "clang"}) || !HasAny({"c++", "g++", "clang++"})) {
            missing.push_back("c++");
        }
        AddMissing(missing, {"make", "tar"});
        if (!HasAny({"curl", "wget"})) {
            missing.push_back("curl");
        }
    } else {
        AddMissing(missing, {"git", "unzip", "gdb"});
    }
    return missing;
}

Programs GetMissingForRust(bool needed)
{
    Programs missing;
    if (kWindows) {
        return missing;
    }
    if (needed) {
        if (!HasAny({"curl", "wget"})) {
            missing.push_back("curl");
        }
    } else {
        // Rust uses the linker of the C compiler
        if (!HasAny({"cc"})) {
            missing.push_back("cc");
        }
        AddMissing(missing, {"gdb"});
    }
    return missing;
}

std::vector<wxString> GetXmakeArguments()
{
    return {wxString::Format(kUrl, clXmake::kVersion, clXmake::kVersion), kSha256};
}

void Send(wxEventType type)
{
    clCommandEvent event(type);
    EventNotifier::Get()->AddPendingEvent(event);
}

/// The name of a program for the user
wxString GetProgramName(const wxString& program)
{
    if (program == "c++") {
        return _("a C++ compiler");
    } else if (program == "cc") {
        return _("a C compiler");
    }
    return program;
}
} // namespace

clToolSetupDlg::clToolSetupDlg(wxWindow* parent, const wxString& tool, const wxString& title)
    : wxDialog(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_tool(tool)
    , m_timer(this)
{
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    const auto flags = wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxTOP, 12);

    m_top = new wxBoxSizer(wxVERTICAL);
    sizer->Add(m_top, wxSizerFlags().Expand());
    m_text = new wxStaticText(this, wxID_ANY, wxEmptyString);
    sizer->Add(m_text, flags);

    m_missing = new wxStaticText(this, wxID_ANY, wxEmptyString);
    sizer->Add(m_missing, flags);
    m_commandText = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
    sizer->Add(m_commandText, flags);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    m_terminal = new wxButton(this, wxID_ANY, _("Write It in a Terminal"));
    m_copy = new wxButton(this, wxID_ANY, _("Copy"));
    row->Add(m_terminal);
    row->Add(m_copy, wxSizerFlags().Border(wxLEFT, 8));
    sizer->Add(row, flags);

    m_status = new wxStaticText(this, wxID_ANY, wxEmptyString);
    sizer->Add(m_status, flags);
    m_gauge = new wxGauge(this, wxID_ANY, 100, wxDefaultPosition, wxSize(-1, clTheme::Scale(8)));
    sizer->Add(m_gauge, flags);
    m_log = new wxTextCtrl(this,
                           wxID_ANY,
                           wxEmptyString,
                           wxDefaultPosition,
                           wxSize(-1, clTheme::Scale(56)),
                           wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    sizer->Add(m_log, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxTOP, 12));

    auto* buttons = new wxStdDialogButtonSizer;
    m_install = new wxButton(this, wxID_OK, _("Download and Install"));
    m_cancel = new wxButton(this, wxID_CANCEL, _("Not Now"));
    buttons->AddButton(m_install);
    buttons->AddButton(m_cancel);
    buttons->Realize();
    sizer->Add(buttons, wxSizerFlags().Expand().Border(wxALL, 12));
    SetSizer(sizer);
    m_install->SetDefault();

    m_install->Bind(wxEVT_BUTTON, &clToolSetupDlg::OnInstall, this);
    m_cancel->Bind(wxEVT_BUTTON, &clToolSetupDlg::OnCancel, this);
    m_terminal->Bind(wxEVT_BUTTON, &clToolSetupDlg::OnTerminal, this);
    m_copy->Bind(wxEVT_BUTTON, &clToolSetupDlg::OnCopyCommand, this);
    Bind(wxEVT_CLOSE_WINDOW, &clToolSetupDlg::OnClose, this);
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &clToolSetupDlg::OnOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &clToolSetupDlg::OnTerminated, this);
    Bind(wxEVT_TIMER, &clToolSetupDlg::OnTimer, this);
    // A new zoom or font: wrap the texts again and take the size that fits them, which may be smaller
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &clToolSetupDlg::OnThemeChanged, this);
}

void clToolSetupDlg::Start()
{
    CheckPrograms();
    SetState(IsReady() ? State::kDone : State::kReady);
    m_timer.Start(kCheckIntervalMs);
    CentreOnParent();
}

void clToolSetupDlg::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    CallAfter(&clToolSetupDlg::UpdateLayout);
}

clToolSetupDlg::~clToolSetupDlg()
{
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &clToolSetupDlg::OnThemeChanged, this);
    if (m_process) {
        m_process->Detach();
        m_process->Terminate();
        wxDELETE(m_process);
    }
}

void clToolSetupDlg::Restart()
{
    m_is_stopped = false;
    CheckPrograms();
    SetState(IsReady() ? State::kDone : State::kReady);
}

void clToolSetupDlg::CheckPrograms()
{
    Programs missing = GetMissingPrograms(true);
    m_can_install = missing.empty();
    for (const wxString& name : GetMissingPrograms(false)) {
        if (std::ranges::find(missing, name) == missing.end()) {
            missing.push_back(name);
        }
    }
    wxArrayString names;
    for (const wxString& name : missing) {
        names.Add(GetProgramName(name));
    }

    m_command = missing.empty() ? wxString() : clSystemPackages::GetInstallCommand(missing);
    const bool is_known = missing.empty() || !m_command.empty();
    wxString extra_name;
    if (const wxString extra = GetExtraCommand(extra_name); !extra.empty()) {
        names.Add(extra_name);
        m_command << (m_command.empty() ? "" : " && ") << extra;
    }
    if (m_command.StartsWith("sudo apt ")) {
        // The list of a new Ubuntu is empty or old, and then the packages are not found
        m_command.Prepend("sudo apt update && ");
    }

    wxString text;
    if (!names.empty()) {
        text << _("Your system does not have these programs yet: ") << wxJoin(names, ',', 0) << ".\n";
        text.Replace(",", ", ");
        if (is_known && kWindows) {
            text << _("You start this command yourself: press Enter in the terminal. It shows what it downloads and "
                      "asks first. It needs Go (winget install GoLang.Go).");
        } else if (is_known) {
            text << _("They need your password, so you start this command yourself: press Enter in the terminal.");
        } else {
            m_command.clear();
            text << _("Install them with the software manager of your system.");
        }
        if (!m_can_install && !IsInstalled()) {
            text << " " << _("After that you can press Download and Install.");
        }
    }
    OnChecked();
    if (m_missing_text != text || m_commandText->GetValue() != m_command) {
        m_missing_text = text;
        m_missing->SetLabel(text);
        m_commandText->ChangeValue(m_command);
        if (m_state == State::kReady && IsReady()) {
            SetState(State::kDone);
        } else {
            UpdateLayout();
        }
    }
}

void clToolSetupDlg::SetState(State state)
{
    m_state = state;
    m_text->SetLabel(state == State::kDone ? GetDoneText() : GetDescription());

    switch (state) {
    case State::kReady:
        m_status->SetLabel(m_is_stopped ? _("Stopped. To start again, press Download and Install.") : wxString());
        break;
    case State::kRunning:
        m_status->SetLabel(_("Starting..."));
        m_log->Clear();
        break;
    case State::kDone:
        m_status->SetLabel(wxEmptyString);
        break;
    case State::kFailed:
        m_status->SetLabel(wxString::Format(_("%s was not installed. The last lines below say why."), m_tool));
        break;
    }
    m_install->SetLabel(state == State::kFailed ? _("Try Again") : _("Download and Install"));
    m_cancel->SetLabel(state == State::kRunning ? _("Stop") : state == State::kDone ? _("Close") : _("Not Now"));
    // The boxes that are greyed while it runs
    OnChecked();
    UpdateLayout();
}

void clToolSetupDlg::UpdateLayout()
{
    const bool is_missing = !m_missing_text.empty() && m_state != State::kRunning;
    m_missing->Show(is_missing);
    m_commandText->Show(is_missing && !m_command.empty());
    m_terminal->Show(is_missing && !m_command.empty());
    m_copy->Show(is_missing && !m_command.empty());
    m_status->Show(!m_status->GetLabel().empty());
    m_gauge->Show(m_state == State::kRunning);
    // After "Stop" the log stays: it says how far it got
    m_log->Show(m_state == State::kRunning || m_state == State::kFailed || (m_state == State::kReady && m_is_stopped));
    m_install->Show(m_state != State::kDone && !IsInstalled());
    m_install->Enable(m_can_install && m_state != State::kRunning);

    // Never wider than the screen, which matters at a large zoom
    const int width = std::min(GetCharWidth() * 66, wxDisplay(this).GetClientArea().width - clTheme::Scale(64));
    // wxWidgets 3.3.2 does nothing for a width that it had before, also when the text is new
    m_text->Wrap(-1);
    m_text->Wrap(width);
    m_missing->Wrap(-1);
    m_missing->Wrap(width);
    SetMinSize(wxDefaultSize);
    Layout();
    Fit();

    // More room for the messages if the screen has it. The buttons must stay on the screen, also at 150% zoom
    const wxRect screen = wxDisplay(this).GetClientArea();
    const int margin = clTheme::Scale(48); // for the title bar
    wxRect rect = GetRect();
    if (m_log->IsShown()) {
        rect.height = std::max(rect.height, std::min(rect.height + clTheme::Scale(84), screen.height - margin));
    }
    rect.x = std::max(screen.x, std::min(rect.x, screen.GetRight() - rect.width));
    rect.y = std::max(screen.y, std::min(rect.y, screen.GetBottom() - margin - rect.height));
    if (rect != GetRect()) {
        SetSize(rect);
    }
}

void clToolSetupDlg::OnInstall(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (m_process || !m_can_install) {
        return;
    }
    m_is_stopped = false;
    m_is_cleaning = false;
    if (kWindows) {
        wxString rustup_home;
        if (!::wxGetEnv("RUSTUP_HOME", &rustup_home) || rustup_home.empty()) {
            rustup_home = wxGetHomeDir() + "\\.rustup";
        }
        m_parts = clWindowsSetup::FindParts(clWindowsTools::GetToolsFolder(),
                                            clCargo::GetCargoHome(),
                                            rustup_home,
                                            clStandardPaths::Get().GetUserDataDir());
    }
    m_steps = GetSteps();
    bool started = false;
    const wxString text = GetScript();
    if (text.empty()) {
        started = StartStep();
    } else {
        // CreateAsyncProcess() changes the line breaks of its arguments, so the script is a file. It deletes itself
        const wxString script = wxFileName::CreateTempFileName("codelite-setup");
        if (!script.empty() && FileUtils::WriteFileContent(wxFileName(script), text)) {
            std::vector<wxString> command = {"/bin/sh", script};
            for (const wxString& argument : GetScriptArguments()) {
                command.push_back(argument);
            }
            m_process = ::CreateAsyncProcess(this, command, IProcessCreateDefault, wxGetHomeDir());
            // The script is a step too: its end starts the next one
            m_steps.insert(m_steps.begin(), {wxEmptyString, {}, {}, {}});
            started = m_process != nullptr;
        }
    }
    SetState(started ? State::kRunning : State::kFailed);
}

/// Start the first of m_steps
bool clToolSetupDlg::StartStep()
{
    if (m_steps.empty()) {
        return false;
    }
    const auto& step = m_steps.front();
    m_step_output.clear();
    // "Stop" ends also the programs that the step started
    m_process = ::CreateAsyncProcess(this, step.command, IProcessCreateDefault | IProcessKillTree, wxGetHomeDir());
    if (m_process) {
        m_log->AppendText(step.text + "\n");
        m_status->SetLabel(step.text);
    } else {
        m_log->AppendText(wxString::Format(_("Could not start %s"), step.command[0]) + "\n");
    }
    return m_process != nullptr;
}

/// The first step ended: start the next one, when it worked. False: nothing runs now
bool clToolSetupDlg::StartNextStep()
{
    if (m_steps.empty()) {
        return false;
    }
    const auto step = m_steps.front();
    m_steps.erase(m_steps.begin());
    const bool worked = (step.may_fail || m_exit_code.value_or(0) == 0) &&
                        (step.file.empty() || wxFileName::Exists(step.file)) &&
                        (step.output.empty() || m_step_output.Contains(step.output));
    // Removing goes on until the end
    return (m_is_cleaning || (!m_is_stopped && worked)) && StartStep();
}

/// The log shows plain text: without the colour codes of a terminal
void clToolSetupDlg::AppendToLog(const wxString& text)
{
    wxString plain;
    StringUtils::StripTerminalColouring(text, plain);
    m_log->AppendText(plain);
}

void clToolSetupDlg::OnOutput(clProcessEvent& event)
{
    // The lines with "@" are the steps
    wxArrayString lines = wxSplit(event.GetOutput(), '\n', 0);
    for (wxString& line : lines) {
        if (line.StartsWith("@", &line)) {
            m_status->SetLabel(wxString(line).Trim());
        }
    }
    m_step_output << event.GetOutput();
    AppendToLog(wxJoin(lines, '\n', 0));
}

void clToolSetupDlg::OnTerminated(clProcessEvent& event)
{
    if (!event.GetOutput().empty()) {
        m_step_output << event.GetOutput();
        AppendToLog(event.GetOutput());
    }
    m_exit_code = m_process ? m_process->GetExitCode() : std::nullopt;
    wxDELETE(m_process);
    if (StartNextStep()) {
        return;
    }
    m_steps.clear();
    if (kWindows) {
        if (!m_is_cleaning) {
            // What did not finish is not left on the disk
            m_steps = clWindowsSetup::GetCleanupSteps(m_parts);
            m_is_cleaning = true;
            if (StartStep()) {
                m_cancel->Disable();
                return;
            }
            m_steps.clear();
            m_is_cleaning = false;
        } else {
            m_cancel->Enable();
            m_log->AppendText(_("The partly installed files were removed. The messages above say what happened.") +
                              "\n");
        }
        RememberWhatWasInstalled();
    }
    if (!IsShown()) {
        Show(); // the user must see how it ended
    }
    // Windows: the new tools are used at once
    clWindowsTools::AddToPath();
    clCommandEvent path_changed{wxEVT_TOOLS_PATH_CHANGED};
    EventNotifier::Get()->ProcessEvent(path_changed);
    CheckPrograms();
    if (!IsInstalled()) {
        SetState(m_is_stopped ? State::kReady : State::kFailed);
        m_log->ShowPosition(m_log->GetLastPosition());
        return;
    }
    SetState(IsReady() ? State::kDone : State::kReady);
    SendDone();
}

/// For the uninstaller, which asks if the downloaded tools are removed too
void clToolSetupDlg::RememberWhatWasInstalled()
{
    const wxString tools = clWindowsTools::GetToolsFolder();
    if (wxFileName::DirExists(tools)) {
        FileUtils::WriteFileContent(
            wxFileName(clStandardPaths::Get().GetUserDataDir(), "tools-folder.txt"), tools, wxConvUTF8);
    }
    // The part of Rust is only listed when there was no Rust before
    for (const auto& part : m_parts) {
        const wxString home = clCargo::GetCargoHome();
        if (!part.created.empty() && part.created[0] == home && wxFileName::FileExists(home + "\\bin\\rustup.exe")) {
            FileUtils::WriteFileContent(
                wxFileName(home, clWindowsSetup::kOwnRustFile), "CodeLite installed this Rust\n");
        }
    }
}

void clToolSetupDlg::TypeCommand()
{
    if (m_new_terminal) {
        // Without Enter: the user decides
        m_new_terminal->SendInput(m_command.ToStdString(wxConvUTF8));
        m_new_terminal = nullptr;
    }
}

void clToolSetupDlg::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_new_terminal && --m_ticks_to_type == 0) {
        TypeCommand();
    }
    if (m_state == State::kRunning) {
        m_gauge->Pulse();
    } else if (!m_missing_text.empty()) {
        // Perhaps the command in the terminal is ready
        CheckPrograms();
    }
}

void clToolSetupDlg::OnTerminal(wxCommandEvent& event)
{
    wxUnusedVar(event);
    auto* terminals = clGetManager()->GetTerminalManager();
    if (!terminals) {
        return;
    }
    terminals->CloseTerminalByTitle(kTerminalTitle);
    auto* terminal = terminals->AddTerminal(terminals->GetDefaultShell(), wxGetHomeDir(), std::nullopt, kTerminalTitle);
    if (terminal && terminal->GetCtrl()) {
        // The shell starts within about a second, and takes no text before that. See OnTimer()
        m_new_terminal = terminal->GetCtrl();
        m_timer.Start(kCheckIntervalMs);
        m_ticks_to_type = 2;
        terminal->GetCtrl()->CallAfter(&wxWindow::SetFocus);
    }
}

void clToolSetupDlg::OnCopyCommand(wxCommandEvent& event)
{
    wxUnusedVar(event);
    ::CopyToClipboard(m_command);
}

void clToolSetupDlg::OnCancel(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (m_is_cleaning) {
        return;
    }
    if (m_process) {
        // The script deletes its files
        m_is_stopped = true;
        m_process->Terminate();
        return;
    }
    Close();
}

void clToolSetupDlg::OnClose(wxCloseEvent& event)
{
    TypeCommand();
    if (m_process && event.CanVeto()) {
        // The install goes on; the window comes back when it ends, or from the Tools menu
        Hide();
        event.Veto();
        return;
    }
    Destroy();
}

// ---------------------------------------------------------------------------
// Xmake
// ---------------------------------------------------------------------------

namespace
{
class XmakeSetupDlg : public clToolSetupDlg
{
public:
    explicit XmakeSetupDlg(wxWindow* parent)
        : clToolSetupDlg(parent,
                         kWindows ? wxString(_("The C++ tools")) : wxString("Xmake"),
                         kWindows ? wxString(_("Set Up C and C++")) : wxString(_("Set Up Xmake")))
    {
        Start();
    }

private:
    bool IsInstalled() const override { return kWindows ? HasCppTools() : !clXmake::FindProgram().empty(); }

    wxString GetDescription() const override
    {
        wxString text;
        if (kWindows) {
            text << _("CodeLite builds C and C++ with the tools of MinGW and Xmake.") << "\n\n"
                 << _("If you agree, CodeLite does this now:") << GetWindowsCppText() << "\n\n"
                 << _("It needs no password. To remove it later, delete that folder.");
            return text;
        }
        wxString old;
        if (clXmake::FindProgram(&old).empty() && !old.empty()) {
            text << wxString::Format(_("Xmake %s is on this computer, but it is too old. It stays as it is."), old)
                 << "\n\n";
        }
        text << _("Xmake builds C and C++ projects and downloads the libraries that you choose.") << "\n\n"
             << _("If you agree, CodeLite does this now:") << "\n"
             << L"  \u2022 "
             << wxString::Format(_("downloads Xmake %s from github.com/xmake-io/xmake (3.4 MB)"), clXmake::kVersion)
             << "\n"
             << L"  \u2022 " << _("builds it on this computer, about one minute") << "\n"
             << L"  \u2022 " << _("puts it into the folder .local in your home folder (16 MB)") << "\n\n"
             << _("It needs no password and changes nothing else.");
        return text;
    }

    wxString GetDoneText() const override { return _("Xmake is ready. CodeLite can build your projects now."); }
    wxString GetScript() const override { return kWindows ? wxString() : wxString(kXmakeScript); }
    std::vector<wxString> GetScriptArguments() const override { return GetXmakeArguments(); }
    std::vector<clPython::Step> GetSteps() const override
    {
        return kWindows ? GetWindowsCppSteps() : std::vector<clPython::Step>{};
    }
    void SendDone() const override { Send(wxEVT_XMAKE_SETUP_DONE); }
    Programs GetMissingPrograms(bool needed) const override { return GetMissingForXmake(needed); }
};

// ---------------------------------------------------------------------------
// Rust
// ---------------------------------------------------------------------------

class RustSetupDlg : public clToolSetupDlg
{
public:
    explicit RustSetupDlg(wxWindow* parent)
        : clToolSetupDlg(parent, "Rust", _("Set Up Rust"))
    {
        Start();
    }

private:
    static bool HasRustup()
    {
        return kWindows ? wxFileName::FileExists(clCargo::GetCargoHome() + "/bin/rustup.exe")
                        : wxFileName::IsFileExecutable(clCargo::GetCargoHome() + "/bin/rustup");
    }

    bool IsInstalled() const override { return !NeedsRustDownload() && HasGnuTools(); }

    wxString GetDescription() const override
    {
        wxString text;
        if (kWindows) {
            text << _("Rust comes with Cargo, which builds your projects and downloads the libraries that you choose.")
                 << "\n\n"
                 << _("If you agree, CodeLite does this now:") << (NeedsRustDownload() ? GetWindowsRustText() : "")
                 << (HasGnuTools() ? wxString() : GetWindowsCppText()) << "\n\n"
                 << _("It needs no password. To remove it later: rustup self uninstall");
            return text;
        }
        if (HasRustup() && !clCargo::FindProgram().empty()) {
            text << _("Rust is on this computer, but a part of it is missing:") << " "
                 << wxJoin(clCargo::GetMissingTools(), ',', 0) << "\n\n"
                 << _("If you agree, CodeLite adds it now, with rustup, the official installer of Rust. It comes from "
                      "static.rust-lang.org (at most 25 MB) and goes into the folder .rustup in your home folder.")
                 << "\n\n"
                 << _("It needs no password and changes nothing else.");
            return text;
        }
        if (!clCargo::FindProgram().empty()) {
            text << _("Rust of your system is on this computer, but without the tools that complete and check your "
                      "code. It stays as it is. CodeLite uses the new one.")
                 << "\n\n";
        }
        text << _("Rust comes with Cargo, which builds your projects and downloads the libraries that you choose.")
             << "\n\n"
             << _("If you agree, CodeLite does this now, with rustup, the official installer of Rust:") << "\n"
             << L"  \u2022 " << _("downloads Rust from static.rust-lang.org (about 170 MB)") << "\n"
             << L"  \u2022 "
             << _("with it: rust-analyzer (completes your code), rustfmt (formats it), clippy (finds mistakes)") << "\n"
             << L"  \u2022 " << _("puts it into the folders .cargo and .rustup in your home folder (about 750 MB)")
             << "\n"
             << L"  \u2022 "
             << _("adds one line to .profile and to the settings of your shell, so that terminals find Rust") << "\n\n"
             << _("It needs no password and changes nothing else. To remove it later: rustup self uninstall");
        return text;
    }

    wxString GetDoneText() const override { return _("Rust is ready. CodeLite can build your projects now."); }
    wxString GetScript() const override { return kWindows ? wxString() : wxString(kRustScript); }
    std::vector<wxString> GetScriptArguments() const override { return {kRustUrl, kRustTools}; }
    std::vector<clPython::Step> GetSteps() const override
    {
        if (!kWindows) {
            return {};
        }
        std::vector<clPython::Step> steps;
        if (!HasGnuTools()) {
            steps = GetWindowsCppSteps();
        }
        if (NeedsRustDownload()) {
            const auto rust = GetWindowsRustSteps();
            steps.insert(steps.end(), rust.begin(), rust.end());
        }
        return steps;
    }
    void SendDone() const override { Send(wxEVT_CARGO_SETUP_DONE); }
    Programs GetMissingPrograms(bool needed) const override { return GetMissingForRust(needed); }
};

// ---------------------------------------------------------------------------
// Python
// ---------------------------------------------------------------------------

Programs GetMissingForPython()
{
    Programs missing;
    if (kWindows) {
        return missing; // curl and tar are a part of Windows
    }
    AddMissing(missing, {"tar"});
    if (!HasAny({"curl"})) {
        missing.push_back("curl");
    }
    return missing;
}

/// The Python language servers must be configured and started again
void PythonIsReady()
{
    PythonTools::Configure();
    wxCommandEvent changed(wxEVT_PYTHON_TOOLS_CHANGED);
    EventNotifier::Get()->AddPendingEvent(changed);
}

class PythonSetupDlg : public clToolSetupDlg
{
public:
    explicit PythonSetupDlg(wxWindow* parent)
        : clToolSetupDlg(parent, "Python", _("Set Up Python"))
    {
        Start();
    }

private:
    bool IsInstalled() const override { return clPython::IsSetUp(); }

    wxString GetDescription() const override
    {
        wxString text;
        text << _("uv makes the environment of each Python project and downloads the libraries that you choose.")
             << "\n\n"
             << _("If you agree, CodeLite does this now:") << "\n"
             << L"  \u2022 "
             << wxString::Format(
                    _("downloads uv %s from github.com/astral-sh/uv (17 MB), if you have none"), clPython::kUvVersion)
             << "\n"
             << L"  \u2022 "
             << (kWindows ? _("downloads a Python of its own, also when this computer has one (about 35 MB)")
                          : _("downloads Python, only if this computer has none (about 35 MB)"))
             << "\n"
             << L"  \u2022 " << _("downloads from pypi.org the tools that complete, check and debug your code (60 MB)")
             << "\n\n"
             << _("It needs no password. It puts them into CodeLite's folder in your home folder, and no project has "
                  "them in its libraries.");
        return text;
    }

    wxString GetDoneText() const override { return _("Python is ready."); }
    std::vector<clPython::Step> GetSteps() const override { return clPython::GetSetupSteps(); }
    void SendDone() const override { PythonIsReady(); }
    Programs GetMissingPrograms(bool needed) const override { return needed ? GetMissingForPython() : Programs{}; }
};

// ---------------------------------------------------------------------------
// Set Up This Computer
// ---------------------------------------------------------------------------

struct Agent {
    const char* name;
    const char* program;
    const char* url;
    const char* shell;
    const char* site;
};

/// From the web pages of the agents. All of them install into the home folder
const std::vector<Agent>& GetAgents()
{
    static const std::vector<Agent> agents = {
        {"Claude Code", "claude", "https://claude.ai/install.sh", "bash", "claude.ai"},
        {"Codex", "codex", "https://chatgpt.com/codex/install.sh", "sh", "chatgpt.com"},
        {"OpenCode", "opencode", "https://opencode.ai/install", "bash", "opencode.ai"},
    };
    return agents;
}

/// The official ways to get an agent on Windows. None of them needs an administrator
std::vector<clPython::Step> GetWindowsAgentSteps(const Agent& agent)
{
    const wxString program = agent.program;
    const wxString temp = wxStandardPaths::Get().GetTempDir() + "\\";
    const wxString curl = clWindowsSetup::GetSystemProgram("curl.exe");
    const wxString powershell = clWindowsSetup::GetSystemProgram("WindowsPowerShell\\v1.0\\powershell.exe");
    const wxString downloading = wxString::Format(_("Downloading %s, this takes a few minutes..."), agent.name);
    const wxString installing = wxString::Format(_("Installing %s..."), agent.name);

    if (program == "opencode") {
        // Its installer is a shell script, so the program comes from its official package on npm
        const wxString archive = temp + "codelite-opencode.tgz";
        const wxString folder = wxGetHomeDir() + "\\.local\\bin";
        wxFileName::Mkdir(folder, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        auto steps = clWindowsSetup::GetDownloadSteps(
            downloading,
            "https://registry.npmjs.org/opencode-windows-x64/-/opencode-windows-x64-1.19.6.tgz",
            "193569560a6e3fbb2977737ac3a7b7a05b7f262dec9bef29974967ffdacb1d7a",
            archive);
        steps.push_back({installing,
                         {clWindowsSetup::GetSystemProgram("tar.exe"),
                          "-xzf",
                          archive,
                          "-C",
                          folder,
                          "--strip-components=2",
                          "package/bin/opencode.exe"},
                         folder + "\\opencode.exe",
                         {}});
        return steps;
    }

    // The whole file first: half of an installer must not run
    const wxString script = temp + "codelite-" + program + "-install.ps1";
    wxString quoted = script;
    quoted.Replace("'", "''");
    wxString installed;
    if (program == "codex") {
        wxString local;
        ::wxGetEnv("LOCALAPPDATA", &local);
        installed = local + "\\Programs\\OpenAI\\Codex\\bin\\codex.exe";
    } else {
        installed = wxGetHomeDir() + "\\.local\\bin\\claude.exe";
    }
    wxString url = agent.url;
    url.Replace(".sh", ".ps1");
    return {
        {downloading, {curl, "-fsSL", "--retry", "2", "-o", script, url}, script, {}},
        {installing,
         {powershell,
          "-NoProfile",
          "-ExecutionPolicy",
          "Bypass",
          "-Command",
          "$env:CODEX_NON_INTERACTIVE='1'; & '" + quoted + "'"},
         installed,
         {}},
    };
}

bool HasAgent(const Agent& agent)
{
    // AgentDescription::FindInstalledProgram() knows more folders, but these are the ones of the installers
    if (HasAny({agent.program})) {
        return true;
    }
    for (const char* folder : {"/.local/bin/", "/.opencode/bin/", "/.npm-global/bin/", "/.bun/bin/"}) {
        if (wxFileName::IsFileExecutable(wxGetHomeDir() + folder + agent.program)) {
            return true;
        }
    }
    return false;
}

class ComputerSetupDlg : public clToolSetupDlg
{
public:
    explicit ComputerSetupDlg(wxWindow* parent)
        : clToolSetupDlg(parent, _("Something"), _("Set Up This Computer"))
    {
        auto* sizer = GetTopSizer();
        const auto flags = wxSizerFlags().Border(wxLEFT | wxRIGHT | wxTOP, 12);
        sizer->Add(new wxStaticText(this,
                                    wxID_ANY,
                                    _("Tick what you want to use. Only what is missing is installed. You find this "
                                      "window again in\nthe menu Tools, Set Up This Computer.")),
                   flags);

        auto* grid = new wxFlexGridSizer(2, 8, 24);
        const auto add = [&](const wxString& label, wxStaticText*& status) {
            auto* box = new wxCheckBox(this, wxID_ANY, label);
            status = new wxStaticText(this, wxID_ANY, wxEmptyString);
            grid->Add(box, wxSizerFlags().CenterVertical());
            grid->Add(status, wxSizerFlags().CenterVertical());
            box->Bind(wxEVT_CHECKBOX, &ComputerSetupDlg::OnChanged, this);
            return box;
        };
        m_cpp = add(_("C and C++"), m_cpp_status);
        m_rust = add(_("Rust"), m_rust_status);
        m_python = add(_("Python"), m_python_status);
        m_ai = add(_("AI agents (optional)"), m_ai_status);
        m_cpp->SetValue(true);

        m_agent = new wxChoice(this, wxID_ANY);
        for (const Agent& agent : GetAgents()) {
            m_agent->Append(agent.name);
        }
        m_agent->SetSelection(0);
        m_agent->Bind(wxEVT_CHOICE, &ComputerSetupDlg::OnChanged, this);
        grid->Add(m_agent, wxSizerFlags().Expand());
        sizer->Add(grid, flags);
        m_guard = clStandardPaths::Get().GetBinFolder() + "/codelite-agent-guard" + (kWindows ? ".exe" : "");
        if (!wxFileName::IsFileExecutable(m_guard)) {
            m_ai->Hide(); // this system or this build has no AI agents
            m_ai_status->Hide();
        }
        Start();
    }

private:
    bool NeedsXmake() const
    {
        return m_cpp->GetValue() && (kWindows ? !HasCppTools() : clXmake::FindProgram().empty());
    }
    bool NeedsRust() const { return m_rust->GetValue() && NeedsRustDownload(); }
    /// Windows: the C and C++ tools, because C++ is ticked or because Rust needs gcc and gdb
    bool NeedsWindowsCpp() const { return kWindows && (NeedsXmake() || (m_rust->GetValue() && !HasGnuTools())); }
    bool NeedsPython() const { return m_python->GetValue() && !clPython::IsSetUp(); }
    const Agent& GetAgent() const { return GetAgents()[std::max(0, m_agent->GetSelection())]; }
    bool NeedsAgent() const { return m_ai->GetValue() && !HasAgent(GetAgent()); }

    /// bubblewrap and the other parts of the lock, see AgentLocks::IsReady()
    bool HasLock() const
    {
        if (!m_has_lock && wxDateTime::UNow() - m_lock_time > wxTimeSpan::Seconds(3)) {
            wxLogNull no_log;
            wxArrayString output;
            wxArrayString errors;
            m_has_lock = wxExecute("\"" + m_guard + "\" check", output, errors, wxEXEC_SYNC | wxEXEC_NOEVENTS) == 0;
            m_lock_time = wxDateTime::UNow();
        }
        return m_has_lock;
    }

    bool IsInstalled() const override
    {
        return !NeedsXmake() && !NeedsWindowsCpp() && !NeedsRust() && !NeedsPython() && !NeedsAgent();
    }

    wxString GetDescription() const override
    {
        wxString text;
        const wxString bullet = L"\n  \u2022 ";
        if (NeedsWindowsCpp()) {
            text << GetWindowsCppText();
        } else if (NeedsXmake()) {
            text << bullet
                 << _("Xmake, which builds C and C++ projects and gets libraries: 3.4 MB from github.com, into the "
                      "folder .local");
        }
        if (NeedsRust() && kWindows) {
            text << GetWindowsRustText();
        } else if (NeedsRust()) {
            text << bullet
                 << _("Rust with its tools: about 170 MB from static.rust-lang.org, into the folders .cargo and "
                      ".rustup (750 MB), and one line in the settings of your shell");
        }
        if (NeedsPython()) {
            text << bullet
                 << (kWindows ? _("uv, a Python of its own and the Python tools (basedpyright, ruff, debugpy): about "
                                  "115 MB from github.com and pypi.org")
                              : _("uv and the Python tools (basedpyright, ruff, debugpy): about 80 MB from github.com "
                                  "and pypi.org, plus Python itself if there is none"));
        }
        if (NeedsAgent() && kWindows) {
            const wxString program = GetAgent().program;
            const wxString what = program == "claude"  ? _("about 170 MB (330 MB on the disk) from claude.ai")
                                  : program == "codex" ? _("about 170 MB (520 MB on the disk) from chatgpt.com")
                                                       : _("about 80 MB (210 MB on the disk) from registry.npmjs.org");
            text << bullet << wxString::Format(_("%s: %s. You need an account for it"), GetAgent().name, what);
        } else if (NeedsAgent()) {
            text << bullet
                 << wxString::Format(_("%s, with its own installer from %s. You need an account there"),
                                     GetAgent().name,
                                     GetAgent().site);
        }
        if (text.empty()) {
            return IsNothingTicked() ? _("Nothing is ticked.") : wxString(_("Your home folder has all that it needs."));
        }
        if (kWindows) {
            return _("CodeLite downloads this. It needs no password:") + text;
        }
        return _("CodeLite downloads this into your home folder. It needs no password:") + text;
    }

    bool IsNothingTicked() const
    {
        return !m_cpp->GetValue() && !m_rust->GetValue() && !m_python->GetValue() && !m_ai->GetValue();
    }

    wxString GetDoneText() const override
    {
        return IsNothingTicked() ? _("Nothing is ticked.") : wxString(_("Everything that you ticked is ready."));
    }

    wxString GetScript() const override
    {
        // Each part is on its own: when one of them fails, the others are still installed
        if (kWindows) {
            return {};
        }
        if (!NeedsXmake() && !NeedsRust() && !NeedsAgent()) {
            return {};
        }
        wxString script = "rm -f \"$0\"\nfailed=0\n";
        const auto add = [&script](const wxString& part, const std::vector<wxString>& arguments) {
            wxString text = part;
            text.Replace("rm -f \"$0\"\n", "");
            script << "(\nset --";
            for (const wxString& argument : arguments) {
                script << " '" << argument << "'"; // our own texts, without quotes inside
            }
            script << "\n" << text << ")\n[ $? = 0 ] || failed=1\n";
        };
        if (NeedsXmake()) {
            add(kXmakeScript, GetXmakeArguments());
        }
        if (NeedsRust()) {
            add(kRustScript, {kRustUrl, kRustTools});
        }
        if (NeedsAgent()) {
            add(kAgentScript, {GetAgent().url, GetAgent().shell});
        }
        return script + "exit $failed\n";
    }

    std::vector<clPython::Step> GetSteps() const override
    {
        std::vector<clPython::Step> steps;
        const auto add = [&steps](const std::vector<clPython::Step>& more) {
            steps.insert(steps.end(), more.begin(), more.end());
        };
        if (NeedsWindowsCpp()) {
            add(GetWindowsCppSteps());
        }
        if (kWindows && NeedsRust()) {
            add(GetWindowsRustSteps());
        }
        if (NeedsPython()) {
            add(clPython::GetSetupSteps());
        }
        if (kWindows && NeedsAgent()) {
            const auto agent_steps = GetWindowsAgentSteps(GetAgent());
            // For the uninstaller: it may remove only an agent that was not there before
            const wxString& file = agent_steps.back().file;
            if (!wxFileName::FileExists(file)) {
                m_new_agent = GetAgent().program;
                m_new_agent_file = file;
            }
            add(agent_steps);
        }
        return steps;
    }

    void SendDone() const override
    {
        if (!clXmake::FindProgram().empty()) {
            Send(wxEVT_XMAKE_SETUP_DONE);
        }
        if (!NeedsRustDownload()) {
            Send(wxEVT_CARGO_SETUP_DONE);
        }
        if (m_python->GetValue() && clPython::IsSetUp()) {
            PythonIsReady();
        }
    }

    Programs GetMissingPrograms(bool needed) const override
    {
        Programs missing;
        const auto add = [&missing](const Programs& programs) {
            for (const wxString& program : programs) {
                if (std::ranges::find(missing, program) == missing.end()) {
                    missing.push_back(program);
                }
            }
        };
        if (m_cpp->GetValue() && (!needed || NeedsXmake())) {
            add(GetMissingForXmake(needed));
            if (!needed) {
                add(GetMissingForCpp());
            }
        }
        if (m_rust->GetValue()) {
            add(GetMissingForRust(needed));
        }
        if (needed && NeedsPython()) {
            add(GetMissingForPython());
        }
        if (needed && NeedsAgent() && !HasAny({"curl", "wget"})) {
            add({"curl"});
        }
        return missing;
    }

    /// What C++ needs also when Xmake is there
    static Programs GetMissingForCpp()
    {
        Programs missing;
        if (kWindows) {
            return missing; // they come with the setup, see HasCppTools()
        }
        if (!HasAny({"c++", "g++", "clang++"})) {
            missing.push_back("c++");
        }
        if (!ThePlatform->WhichWithVersion("clangd", {16, 17, 18, 19, 20, 21, 22, 23, 24, 25})) {
            missing.push_back("clangd");
        }
        return missing;
    }

    wxString GetExtraCommand(wxString& name) const override
    {
        // Windows: the installer of CodeLite brings the safety tools. The script is only for a build of your own
        if (!m_ai->GetValue() || (kWindows && HasLockPrograms()) || HasLock()) {
            return {};
        }
        name = _("the safety tools for AI agents");
        if (kWindows) {
            // The script says what it downloads and asks first. It builds the internet gate with Go
            return "powershell -ExecutionPolicy Bypass -File \"" + clStandardPaths::Get().GetDataDir() +
                   "\\agent\\install-agent-tools.ps1\" -BinDir \"" + clStandardPaths::Get().GetBinFolder() + "\"";
        }
        return "bash " + clStandardPaths::Get().GetDataDir() + "/agent/install-agent-tools.sh";
    }

    void OnChecked() override
    {
        const auto show = [](wxStaticText* control, bool is_ready) {
            const wxString text = is_ready ? _("Ready") : _("Something is missing");
            if (control->GetLabel() != text) {
                control->SetLabel(text);
            }
        };
        show(m_cpp_status,
             kWindows
                 ? HasCppTools()
                 : !clXmake::FindProgram().empty() && GetMissingForXmake(false).empty() && GetMissingForCpp().empty());
        show(m_rust_status, !NeedsRustDownload() && HasGnuTools() && GetMissingForRust(false).empty());
        show(m_python_status, clPython::IsSetUp());
        RememberNewAgent();
        m_ai_status->SetLabel(!m_ai->GetValue()                   ? wxString()
                              : HasAgent(GetAgent()) && HasLock() ? _("Ready")
                              : kWindows && HasAgent(GetAgent()) && HasLockPrograms()
                                  ? _("Needs Git for Windows and Windows 11 with all updates")
                                  : _("Something is missing"));
        m_agent->Show(m_ai->GetValue());
        for (wxWindow* control : std::initializer_list<wxWindow*>{m_cpp, m_rust, m_python, m_ai, m_agent}) {
            control->Enable(!IsRunning());
        }
    }

    void OnChanged(wxCommandEvent& event)
    {
        wxUnusedVar(event);
        Restart();
    }

    /// Are the programs of the lock beside CodeLite? Windows
    static bool HasLockPrograms()
    {
        const wxString bin = clStandardPaths::Get().GetBinFolder();
        return wxFileName::FileExists(bin + "/mxc/wxc-exec.exe") &&
               wxFileName::FileExists(bin + "/codelite-agent-gate.exe");
    }

    void RememberNewAgent()
    {
        if (m_new_agent.empty() || !wxFileName::FileExists(m_new_agent_file)) {
            return;
        }
        const wxFileName list(clStandardPaths::Get().GetUserDataDir(), "agents-installed.txt");
        wxString text;
        if (list.FileExists()) {
            FileUtils::ReadFileContent(list, text, wxConvUTF8);
        }
        if (!text.Contains(m_new_agent + "\n")) {
            FileUtils::WriteFileContent(list, text + m_new_agent + "\n", wxConvUTF8);
        }
        m_new_agent.clear();
    }

    mutable wxString m_new_agent;      ///< Windows: the setup installs this agent now
    mutable wxString m_new_agent_file; ///< its program
    wxCheckBox* m_cpp = nullptr;
    wxCheckBox* m_rust = nullptr;
    wxCheckBox* m_python = nullptr;
    wxCheckBox* m_ai = nullptr;
    wxChoice* m_agent = nullptr;
    wxStaticText* m_cpp_status = nullptr;
    wxStaticText* m_rust_status = nullptr;
    wxStaticText* m_python_status = nullptr;
    wxStaticText* m_ai_status = nullptr;
    wxString m_guard;
    mutable bool m_has_lock = false;
    mutable wxDateTime m_lock_time = wxDateTime(time_t(0));
};

template <typename T>
void ShowWindow(wxWindow* parent)
{
    static wxWeakRef<T> window;
    if (!window) {
        window = new T(parent);
    }
    window->Show();
    window->Raise();
}
} // namespace

void clToolSetupDlg::OpenXmake(wxWindow* parent) { ShowWindow<XmakeSetupDlg>(parent); }

void clToolSetupDlg::OpenRust(wxWindow* parent) { ShowWindow<RustSetupDlg>(parent); }

void clToolSetupDlg::OpenPython(wxWindow* parent) { ShowWindow<PythonSetupDlg>(parent); }

void clToolSetupDlg::OpenComputer(wxWindow* parent) { ShowWindow<ComputerSetupDlg>(parent); }
