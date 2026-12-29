#include "clXmakeProject.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "clInfoBar.h"
#include "clProcessLock.hpp"
#include "clProjectLibraries.hpp"
#include "clSystemPackages.hpp"
#include "clWindowsTools.hpp"
#include "cl_config.h"
#include "clangd/CompileCommandsGenerator.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileextmanager.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/xrc/xmlres.h>

wxDEFINE_EVENT(wxEVT_BUILD_NOT_STARTED, clBuildEvent);
wxDEFINE_EVENT(wxEVT_XMAKE_SETUP_DONE, clCommandEvent);

namespace
{
constexpr int kUpdateDelayMs = 800;
constexpr size_t kMaxTrusted = 200;
const wxString kTrustedFolders = "xmake/trusted-folders";

// Both files are written in the folder ".codelite" of the project each time before they are used
const wxString kShellFile = "xmake.sh";
const wxString kLuaFile = "xmake-info.lua";
const wxString kInfoFile = "xmake-info.json";
const wxString kBuildOkFile = "xmake-build-ok";

const char* const kShellScript = R"sh(#!/bin/sh
# Written by CodeLite. Starts Xmake for the project in the current folder:
# sh xmake.sh read|build|clean <xmake> <debug|release> [-y]
action="$1"
xmake="$2"
mode="$3"
yes="$4"
export XMAKE_STATS=n
data=.codelite
# Windows: the compiler is g++ of MinGW and the debugger is gdb. Without this, Xmake takes the one of Microsoft
platform=
if [ -n "$WINDIR" ]; then
    PATH="/ucrt64/bin:/usr/bin:$PATH"
    [ -x /ucrt64/bin/g++.exe ] && platform="-p mingw -a x86_64 --mingw=$(cygpath -m /ucrt64)"
fi
[ "$(id -u)" = 0 ] && export XMAKE_ROOT=y
# The lock of the AI can only read the shared libraries. The few that CodeLite could not install there go into the folder
# "build" of the project. A file for all projects does this: Xmake would save the settings of "xmake f" and "xmake g" in the
# project, where they would also change builds without the lock
if [ -n "$CODELITE_LOCK" ]; then
    mkdir -p "$HOME/.xmake" && echo 'set_policy("package.install_locally", true)' >"$HOME/.xmake/codelite-lock.lua"
    export XMAKE_RCFILES="$HOME/.xmake/codelite-lock.lua${XMAKE_RCFILES:+:$XMAKE_RCFILES}"
fi

case "$action" in
read)
    # With an own folder for the settings of Xmake, this never waits for a build in a terminal and never changes the
    # settings of the project. "private" means: no internet
    export XMAKE_COLORTERM=nocolor
    rm -rf "$data/xmake" "$data/xmake-info.json"
    mkdir -p "$data/xmake"
    [ -d .xmake ] && cp -r .xmake "$data/xmake/.xmake"
    export XMAKE_CONFIGDIR="$PWD/$data/xmake"
    "$xmake" f -m "$mode" $platform --require=n --policies="network.mode:private" </dev/null || exit 1
    # A new file makes clangd read everything again, so replace it only when it is different
    "$xmake" project -k compile_commands --lsp=clangd "$data/xmake" </dev/null &&
        ! cmp -s "$data/xmake/compile_commands.json" compile_commands.json &&
        cp "$data/xmake/compile_commands.json" compile_commands.json
    "$xmake" lua "$PWD/$data/xmake-info.lua" "$PWD/$data/xmake-info.json" </dev/null
    ;;
build)
    rm -f "$data/xmake-build-ok"
    # Xmake can remember libraries that were deleted since, or that the lock of the AI hides. Let it look again
    if [ -n "$yes" ]; then
        rm -f .xmake/*/*/cache/detect
        yes="--require=y $yes"
    fi
    # Xmake writes "error: " before the first error of the compiler. Without it, a click on the line finds the file
    { "$xmake" f -m "$mode" $platform $yes </dev/null && "$xmake" build </dev/null && : >"$data/xmake-build-ok"; } 2>&1 |
        sed -u 's/^error: \(\([A-Za-z]:\)\{0,1\}[^:]*:[0-9][0-9]*:\)/\1/'
    [ -f "$data/xmake-build-ok" ]
    ;;
clean)
    rm -f "$data/xmake-build-ok"
    "$xmake" clean </dev/null && : >"$data/xmake-build-ok"
    ;;
esac
)sh";

const char* const kLuaScript = R"lua(-- Written by CodeLite. Saves the targets and the missing libraries of a project
import("core.base.json")
import("core.project.config")
import("core.project.project")

function main(outputfile)
    config.load()
    project.load_targets()
    local info = {targets = {}, missing = {}}

    -- Packages that xmake.lua describes itself, with package("name"). Outside of the project, nobody knows them
    local own = {}
    for _, file in ipairs(project.allfiles()) do
        for name in (io.readfile(file) or ""):gmatch("package%s*%(?%s*[\"']([^\"']+)[\"']") do
            own[name] = true
        end
    end

    local requires, extra = project.requires_str()
    for _, require in ipairs(table.wrap(requires)) do
        local options = extra and extra[require] or {}
        local name = require:split("%s")[1]
        local package = project.required_package(options.alias or name)
        if not options.optional and not (package and package:enabled()) then
            -- "special": it is more than a name, a version and settings, so CodeLite can not install it by its name
            local library = {text = require, configs = {}, special = own[name] or false}
            for option, value in pairs(options) do
                if option == "configs" then
                    for key, config in pairs(value) do
                        if type(config) == "boolean" then
                            library.configs[tostring(key)] = config
                        else
                            library.special = true
                        end
                    end
                elseif option ~= "alias" and not (option == "system" and value == false) then
                    library.special = true
                end
            end
            table.insert(info.missing, library)
        end
    end

    for _, target in ipairs(project.ordertargets()) do
        local sources = {}
        for _, file in ipairs(target:sourcefiles()) do
            table.insert(sources, path.absolute(file, project.directory()))
        end
        local file = target:targetfile()
        table.insert(info.targets, {
            name = target:name(),
            kind = target:kind(),
            default = target:is_default(),
            file = file and path.absolute(file, project.directory()),
            sources = sources
        })
    end
    json.savefile(outputfile, info)
end
)lua";

bool IsSource(const wxString& filename)
{
    const wxString ext = wxFileName(filename).GetExt().Lower();
    return ext == "c" || ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "c++";
}

time_t GetFileTime(const wxString& path) { return wxFileName::FileExists(path) ? wxFileModificationTime(path) : 0; }

wxString GetRealPath(const wxString& path) { return FileUtils::RealPath(path); }
} // namespace

clXmakeProject::clXmakeProject()
    : m_timer(this)
{
}

clXmakeProject& clXmakeProject::Get()
{
    // Never deleted: the events can arrive until the end of the program
    static auto* project = new clXmakeProject;
    return *project;
}

void clXmakeProject::Initialise()
{
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &clXmakeProject::OnReadOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &clXmakeProject::OnReadTerminated, this);
    Bind(wxEVT_TIMER, &clXmakeProject::OnTimer, this);

    auto* notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_WORKSPACE_LOADED, &clXmakeProject::OnWorkspaceLoaded, this);
    notifier->Bind(wxEVT_WORKSPACE_CLOSED, &clXmakeProject::OnWorkspaceClosed, this);
    notifier->Bind(wxEVT_FILE_SAVED, &clXmakeProject::OnFileSaved, this);
    notifier->Bind(wxEVT_FILE_CREATED, &clXmakeProject::OnFilesCreated, this);
    notifier->Bind(wxEVT_FILE_DELETED, &clXmakeProject::OnFilesChanged, this);
    notifier->Bind(wxEVT_PATH_MOVED, &clXmakeProject::OnFilesChanged, this);
    notifier->Bind(wxEVT_BUILD_ENDED, &clXmakeProject::OnBuildEnded, this);
    notifier->Bind(wxEVT_XMAKE_SETUP_DONE, &clXmakeProject::OnSetupDone, this);
    clGetManager()->GetInfoBar()->Bind(wxEVT_BUTTON, &clXmakeProject::OnReadButton, this, XRCID("read_xmake_project"));
}

// ---------------------------------------------------------------------------
// The project
// ---------------------------------------------------------------------------

wxString clXmakeProject::GetFolder() const { return clFileSystemWorkspace::Get().GetDir(); }

bool clXmakeProject::IsOpen() const
{
    const auto& workspace = clFileSystemWorkspace::Get();
    if (!workspace.IsOpen()) {
        return false;
    }
    const auto config = workspace.GetSettings().GetSelectedConfig();
    return config && !config->IsRemoteTargetEnabled() && clXmake::IsProject(GetFolder());
}

bool clXmakeProject::HasBuildCommand() const
{
    if (!IsOpen()) {
        return false;
    }
    const auto& targets = clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig()->GetBuildTargets();
    const auto iter = targets.find("build");
    return iter == targets.end() || iter->second.empty();
}

bool clXmakeProject::HasProgram() const
{
    return IsOpen() && clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig()->GetExecutable().empty();
}

wxString clXmakeProject::GetMode() const
{
    const auto config = clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig();
    return config && config->GetName().Lower().Contains("release") ? "release" : "debug";
}

wxString clXmakeProject::GetProgram() const
{
    if (!m_info) {
        return {};
    }
    IEditor* editor = clGetManager()->GetActiveEditor();
    const wxString source = editor ? GetRealPath(editor->GetFileName().GetFullPath()) : wxString();
    const auto* target = clXmake::FindTargetToRun(*m_info, source);
    return target ? target->file : wxString();
}

wxArrayString clXmakeProject::GetPrograms() const
{
    wxArrayString programs;
    if (m_info) {
        for (const auto& target : m_info->targets) {
            if (target.kind == "binary" && !target.file.empty()) {
                programs.Add(target.file);
            }
        }
    }
    return programs;
}

bool clXmakeProject::HasSource(const wxString& filename) const
{
    return IsOpen() && m_info && clXmake::HasSource(*m_info, GetRealPath(filename));
}

bool clXmakeProject::IsTrusted(const wxString& folder)
{
    return clConfig::Get().Read(kTrustedFolders, wxArrayString()).Index(folder) != wxNOT_FOUND;
}

void clXmakeProject::Trust(const wxString& folder)
{
    wxArrayString folders = clConfig::Get().Read(kTrustedFolders, wxArrayString());
    if (folder.empty() || folders.Index(folder) != wxNOT_FOUND) {
        return;
    }
    folders.Insert(folder, 0);
    if (folders.size() > kMaxTrusted) {
        folders.RemoveAt(kMaxTrusted, folders.size() - kMaxTrusted);
    }
    clConfig::Get().Write(kTrustedFolders, folders);
}

bool clXmakeProject::ConfirmTrust(wxWindow* parent, const wxString& folder)
{
    if (IsTrusted(folder)) {
        return true;
    }
    wxMessageDialog dialog(parent,
                           _("This runs the code in the file xmake.lua of the project, with all your rights:") + "\n" +
                               folder + "\n\n" + _("Do you trust this project?"),
                           _("Trust this project?"),
                           wxOK | wxCANCEL | wxCENTER | wxICON_QUESTION);
    dialog.SetOKCancelLabels(_("Trust It"), _("Cancel"));
    if (dialog.ShowModal() != wxID_OK) {
        return false;
    }
    Trust(folder);
    return true;
}

// ---------------------------------------------------------------------------
// Read the project
// ---------------------------------------------------------------------------

bool clXmakeProject::WriteScripts() const
{
    const wxFileName folder(GetFolder() + "/.codelite", wxEmptyString);
    return (folder.DirExists() || folder.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL)) &&
           FileUtils::WriteFileContent(wxFileName(folder.GetPath(), kShellFile), kShellScript) &&
           FileUtils::WriteFileContent(wxFileName(folder.GetPath(), kLuaFile), kLuaScript);
}

bool clXmakeProject::IsStale() const
{
    // The event of a file that was just saved can arrive later than the command to build
    return m_is_stale || m_read_mode != GetMode() ||
           m_read_time != GetFileTime(GetFolder() + "/" + clXmake::kProjectFile);
}

bool clXmakeProject::IsMissing(const wxString& folder, const std::string& package) const
{
    if (!m_info || package.empty() || folder != GetFolder()) {
        return false;
    }
    // The entries are written as in xmake.lua, for example "fmt 10.x"
    return std::ranges::any_of(m_info->missing, [&package](const wxString& require) {
        return require.BeforeFirst(' ').ToStdString(wxConvUTF8) == package;
    });
}

void clXmakeProject::Update()
{
    m_is_stale = true;
    if (IsOpen()) {
        m_timer.StartOnce(kUpdateDelayMs);
    }
}

void clXmakeProject::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    // While it is being read, m_is_stale starts it again at the end
    if (IsStale() && IsOpen() && !m_process && IsTrusted(GetFolder()) && !clXmake::FindProgram().empty()) {
        Read();
    }
}

void clXmakeProject::Read()
{
    m_is_stale = false;
    m_read_mode = GetMode();
    m_read_time = GetFileTime(GetFolder() + "/" + clXmake::kProjectFile);
    m_compile_commands_time = GetFileTime(GetFolder() + "/compile_commands.json");
    if (WriteScripts()) {
        // The code of the project runs now, so use the lock of the builds if there is one
        m_process = ::CreateAsyncProcess(this,
                                         std::vector<wxString>{clWindowsTools::GetSh(),
                                                               ".codelite/" + kShellFile,
                                                               "read",
                                                               clWindowsTools::ToShellPath(clXmake::FindProgram()),
                                                               m_read_mode},
                                         IProcessCreateDefault | IProcessBuildInLock,
                                         GetFolder());
    }
    if (!m_process) {
        clWARNING() << "Could not start Xmake to read" << GetFolder() << endl;
        ReadEnded();
    }
}

void clXmakeProject::OnReadOutput(clProcessEvent& event)
{
    // A mistake in xmake.lua is shown when the user builds
    clDEBUG() << "Xmake:" << event.GetOutput() << endl;
}

void clXmakeProject::OnReadTerminated(clProcessEvent& event)
{
    if (event.GetProcess() != m_process) {
        // Of a project that was closed
        delete event.GetProcess();
        return;
    }
    wxDELETE(m_process);

    wxString text;
    const wxFileName file(GetFolder() + "/.codelite", kInfoFile);
    const auto old_time = m_compile_commands_time;
    m_compile_commands_time = GetFileTime(GetFolder() + "/compile_commands.json");
    m_info.reset();
    if (file.FileExists() && FileUtils::ReadFileContent(file, text)) {
        m_info = clXmake::ParseInfo(text);
    }
    // What is missing can be different now: the windows that show libraries read them again
    clCommandEvent libraries_changed{wxEVT_LIBRARIES_CHANGED};
    EventNotifier::Get()->AddPendingEvent(libraries_changed);
    if (old_time != m_compile_commands_time) {
        clCommandEvent generated(wxEVT_COMPILE_COMMANDS_JSON_GENERATED);
        EventNotifier::Get()->AddPendingEvent(generated);
    }
    if (m_info) {
        ReportNewFiles();
    }
    ReadEnded();
}

void clXmakeProject::ReadEnded()
{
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

void clXmakeProject::ReportNewFiles()
{
    wxArrayString files;
    files.swap(m_new_files);
    for (const wxString& path : files) {
        if (wxFileName::FileExists(path) && !HasSource(path)) {
            clGetManager()->DisplayMessage(
                wxString::Format(_("%s is not a part of the program: xmake.lua does not use files in this folder. Move "
                                   "it to the folder \"src\", or add it to add_files(...) in xmake.lua."),
                                 wxFileName(path).GetFullName()));
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// Build
// ---------------------------------------------------------------------------

void clXmakeProject::NotStarted()
{
    clBuildEvent event(wxEVT_BUILD_NOT_STARTED);
    EventNotifier::Get()->AddPendingEvent(event);
}

void clXmakeProject::Build(const wxString& target)
{
    if (IsPreparingBuild()) {
        return;
    }
    if (clXmake::FindProgram().empty()) {
        NotStarted();
        wxCommandEvent setup(wxEVT_MENU, XRCID("setup_xmake"));
        EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(setup);
        return;
    }
    const wxString folder = GetFolder();
    // The workspace can be closed while the question is open
    if (!ConfirmTrust(EventNotifier::Get()->TopFrame(), folder) || !IsOpen() || GetFolder() != folder) {
        NotStarted();
        return;
    }
    m_timer.Stop();
    if (target == "clean") {
        StartBuild(target);
    } else if (!m_process && !IsStale() && m_info) {
        StartBuild(target);
    } else {
        // Find out first which libraries are missing
        clGetManager()->SetStatusMessage(_("Reading the project..."), 3);
        m_waiting_target = target;
        if (!m_process) {
            Read();
        }
    }
}

void clXmakeProject::StopPreparing()
{
    if (IsPreparingBuild()) {
        m_waiting_target.clear();
        NotStarted();
    }
}

void clXmakeProject::StartBuild(const wxString& target)
{
    wxString yes;
    wxString prepare; // the folder of the install project
    std::vector<wxString> prepare_command;
    if (target != "clean" && m_info && !m_info->missing.empty()) {
        // Xmake can not install packages of the system: this needs the password of the user
        wxString packages;
        for (const wxString& require : m_info->missing) {
            wxString name;
            if (require.StartsWith("apt::", &name) && !name.StartsWith("-")) { // never an option for sudo apt
                packages << " " << clProcessLock::Quote(name.BeforeFirst(' '));
            }
        }
        if (!packages.empty() && clSystemPackages::GetManager() != clSystemPackages::Manager::kApt) {
            // The file was made on Ubuntu. Xmake can not find these on another system, also when they are installed
            ::wxMessageBox(_("The file xmake.lua uses packages of Ubuntu, and this system has other ones:") + "\n\n" +
                               packages + "\n\n" +
                               _("Delete their lines from xmake.lua, and add the libraries again with Add Library."),
                           "CodeLite",
                           wxOK | wxICON_INFORMATION | wxCENTER,
                           EventNotifier::Get()->TopFrame());
            m_is_stale = true;
            NotStarted();
            return;
        }
        if (!packages.empty()) {
            const wxString command = clSystemPackages::GetInstallPrefix() + packages;
            wxMessageDialog dialog(
                EventNotifier::Get()->TopFrame(),
                _("The project uses packages of the system that are not installed yet. They need your "
                  "password, so run this command in a terminal, and then build again:") +
                    "\n\n" + command,
                _("Install packages"),
                wxOK | wxCANCEL | wxCENTER);
            dialog.SetOKCancelLabels(_("Copy the Command"), _("Cancel"));
            if (dialog.ShowModal() == wxID_OK) {
                ::CopyToClipboard(command);
            }
            // They can be installed when the user builds again
            m_is_stale = true;
            NotStarted();
            return;
        }
        const wxString missing = wxJoin(m_info->missing, '\n', 0);
        const bool is_locked = clProcessLock::IsBuildLocked();
        const bool needs_vcpkg =
            std::ranges::any_of(m_info->install_lines, [](const wxString& line) { return line.Contains("\"vcpkg::"); });
        const wxString question = GetFolder() + "\n" + missing + "\n" + wxJoin(m_info->install_lines, '\n', 0);
        if (m_accepted != question) {
            wxString text;
            text << _("The project uses libraries that are not on this computer yet:") << "\n\n"
                 << missing << "\n\n"
                 << _("Xmake can download them, with the libraries that they need, and build them. They go into the "
                      "folder .xmake in your home folder, no password is needed. The first time, Xmake also downloads "
                      "its list of libraries (about 45 MB). The first build can take some minutes.");
            if (is_locked && needs_vcpkg && clXmake::FindVcpkg().empty()) {
                text << " " << _("vcpkg, a second package manager, is downloaded too (about 90 MB).");
            }
            if (is_locked && !m_info->not_shared.empty()) {
                text << "\n\n"
                     << wxString::Format(_("The AI is on for this project, so these are installed only for it, in its "
                                           "folder \"build\": %s"),
                                         wxJoin(m_info->not_shared, ' ', 0));
            }
            wxMessageDialog dialog(
                EventNotifier::Get()->TopFrame(), text, _("Download libraries"), wxOK | wxCANCEL | wxCENTER);
            dialog.SetOKCancelLabels(_("Download and Build"), _("Cancel"));
            if (dialog.ShowModal() != wxID_OK) {
                NotStarted();
                return;
            }
            if (!IsOpen()) {
                return;
            }
            m_accepted = question;
        }
        if (is_locked && !m_info->install_lines.empty()) {
            const wxString vcpkg = clXmake::FindVcpkg();
            prepare = clXmake::WriteInstallProject("build", m_info->install_lines);
            prepare_command = clXmake::GetInstallCommand(
                prepare,
                !needs_vcpkg ? wxString() : (vcpkg.empty() ? clXmake::GetNewVcpkgFolder() : vcpkg),
                clXmake::Install::kLibrariesOfBuild);
            if (prepare.empty()) {
                NotStarted();
                return;
            }
        }
        yes = "-y";
    }

    if (!WriteScripts()) {
        ::clMessageBox(wxString::Format(_("CodeLite can not write in the folder of the project:\n%s"), GetFolder()),
                       "CodeLite",
                       wxICON_WARNING | wxCENTER);
        NotStarted();
        return;
    }
    std::vector<wxString> command = {clWindowsTools::GetSh(),
                                     ".codelite/" + kShellFile,
                                     target == "clean" ? "clean" : "build",
                                     clWindowsTools::ToShellPath(clXmake::FindProgram()),
                                     GetMode()};
    if (!yes.empty()) {
        command.push_back(yes);
    }
    // The script does this too, but the lock of the builds may not start it
    clRemoveFile(GetFolder() + "/.codelite/" + kBuildOkFile);
    m_is_building = true;
    if (!clFileSystemWorkspace::Get().StartBuild(command, prepare_command, prepare)) {
        NotStarted();
    }
}

bool clXmakeProject::IsLastBuildOk() const
{
    return wxFileName::FileExists(GetFolder() + "/.codelite/" + kBuildOkFile);
}

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

void clXmakeProject::OnWorkspaceLoaded(clWorkspaceEvent& event)
{
    event.Skip();
    m_info.reset();
    m_is_stale = true;
    if (!IsOpen() || !HasBuildCommand()) {
        return;
    }
    // The session, with its open files, is loaded first
    CallAfter([this]() {
        if (!IsOpen()) {
            return;
        }
        if (clXmake::FindProgram().empty()) {
            clGetManager()->DisplayMessage(
                _("This is an Xmake project. CodeLite needs Xmake to build it, and to complete your code."),
                wxICON_INFORMATION,
                {{XRCID("setup_xmake"), _("Set Up Xmake...")}, {wxID_CLOSE, _("Not Now")}});
        } else if (IsTrusted(GetFolder())) {
            Update();
        } else {
            clGetManager()->DisplayMessage(
                _("This is an Xmake project. To complete your code, CodeLite must read xmake.lua, and this runs the "
                  "code in it. Do this only if you trust the project."),
                wxICON_INFORMATION,
                {{XRCID("read_xmake_project"), _("Read It")}, {wxID_CLOSE, _("Not Now")}});
        }
    });
}

void clXmakeProject::OnWorkspaceClosed(clWorkspaceEvent& event)
{
    event.Skip();
    m_timer.Stop();
    m_info.reset();
    m_new_files.clear();
    m_waiting_target.clear();
    if (m_process) {
        m_process->Detach();
        m_process->Terminate();
        wxDELETE(m_process);
    }
}

void clXmakeProject::OnReadButton(wxCommandEvent& event)
{
    event.Skip(); // this closes the message
    if (IsOpen()) {
        Trust(GetFolder());
        Update();
    }
}

void clXmakeProject::OnSetupDone(clCommandEvent& event)
{
    event.Skip();
    Update();
}

void clXmakeProject::OnFileSaved(clCommandEvent& event)
{
    event.Skip();
    const wxString& path = event.GetFileName();
    if (!IsOpen() || !path.StartsWith(GetFolder())) {
        return;
    }
    // The settings of the workspace are saved when the user chooses Debug or Release
    const bool is_new_mode = path == clFileSystemWorkspace::Get().GetFileName() && m_info && m_read_mode != GetMode();
    if (is_new_mode || wxFileName(path).GetFullName() == clXmake::kProjectFile) {
        Update();
    } else if (IsSource(path) && m_info && !HasSource(path)) {
        // "Save As", or a new file that did not send an event
        Update();
    }
}

void clXmakeProject::OnFilesCreated(clFileSystemEvent& event)
{
    event.Skip();
    if (!IsOpen()) {
        return;
    }
    for (const wxString& path : event.GetPaths()) {
        if (IsSource(path) && path.StartsWith(GetFolder())) {
            m_new_files.Add(path);
            Update();
        }
    }
}

void clXmakeProject::OnFilesChanged(clFileSystemEvent& event)
{
    event.Skip();
    if (IsOpen()) {
        Update();
    }
}

void clXmakeProject::OnBuildEnded(clBuildEvent& event)
{
    event.Skip();
    m_is_building = false;
    // The libraries that were just downloaded are new for clangd, and the list of files can be too
    if (HasBuildCommand() && !m_process && !IsPreparingBuild()) {
        Update();
    }
}
