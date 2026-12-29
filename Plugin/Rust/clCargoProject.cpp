#include "clCargoProject.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "Xmake/clXmakeProject.hpp" // wxEVT_BUILD_NOT_STARTED
#include "clCrateInstaller.hpp"
#include "clInfoBar.h"
#include "clProcessLock.hpp"
#include "clProjectLibraries.hpp" // wxEVT_LIBRARIES_CHANGED
#include "clWindowsTools.hpp"
#include "cl_config.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/xrc/xmlres.h>

wxDEFINE_EVENT(wxEVT_CARGO_SETUP_DONE, clCommandEvent);
wxDEFINE_EVENT(wxEVT_CARGO_TRUSTED, clCommandEvent);

namespace
{
constexpr int kUpdateDelayMs = 800;
constexpr size_t kMaxTrusted = 200;
const wxString kTrustedFolders = "rust/trusted-folders";

// These files are in the folder ".codelite" of the project
const wxString kShellFile = "cargo.sh";
const wxString kInfoFile = "cargo-info.json";
const wxString kCompleteFile = "cargo-complete"; // all the libraries are on this computer
const wxString kMessagesFile = "cargo-build.json";
const wxString kBuildOkFile = "cargo-build-ok";

const char* const kShellScript = R"sh(#!/bin/sh
# Written by CodeLite. Starts Cargo for the project in the current folder:
# sh cargo.sh <action> <cargo> <folder of rustup> <folder of cargo> [arguments]
action="$1"
cargo="$2"
data=.codelite
# Windows: the Unix tools, and g++ and the other tools of CodeLite
[ -n "$WINDIR" ] && PATH="/ucrt64/bin:/usr/bin:$PATH"
# In the lock of the AI the home folder is another one, so say where Rust is
export RUSTUP_HOME="$3"
export CARGO_HOME="$4"
# "cd" and "pwd": on Windows a path like C:/x can not be a part of PATH
PATH="$(cd "$(dirname "$cargo")" && pwd):$PATH"
export PATH
shift 4
# Windows: the toolchain that gdb can debug, when the usual one of this user is another one
if [ -n "$CODELITE_RUST_TOOLCHAIN" ] && [ ! -e rust-toolchain ] && [ ! -e rust-toolchain.toml ]; then
    export RUSTUP_TOOLCHAIN="$CODELITE_RUST_TOOLCHAIN"
fi

if [ "$action" = read ]; then
    # Reading never uses the internet, also not for another version of Rust
    export RUSTUP_AUTO_INSTALL=0
    export CARGO_NET_OFFLINE=true
    rm -f "$data/cargo-info.json" "$data/cargo-complete"
    "$cargo" metadata --no-deps --offline --format-version 1 </dev/null >"$data/cargo-info.new" &&
        mv "$data/cargo-info.new" "$data/cargo-info.json"
    # This works only when no library is missing. Some are only for other systems, so ask for this one
    host=$("$cargo" -vV | sed -n 's/^host: //p' | tr -d '\r')
    "$cargo" metadata --offline --format-version 1 --filter-platform "$host" </dev/null >/dev/null 2>&1 &&
        : >"$data/cargo-complete"
    exit
fi

rm -f "$data/cargo-build-ok"
export CARGO_TERM_COLOR=always
export CARGO_TERM_PROGRESS_WHEN=never
case "$action" in
build)
    # The messages for programs go into a file: they tell where the program is. The other ones are for the user
    "$cargo" build --message-format=json-render-diagnostics "$@" </dev/null 2>&1 >"$data/cargo-build.json"
    ;;
build-test)
    "$cargo" test --no-run --message-format=json-render-diagnostics "$@" </dev/null 2>&1 >"$data/cargo-build.json"
    ;;
test)
    "$cargo" test "$@" </dev/null 2>&1
    ;;
clippy)
    "$cargo" clippy --all-targets "$@" </dev/null 2>&1
    ;;
clean)
    "$cargo" clean </dev/null 2>&1
    ;;
esac && : >"$data/cargo-build-ok"
[ -f "$data/cargo-build-ok" ]
)sh";

time_t GetFileTime(const wxString& path) { return wxFileName::FileExists(path) ? wxFileModificationTime(path) : 0; }

wxString GetRealPath(const wxString& path) { return FileUtils::RealPath(path); }

wxString GetActiveSource()
{
    IEditor* editor = clGetManager()->GetActiveEditor();
    return editor ? GetRealPath(editor->GetFileName().GetFullPath()) : wxString();
}

wxString WithoutSlash(const wxString& folder) { return wxFileName(folder, wxEmptyString).GetPath(); }

// Short on purpose. It is the only question about this
wxString GetTrustText()
{
    return _(
        "Rust's helper (rust-analyzer) completes your code. To do that, it runs parts of a project's code as soon as "
        "it is opened. This is how Rust works in any editor, not only in CodeLite. Do you trust this project?");
}
} // namespace

clCargoProject::clCargoProject()
    : m_timer(this)
{
}

clCargoProject& clCargoProject::Get()
{
    // Never deleted: the events can arrive until the end of the program
    static auto* project = new clCargoProject;
    return *project;
}

void clCargoProject::Initialise()
{
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &clCargoProject::OnReadOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &clCargoProject::OnReadTerminated, this);
    Bind(wxEVT_TIMER, &clCargoProject::OnTimer, this);

    auto* notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_WORKSPACE_LOADED, &clCargoProject::OnWorkspaceLoaded, this);
    notifier->Bind(wxEVT_WORKSPACE_CLOSED, &clCargoProject::OnWorkspaceClosed, this);
    notifier->Bind(wxEVT_FILE_SAVED, &clCargoProject::OnFileSaved, this);
    notifier->Bind(wxEVT_FILE_CREATED, &clCargoProject::OnFilesChanged, this);
    notifier->Bind(wxEVT_FILE_DELETED, &clCargoProject::OnFilesChanged, this);
    notifier->Bind(wxEVT_PATH_MOVED, &clCargoProject::OnFilesChanged, this);
    notifier->Bind(wxEVT_BUILD_ENDED, &clCargoProject::OnBuildEnded, this);
    notifier->Bind(wxEVT_CARGO_SETUP_DONE, &clCargoProject::OnSetupDone, this);
    clGetManager()->GetInfoBar()->Bind(wxEVT_BUTTON, &clCargoProject::OnTrustButton, this, XRCID("trust_rust_project"));
}

// ---------------------------------------------------------------------------
// The project
// ---------------------------------------------------------------------------

wxString clCargoProject::GetFolder() const { return clFileSystemWorkspace::Get().GetDir(); }

wxString clCargoProject::GetDataFolder() const { return GetFolder() + "/.codelite/"; }

bool clCargoProject::IsOpen() const
{
    const auto& workspace = clFileSystemWorkspace::Get();
    if (!workspace.IsOpen()) {
        return false;
    }
    const auto config = workspace.GetSettings().GetSelectedConfig();
    // A folder can have both files. Then Cargo is often a helper of the C++ project
    return config && !config->IsRemoteTargetEnabled() && clCargo::IsProject(GetFolder()) &&
           !clXmake::IsProject(GetFolder());
}

bool clCargoProject::HasBuildCommand() const
{
    if (!IsOpen()) {
        return false;
    }
    const auto& targets = clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig()->GetBuildTargets();
    const auto iter = targets.find("build");
    return iter == targets.end() || iter->second.empty();
}

bool clCargoProject::HasProgram() const
{
    return IsOpen() && clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig()->GetExecutable().empty();
}

bool clCargoProject::IsRelease() const
{
    const auto config = clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig();
    return config && config->GetName().Lower().Contains("release");
}

wxString clCargoProject::GetProjectFile() const
{
    if (!IsOpen()) {
        return {};
    }
    const wxString package = clCargo::FindProject(GetActiveSource(), GetRealPath(GetFolder()));
    return (package.empty() || !HasSource(GetActiveSource()) ? GetFolder() : package) + "/" + clCargo::kProjectFile;
}

wxString clCargoProject::GetProgram() const
{
    if (!m_info) {
        return {};
    }
    const auto* target = m_target ? &*m_target : clCargo::FindTargetToRun(*m_info, GetActiveSource());
    if (!target) {
        return {};
    }
    // The project can choose another place, so ask the last build first
    wxString messages;
    const wxFileName file(GetDataFolder() + kMessagesFile);
    if (file.FileExists() && FileUtils::ReadFileContent(file, messages)) {
        const wxString program = clCargo::ParseProgram(messages, *target, m_target && m_is_test_program);
        if (!program.empty()) {
            return program;
        }
    }
    return m_target && m_is_test_program ? wxString() : clCargo::GetUsualProgram(*m_info, *target, IsRelease());
}

bool clCargoProject::HasSource(const wxString& filename) const
{
    if (!IsOpen()) {
        return false;
    }
    const wxString path = GetRealPath(filename);
    // It is not read before the user trusts it
    return m_info ? clCargo::HasSource(*m_info, path)
                  : path.EndsWith(".rs") && path.StartsWith(GetRealPath(GetFolder()) + wxFileName::GetPathSeparator());
}

// ---------------------------------------------------------------------------
// Trust
// ---------------------------------------------------------------------------

bool clCargoProject::IsTrusted(const wxString& folder)
{
    const wxString path = WithoutSlash(folder) + "/";
    const wxArrayString folders = clConfig::Get().Read(kTrustedFolders, wxArrayString());
    return std::ranges::any_of(folders, [&](const wxString& trusted) { return clCargo::IsInFolder(path, trusted); });
}

bool clCargoProject::MayStartTools(const wxString& folder)
{
    return IsTrusted(folder) || !clCargo::HasProjectCode(folder);
}

void clCargoProject::Trust(const wxString& folder)
{
    if (folder.empty() || IsTrusted(folder)) {
        return;
    }
    wxArrayString folders = clConfig::Get().Read(kTrustedFolders, wxArrayString());
    folders.Insert(WithoutSlash(folder), 0);
    if (folders.size() > kMaxTrusted) {
        folders.RemoveAt(kMaxTrusted, folders.size() - kMaxTrusted);
    }
    clConfig::Get().Write(kTrustedFolders, folders);

    clCommandEvent trusted(wxEVT_CARGO_TRUSTED);
    trusted.SetFileName(WithoutSlash(folder));
    EventNotifier::Get()->AddPendingEvent(trusted);
}

void clCargoProject::AskTrust(const wxString& folder, const wxString& text)
{
    const wxString path = WithoutSlash(folder);
    if (path.empty() || m_no_question.Index(path) != wxNOT_FOUND) {
        return;
    }
    m_no_question.Add(path);
    m_asked_folder = path;
    clGetManager()->DisplayMessage(text.empty() ? GetTrustText() : text,
                                   wxICON_QUESTION,
                                   {{XRCID("trust_rust_project"), _("Trust It")}, {wxID_CLOSE, _("Not Now")}});
}

void clCargoProject::OnTrustButton(wxCommandEvent& event)
{
    event.Skip(); // this closes the message
    Trust(m_asked_folder);
    Update();
}

bool clCargoProject::ConfirmTrust()
{
    if (IsTrusted(GetFolder())) {
        return true;
    }
    wxMessageDialog dialog(EventNotifier::Get()->TopFrame(),
                           GetTrustText() + "\n\n" + _("Building it runs its code too."),
                           _("Trust this project?"),
                           wxOK | wxCANCEL | wxCENTER | wxICON_QUESTION);
    dialog.SetOKCancelLabels(_("Trust It"), _("Cancel"));
    if (dialog.ShowModal() != wxID_OK || !IsOpen()) {
        return false;
    }
    if (m_asked_folder == WithoutSlash(GetFolder())) {
        clGetManager()->GetInfoBar()->Dismiss(); // the same question
    }
    Trust(GetFolder());
    return true;
}

// ---------------------------------------------------------------------------
// Read the project
// ---------------------------------------------------------------------------

bool clCargoProject::WriteScript() const
{
#ifdef __WXMSW__
    // For the script, see there
    ::wxSetEnv("CODELITE_RUST_TOOLCHAIN", clCargo::GetForcedToolchain());
#endif
    const wxFileName folder(GetDataFolder(), wxEmptyString);
    return (folder.DirExists() || folder.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) &&
           FileUtils::WriteFileContent(wxFileName(folder.GetPath(), kShellFile), kShellScript);
}

std::vector<wxString> clCargoProject::GetCommand(const wxString& action) const
{
    return {clWindowsTools::GetSh(),
            ".codelite/" + kShellFile,
            action,
            clWindowsTools::ToShellPath(clCargo::FindProgram()),
            clWindowsTools::ToShellPath(clCargo::GetRustupHome()),
            clWindowsTools::ToShellPath(clCargo::GetCargoHome())};
}

bool clCargoProject::IsStale() const
{
    // The event of a file that was just saved can arrive later than the command to build
    return m_is_stale || m_read_time != GetFileTime(GetFolder() + "/" + clCargo::kProjectFile) ||
           m_lock_time != GetFileTime(GetFolder() + "/Cargo.lock");
}

void clCargoProject::Update()
{
    m_is_stale = true;
    if (IsOpen()) {
        m_timer.StartOnce(kUpdateDelayMs);
    }
}

void clCargoProject::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    // While it is being read, m_is_stale starts it again at the end
    if (IsStale() && IsOpen() && !m_process && IsTrusted(GetFolder()) && !clCargo::FindProgram().empty()) {
        Read();
    }
}

void clCargoProject::Read()
{
    m_is_stale = false;
    m_read_time = GetFileTime(GetFolder() + "/" + clCargo::kProjectFile);
    m_lock_time = GetFileTime(GetFolder() + "/Cargo.lock");
    if (WriteScript()) {
        // Cargo reads the settings of the project now, so use the lock of the builds if there is one
        m_process =
            ::CreateAsyncProcess(this, GetCommand("read"), IProcessCreateDefault | IProcessBuildInLock, GetFolder());
    }
    if (!m_process) {
        clWARNING() << "Could not start Cargo to read" << GetFolder() << endl;
        ReadEnded();
    }
}

void clCargoProject::OnReadOutput(clProcessEvent& event)
{
    // A mistake in Cargo.toml is shown when the user builds
    clDEBUG() << "Cargo:" << event.GetOutput() << endl;
}

void clCargoProject::OnReadTerminated(clProcessEvent& event)
{
    if (event.GetProcess() != m_process) {
        // Of a project that was closed
        delete event.GetProcess();
        return;
    }
    wxDELETE(m_process);

    wxString text;
    const wxFileName file(GetDataFolder() + kInfoFile);
    m_info.reset();
    if (file.FileExists() && FileUtils::ReadFileContent(file, text)) {
        m_info = clCargo::ParseInfo(text);
    }
    m_lock_time = GetFileTime(GetFolder() + "/Cargo.lock"); // Cargo can write it when it reads the project
    const bool is_complete = m_info && wxFileName::FileExists(GetDataFolder() + kCompleteFile);
    m_missing = m_info && !is_complete ? clCrateInstaller::GetMissing(text) : wxArrayString();
    m_info_text = text;
    if (is_complete && m_is_incomplete) {
        // rust-analyzer could not read the project before
        clLanguageServerEvent restart(wxEVT_LSP_RESTART);
        restart.SetLspName("rust-analyzer");
        EventNotifier::Get()->AddPendingEvent(restart);
    }
    m_is_incomplete = !is_complete;
    ReadEnded();
}

void clCargoProject::ReadEnded()
{
    clCommandEvent changed{wxEVT_LIBRARIES_CHANGED};
    EventNotifier::Get()->AddPendingEvent(changed);

    if (IsPreparingBuild()) {
        if (IsStale()) {
            // It changed while it was read
            Read();
            return;
        }
        wxString target;
        target.swap(m_waiting_target);
        StartBuild(target);
    } else if (IsStale()) {
        Update();
    }
}

// ---------------------------------------------------------------------------
// Build
// ---------------------------------------------------------------------------

bool clCargoProject::IsCommand(const wxString& target)
{
    return target == "build" || target == "clean" || target == "tests" || target == "clippy";
}

void clCargoProject::PrepareStart()
{
    m_start_source = GetActiveSource();
    m_test.reset();
}

void clCargoProject::PrepareTest(const wxString& filename, const wxString& test, bool debug)
{
    m_start_source.reset();
    m_test = Test{GetRealPath(filename), test, debug};
}

void clCargoProject::NotStarted()
{
    m_start_source.reset();
    m_test.reset();
    clBuildEvent event(wxEVT_BUILD_NOT_STARTED);
    EventNotifier::Get()->AddPendingEvent(event);
}

void clCargoProject::Build(const wxString& target)
{
    if (IsPreparingBuild()) {
        return;
    }
    if (clCargo::FindProgram().empty()) {
        NotStarted();
        wxCommandEvent setup(wxEVT_MENU, XRCID("setup_rust"));
        EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(setup);
        return;
    }
    if (!ConfirmTrust()) {
        NotStarted();
        return;
    }
    m_timer.Stop();
    if (!m_process && !IsStale() && m_info) {
        StartBuild(target);
        return;
    }
    // Find out first which programs it has
    m_waiting_target = target;
    if (!m_process) {
        Read();
    }
}

void clCargoProject::StopPreparing()
{
    if (IsPreparingBuild()) {
        m_waiting_target.clear();
        NotStarted();
    }
}

void clCargoProject::StartBuild(const wxString& target)
{
    std::optional<wxString> start_source;
    std::optional<Test> test;
    start_source.swap(m_start_source);
    test.swap(m_test);
    m_target.reset();
    m_is_test_program = false;
    m_arguments.reset();

    wxString action = target == "tests" ? wxString("test") : target;
    std::vector<wxString> arguments;
    if (IsRelease() && target != "clean") {
        arguments.push_back("--release");
    }
    const auto add = [&arguments](const std::vector<wxString>& others) {
        arguments.insert(arguments.end(), others.begin(), others.end());
    };
    // When there is a mistake in Cargo.toml, m_info is empty. Then let Cargo say what is wrong
    if (target == "build" && start_source && m_info) {
        const auto* program = clCargo::FindTargetToRun(*m_info, *start_source);
        if (!program) {
            clGetManager()->DisplayMessage(
                _("This project is a library, so there is no program to start. Run > Run All Tests runs its tests."),
                wxICON_INFORMATION);
            NotStarted();
            return;
        }
        m_target = *program;
        add(clCargo::GetArguments(*program));
    } else if (target == "tests" && test && m_info) {
        const auto* program = clCargo::FindTestTarget(*m_info, test->filename);
        if (!program) {
            clGetManager()->DisplayMessage(
                _("This file is not a part of the project, so its tests can not run."), wxICON_INFORMATION);
            NotStarted();
            return;
        }
        add(clCargo::GetArguments(*program));
        if (test->debug) {
            action = "build-test";
            m_target = *program;
            m_is_test_program = true;
            m_arguments = test->name + " --nocapture --test-threads=1";
        } else {
            add({"--", test->name});
        }
    } else if (target == "tests") {
        // All of them, also when one fails
        add({"--no-fail-fast", "--"});
    }
    if (action == "test") {
        add({"--color", "always"});
    }

    wxString prepare; // the folder of the download project
    std::vector<wxString> prepare_command;
    if (target != "clean" && !m_missing.empty()) {
        if (!ConfirmDownload()) {
            NotStarted();
            return;
        }
        if (clProcessLock::IsBuildLocked()) {
            // There is no internet in the lock. Without the lock, Cargo downloads them itself
            prepare_command = clCrateInstaller::GetDownloadCommand(m_info_text, prepare);
        }
    }

    if (!WriteScript()) {
        ::clMessageBox(wxString::Format(_("CodeLite can not write in the folder of the project:\n%s"), GetFolder()),
                       "CodeLite",
                       wxICON_WARNING | wxCENTER);
        NotStarted();
        return;
    }
    std::vector<wxString> command = GetCommand(action);
    command.insert(command.end(), arguments.begin(), arguments.end());
    // The script does this too, but the lock of the builds may not start it
    clRemoveFile(GetDataFolder() + kBuildOkFile);
    m_is_building = true;
    if (!clFileSystemWorkspace::Get().StartBuild(command, prepare_command, prepare)) {
        NotStarted();
    }
}

bool clCargoProject::ConfirmDownload()
{
    const wxString question = GetFolder() + "\n" + wxJoin(m_missing, '\n', 0);
    if (m_accepted == question) {
        return true;
    }
    constexpr size_t kMaxNames = 12;
    wxString names;
    for (size_t i = 0; i < std::min(kMaxNames, m_missing.size()); ++i) {
        names << (i == 0 ? "" : ", ") << m_missing[i];
    }
    if (m_missing.size() > kMaxNames) {
        names << wxString::Format(_(" and %d more"), static_cast<int>(m_missing.size() - kMaxNames));
    }
    wxMessageDialog dialog(EventNotifier::Get()->TopFrame(),
                           _("The project uses libraries that are not on this computer yet:") + "\n\n" + names +
                               "\n\n" +
                               _("Cargo can download them from crates.io, with the libraries that they need. They go "
                                 "into the folder .cargo in your home folder, and all your projects share them."),
                           _("Download libraries"),
                           wxOK | wxCANCEL | wxCENTER);
    dialog.SetOKCancelLabels(_("Download and Build"), _("Cancel"));
    if (dialog.ShowModal() != wxID_OK || !IsOpen()) {
        return false;
    }
    m_accepted = question;
    return true;
}

bool clCargoProject::IsLastBuildOk() const { return wxFileName::FileExists(GetDataFolder() + kBuildOkFile); }

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

void clCargoProject::OnWorkspaceLoaded(clWorkspaceEvent& event)
{
    event.Skip();
    m_info.reset();
    m_is_stale = true;
    if (!IsOpen()) {
        return;
    }
    // The session, with its open files, is loaded first
    CallAfter([this]() {
        if (!IsOpen()) {
            return;
        }
        if (!clCargo::GetMissingTools().empty()) {
            const bool has_cargo = !clCargo::FindProgram().empty();
            clGetManager()->DisplayMessage(
                has_cargo
                    ? _("This is a Rust project. A part of Rust is missing on this computer: the one that completes "
                        "and checks your code.")
                    : _("This is a Rust project. CodeLite needs Rust to build it, and to complete your code."),
                wxICON_INFORMATION,
                {{XRCID("setup_rust"), _("Set Up Rust...")}, {wxID_CLOSE, _("Not Now")}});
        } else if (IsTrusted(GetFolder())) {
            Update();
        } else {
            AskTrust(GetFolder());
        }
    });
}

void clCargoProject::OnWorkspaceClosed(clWorkspaceEvent& event)
{
    event.Skip();
    m_timer.Stop();
    m_info.reset();
    m_waiting_target.clear();
    m_start_source.reset();
    m_test.reset();
    m_target.reset();
    m_arguments.reset();
    m_no_question.clear();
    m_missing.clear();
    m_is_incomplete = false;
    if (m_process) {
        m_process->Detach();
        m_process->Terminate();
        wxDELETE(m_process);
    }
}

void clCargoProject::OnSetupDone(clCommandEvent& event)
{
    event.Skip();
    if (!IsOpen()) {
        return;
    }
    if (IsTrusted(GetFolder())) {
        Update();
    } else {
        AskTrust(GetFolder());
    }
}

void clCargoProject::OnFileSaved(clCommandEvent& event)
{
    event.Skip();
    const wxString& path = event.GetFileName();
    if (IsOpen() && path.StartsWith(GetFolder()) && wxFileName(path).GetFullName() == clCargo::kProjectFile) {
        Update();
    }
}

void clCargoProject::OnFilesChanged(clFileSystemEvent& event)
{
    event.Skip();
    // For example a new file in src/bin is a new program
    if (IsOpen()) {
        Update();
    }
}

void clCargoProject::OnBuildEnded(clBuildEvent& event)
{
    event.Skip();
    m_is_building = false;
    if (HasBuildCommand() && !m_process && !IsPreparingBuild() && (IsStale() || !m_info || m_is_incomplete)) {
        Update();
    }
}
