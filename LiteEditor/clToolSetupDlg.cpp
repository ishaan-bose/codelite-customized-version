#include "clToolSetupDlg.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "Platform/Platform.hpp"
#include "Rust/clCargo.hpp"
#include "Rust/clCargoProject.hpp"
#include "Theme/clTheme.hpp"
#include "Xmake/clXmake.hpp"
#include "Xmake/clXmakeProject.hpp"
#include "event_notifier.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"
#include "terminal_view.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <vector>
#include <wx/button.h>
#include <wx/filename.h>
#include <wx/gauge.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/weakref.h>

namespace
{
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

bool HasAny(std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        if (ThePlatform->Which(name)) {
            return true;
        }
    }
    return false;
}

void AddMissing(wxArrayString& missing, std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        if (!HasAny({name})) {
            missing.Add(name);
        }
    }
}

wxString GetPackagesCommand()
{
    if (HasAny({"apt-get"})) {
        return "sudo apt install build-essential gdb git curl unzip";
    } else if (HasAny({"dnf"})) {
        return "sudo dnf install gcc-c++ make gdb git curl unzip tar";
    } else if (HasAny({"pacman"})) {
        return "sudo pacman -S --needed base-devel gdb git curl unzip";
    } else if (HasAny({"zypper"})) {
        return "sudo zypper install gcc-c++ make gdb git curl unzip tar";
    }
    return {};
}
} // namespace

clToolSetupDlg::clToolSetupDlg(wxWindow* parent, const wxString& tool)
    : wxDialog(parent,
               wxID_ANY,
               wxString::Format(_("Set Up %s"), tool),
               wxDefaultPosition,
               wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_tool(tool)
    , m_timer(this)
{
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    const auto flags = wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxTOP, 12);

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
                           wxSize(-1, clTheme::Scale(140)),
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
}

void clToolSetupDlg::Start()
{
    CheckPrograms();
    SetState(IsInstalled() && m_command.empty() ? State::kDone : State::kReady);
    m_timer.Start(kCheckIntervalMs);
    CentreOnParent();
}

clToolSetupDlg::~clToolSetupDlg()
{
    if (m_process) {
        m_process->Detach();
        m_process->Terminate();
        wxDELETE(m_process);
    }
}

void clToolSetupDlg::CheckPrograms()
{
    wxArrayString missing = GetMissingPrograms(true);
    m_can_install = missing.empty();
    for (const wxString& name : GetMissingPrograms(false)) {
        missing.Add(name);
    }

    m_command = missing.empty() ? wxString() : GetPackagesCommand();
    wxString text;
    if (!missing.empty()) {
        text << _("Your system does not have these programs yet: ") << wxJoin(missing, ',', 0) << ".\n";
        text.Replace(",", ", ");
        if (m_command.empty()) {
            text << _("Install them with the software manager of your system.");
        } else {
            text << _("They need your password, so you start this command yourself: press Enter in the terminal.");
        }
    }
    if (m_missing->GetLabel() != text) {
        m_missing->SetLabel(text);
        m_commandText->ChangeValue(m_command);
        UpdateLayout();
    }
}

void clToolSetupDlg::SetState(State state)
{
    m_state = state;
    m_text->SetLabel(state == State::kDone ? GetDoneText() : GetDescription());

    switch (state) {
    case State::kReady:
        m_status->SetLabel(wxEmptyString);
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
    UpdateLayout();
}

void clToolSetupDlg::UpdateLayout()
{
    const bool is_missing = !m_missing->GetLabel().empty() && m_state != State::kRunning;
    m_missing->Show(is_missing);
    m_commandText->Show(is_missing && !m_command.empty());
    m_terminal->Show(is_missing && !m_command.empty());
    m_copy->Show(is_missing && !m_command.empty());
    m_status->Show(!m_status->GetLabel().empty());
    m_gauge->Show(m_state == State::kRunning);
    m_log->Show(m_state == State::kRunning || m_state == State::kFailed);
    m_install->Show(m_state != State::kDone && !IsInstalled());
    m_install->Enable(m_can_install && m_state != State::kRunning);

    const int width = GetCharWidth() * 66;
    // wxWidgets 3.3.2 does nothing for a width that it had before, also when the text is new
    m_text->Wrap(-1);
    m_text->Wrap(width);
    m_missing->Wrap(-1);
    m_missing->Wrap(width);
    SetMinSize(wxDefaultSize);
    Layout();
    Fit();
}

void clToolSetupDlg::OnInstall(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (m_process || !m_can_install) {
        return;
    }
    m_is_stopped = false;
    // CreateAsyncProcess() changes the line breaks of its arguments, so the script is a file. It deletes itself
    const wxString script = wxFileName::CreateTempFileName("codelite-setup");
    if (!script.empty() && FileUtils::WriteFileContent(wxFileName(script), GetScript())) {
        std::vector<wxString> command = {"/bin/sh", script};
        for (const wxString& argument : GetScriptArguments()) {
            command.push_back(argument);
        }
        m_process = ::CreateAsyncProcess(this, command, IProcessCreateDefault, wxGetHomeDir());
    }
    SetState(m_process ? State::kRunning : State::kFailed);
}

void clToolSetupDlg::OnOutput(clProcessEvent& event)
{
    m_log->AppendText(event.GetOutput());
    // The lines with "@" are the steps
    for (const wxString& line : wxSplit(event.GetOutput(), '\n', 0)) {
        if (line.StartsWith("@")) {
            m_status->SetLabel(line.Mid(1).Trim());
        }
    }
}

void clToolSetupDlg::OnTerminated(clProcessEvent& event)
{
    if (!event.GetOutput().empty()) {
        m_log->AppendText(event.GetOutput());
    }
    wxDELETE(m_process);
    if (!IsInstalled()) {
        SetState(m_is_stopped ? State::kReady : State::kFailed);
        m_log->ShowPosition(m_log->GetLastPosition());
        return;
    }
    SetState(State::kDone);
    clCommandEvent done(GetDoneEvent());
    EventNotifier::Get()->AddPendingEvent(done);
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
    } else if (!m_missing->GetLabel().empty()) {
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
    wxUnusedVar(event);
    TypeCommand();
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
        : clToolSetupDlg(parent, "Xmake")
    {
        Start();
    }

private:
    bool IsInstalled() const override { return !clXmake::FindProgram().empty(); }

    wxString GetDescription() const override
    {
        wxString text;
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
    const char* GetScript() const override { return kXmakeScript; }
    std::vector<wxString> GetScriptArguments() const override
    {
        return {wxString::Format(kUrl, clXmake::kVersion, clXmake::kVersion), kSha256};
    }
    wxEventType GetDoneEvent() const override { return wxEVT_XMAKE_SETUP_DONE; }

    wxArrayString GetMissingPrograms(bool needed) const override
    {
        wxArrayString missing;
        if (needed) {
            if (!HasAny({"cc", "gcc", "clang"}) || !HasAny({"c++", "g++", "clang++"})) {
                missing.Add(_("a C++ compiler"));
            }
            AddMissing(missing, {"make", "tar"});
            if (!HasAny({"curl", "wget"})) {
                missing.Add("curl");
            }
        } else {
            AddMissing(missing, {"git", "unzip", "gdb"});
        }
        return missing;
    }
};

// ---------------------------------------------------------------------------
// Rust
// ---------------------------------------------------------------------------

class RustSetupDlg : public clToolSetupDlg
{
public:
    explicit RustSetupDlg(wxWindow* parent)
        : clToolSetupDlg(parent, "Rust")
    {
        Start();
    }

private:
    static bool HasRustup() { return wxFileName::IsFileExecutable(clCargo::GetCargoHome() + "/bin/rustup"); }

    bool IsInstalled() const override { return clCargo::GetMissingTools().empty(); }

    wxString GetDescription() const override
    {
        wxString text;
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
    const char* GetScript() const override { return kRustScript; }
    std::vector<wxString> GetScriptArguments() const override { return {kRustUrl, kRustTools}; }
    wxEventType GetDoneEvent() const override { return wxEVT_CARGO_SETUP_DONE; }

    wxArrayString GetMissingPrograms(bool needed) const override
    {
        wxArrayString missing;
        if (needed) {
            if (!HasAny({"curl", "wget"})) {
                missing.Add("curl");
            }
        } else {
            // Rust uses the linker of the C compiler
            if (!HasAny({"cc"})) {
                missing.Add(_("a C compiler"));
            }
            AddMissing(missing, {"gdb"});
        }
        return missing;
    }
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
