#include "clFileSystemWorkspace.hpp"

#include "AsyncProcess/asyncprocess.h"
#include "AsyncProcess/processreaderthread.h"
#include "Console/clConsoleBase.h"
#include "Debugger/debuggermanager.h"
#include "ICompilerLocator.h"
#include "Keyboard/clKeyboardManager.h"
#include "MovedPath.hpp"
#include "NewFileSystemWorkspaceDialog.h"
#include "Platform/Platform.hpp"
#include "RunDebug/ShellText.hpp"
#include "Rust/clCargoProject.hpp"
#include "StringUtils.h"
#include "Xmake/clXmakeProject.hpp"
#include "build_settings_config.h"
#include "clEnvironment.hpp"
#include "clFileSystemEvent.h"
#include "clFileSystemWorkspaceView.hpp"
#include "clFilesCollector.h"
#include "clPHPWorkspaceConverter.hpp"
#include "clProcessLock.hpp"
#include "clSFTPEvent.h"
#include "clShellHelper.hpp"
#include "clSystemPackages.hpp"
#include "clWorkspaceManager.h"
#include "clWorkspaceView.h"
#include "clangd/CompileCommandsGenerator.h"
#include "codelite_events.h"
#include "ctags_manager.h"
#include "editor_config.h"
#include "environmentconfig.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"
#include "macromanager.h"
#include "macros.h"
#include "shell_command.h"
#include "terminal_view.h"

#include <thread>
#include <wx/xrc/xmlres.h>

#define CHECK_ACTIVE_CONFIG()                 \
    if (!GetSettings().GetSelectedConfig()) { \
        return;                               \
    }

#define CHECK_EVENT(e)     \
    {                      \
        if (!IsOpen()) {   \
            e.Skip();      \
            return;        \
        }                  \
        event.Skip(false); \
    }

namespace
{
/// Can this program start in this folder? If not, `why` has a message for the user
bool CheckProgram(const wxString& exe, const wxString& wd, wxString& why)
{
    if (exe.empty()) {
        why = _("This folder has no program to run.\n\nOpen a C, C++ or Python file and try again: CodeLite then runs "
                "this file. Or enter your program in Workspace Settings > General > Program.");
        return false;
    }
    if (!wxFileName::DirExists(wd)) {
        why = wxString::Format(_("Cannot run the program: its working directory does not exist.\n\n%s\n\n"
                                 "Change it in Workspace Settings > General > Working directory."),
                               wd);
        return false;
    }

    wxString path = exe;
    if (exe.find_first_of(wxFileName::GetPathSeparators()) == wxString::npos) {
        // Only a name, for example "python3" or "main"
        if (ThePlatform->Which(exe)) {
            return true;
        }
    }
    wxFileName file(path);
    if (!file.IsAbsolute()) {
        file.MakeAbsolute(wd);
    }
    path = file.GetFullPath();
#ifdef __WXMSW__
    if (!wxFileName::FileExists(path) && file.GetExt().empty()) {
        path << ".exe";
    }
#endif
    const wxString help = _("Build the project first, or change it in Workspace Settings > General > Program. "
                            "If Program is empty, CodeLite runs the file that is open in the editor.");
    if (!wxFileName::FileExists(path)) {
        why = wxString::Format(_("Cannot run the program: this file does not exist.\n\n%s\n\n%s"), path, help);
        return false;
    }
    if (!wxFileName::IsFileExecutable(path)) {
        why = wxString::Format(_("Cannot run the program: this file is not a program.\n\n%s\n\n%s"), path, help);
        return false;
    }
    return true;
}
} // namespace

wxDEFINE_EVENT(wxEVT_FS_SCAN_COMPLETED, clFileSystemEvent);
wxDEFINE_EVENT(wxEVT_FS_NEW_WORKSPACE_FILE_CREATED, clFileSystemEvent);
clFileSystemWorkspace::clFileSystemWorkspace(bool dummy)
    : m_dummy(dummy)
{
    SetWorkspaceType("File System Workspace");
    if (!dummy) {
        EventNotifier::Get()->Bind(wxEVT_CMD_CLOSE_WORKSPACE, &clFileSystemWorkspace::OnCloseWorkspace, this);
        EventNotifier::Get()->Bind(wxEVT_CMD_OPEN_WORKSPACE, &clFileSystemWorkspace::OnOpenWorkspace, this);
        EventNotifier::Get()->Bind(wxEVT_CMD_RELOAD_WORKSPACE, &clFileSystemWorkspace::OnReloadWorkspace, this);
        EventNotifier::Get()->Bind(wxEVT_CMD_CREATE_NEW_WORKSPACE, &clFileSystemWorkspace::OnNewWorkspace, this);
        EventNotifier::Get()->Bind(wxEVT_ALL_EDITORS_CLOSED, &clFileSystemWorkspace::OnAllEditorsClosed, this);
        EventNotifier::Get()->Bind(wxEVT_FS_SCAN_COMPLETED, &clFileSystemWorkspace::OnScanCompleted, this);
        EventNotifier::Get()->Bind(wxEVT_SAVE_SESSION_NEEDED, &clFileSystemWorkspace::OnSaveSession, this);
        EventNotifier::Get()->Bind(wxEVT_SOURCE_CONTROL_PULLED, &clFileSystemWorkspace::OnSourceControlPulled, this);

        // Build events
        EventNotifier::Get()->Bind(wxEVT_BUILD_STARTING, &clFileSystemWorkspace::OnBuildStarting, this);
        EventNotifier::Get()->Bind(wxEVT_STOP_BUILD, &clFileSystemWorkspace::OnStopBuild, this);
        EventNotifier::Get()->Bind(wxEVT_GET_IS_BUILD_IN_PROGRESS, &clFileSystemWorkspace::OnIsBuildInProgress, this);
        EventNotifier::Get()->Bind(
            wxEVT_BUILD_CUSTOM_TARGETS_MENU_SHOWING, &clFileSystemWorkspace::OnCustomTargetMenu, this);

        Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &clFileSystemWorkspace::OnBuildProcessTerminated, this);
        Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &clFileSystemWorkspace::OnBuildProcessOutput, this);
        Bind(wxEVT_TERMINAL_EXIT, &clFileSystemWorkspace::OnExecProcessTerminated, this);

        // Exec events
        EventNotifier::Get()->Bind(wxEVT_CMD_EXECUTE_ACTIVE_PROJECT, &clFileSystemWorkspace::OnExecute, this);
        EventNotifier::Get()->Bind(wxEVT_CMD_IS_PROGRAM_RUNNING, &clFileSystemWorkspace::OnIsProgramRunning, this);
        EventNotifier::Get()->Bind(wxEVT_CMD_STOP_EXECUTED_PROGRAM, &clFileSystemWorkspace::OnStopExecute, this);
        // Debug events
        EventNotifier::Get()->Bind(wxEVT_QUICK_DEBUG_DLG_SHOWING, &clFileSystemWorkspace::OnQuickDebugDlgShowing, this);
        EventNotifier::Get()->Bind(
            wxEVT_QUICK_DEBUG_DLG_DISMISSED_OK, &clFileSystemWorkspace::OnQuickDebugDlgDismissed, this);

        EventNotifier::Get()->Bind(wxEVT_FILE_SAVED, &clFileSystemWorkspace::OnFileSaved, this);
        EventNotifier::Get()->Bind(wxEVT_FILE_RENAMED, &clFileSystemWorkspace::OnFileRenamed, this);
        EventNotifier::Get()->Bind(wxEVT_FILE_DELETED, &clFileSystemWorkspace::OnFileDeleted, this);
        EventNotifier::Get()->Bind(wxEVT_PATH_MOVED, &clFileSystemWorkspace::OnPathMoved, this);
        EventNotifier::Get()->Bind(
            wxEVT_FILES_MODIFIED_REPLACE_IN_FILES, &clFileSystemWorkspace::OnReplaceInFiles, this);
        EventNotifier::Get()->Bind(wxEVT_DBG_UI_START, &clFileSystemWorkspace::OnDebug, this);

        EventNotifier::Get()->Bind(wxEVT_FILE_CREATED, &clFileSystemWorkspace::OnFileSystemUpdated, this);
        EventNotifier::Get()->Bind(
            wxEVT_BUILD_OUTPUT_HOTSPOT_CLICKED, &clFileSystemWorkspace::OnTerminalLineClicked, this);
    }
}

clFileSystemWorkspace::~clFileSystemWorkspace()
{
    if (!m_dummy) {
        EventNotifier::Get()->Unbind(wxEVT_CMD_CLOSE_WORKSPACE, &clFileSystemWorkspace::OnCloseWorkspace, this);
        EventNotifier::Get()->Unbind(wxEVT_CMD_OPEN_WORKSPACE, &clFileSystemWorkspace::OnOpenWorkspace, this);
        EventNotifier::Get()->Unbind(wxEVT_CMD_RELOAD_WORKSPACE, &clFileSystemWorkspace::OnReloadWorkspace, this);
        EventNotifier::Get()->Unbind(wxEVT_CMD_CREATE_NEW_WORKSPACE, &clFileSystemWorkspace::OnNewWorkspace, this);
        EventNotifier::Get()->Unbind(wxEVT_ALL_EDITORS_CLOSED, &clFileSystemWorkspace::OnAllEditorsClosed, this);
        EventNotifier::Get()->Unbind(wxEVT_FS_SCAN_COMPLETED, &clFileSystemWorkspace::OnScanCompleted, this);
        EventNotifier::Get()->Unbind(wxEVT_SAVE_SESSION_NEEDED, &clFileSystemWorkspace::OnSaveSession, this);

        // parsing event
        EventNotifier::Get()->Unbind(wxEVT_SOURCE_CONTROL_PULLED, &clFileSystemWorkspace::OnSourceControlPulled, this);

        // Build events
        EventNotifier::Get()->Unbind(wxEVT_BUILD_STARTING, &clFileSystemWorkspace::OnBuildStarting, this);
        EventNotifier::Get()->Unbind(wxEVT_GET_IS_BUILD_IN_PROGRESS, &clFileSystemWorkspace::OnIsBuildInProgress, this);
        EventNotifier::Get()->Unbind(wxEVT_STOP_BUILD, &clFileSystemWorkspace::OnStopBuild, this);
        EventNotifier::Get()->Unbind(
            wxEVT_BUILD_CUSTOM_TARGETS_MENU_SHOWING, &clFileSystemWorkspace::OnCustomTargetMenu, this);
        EventNotifier::Get()->Unbind(
            wxEVT_BUILD_OUTPUT_HOTSPOT_CLICKED, &clFileSystemWorkspace::OnTerminalLineClicked, this);
        Unbind(wxEVT_ASYNC_PROCESS_TERMINATED, &clFileSystemWorkspace::OnBuildProcessTerminated, this);
        Unbind(wxEVT_ASYNC_PROCESS_OUTPUT, &clFileSystemWorkspace::OnBuildProcessOutput, this);
        Unbind(wxEVT_TERMINAL_EXIT, &clFileSystemWorkspace::OnExecProcessTerminated, this);

        // Exec events
        EventNotifier::Get()->Unbind(wxEVT_CMD_EXECUTE_ACTIVE_PROJECT, &clFileSystemWorkspace::OnExecute, this);
        EventNotifier::Get()->Unbind(wxEVT_CMD_IS_PROGRAM_RUNNING, &clFileSystemWorkspace::OnIsProgramRunning, this);
        EventNotifier::Get()->Unbind(wxEVT_CMD_STOP_EXECUTED_PROGRAM, &clFileSystemWorkspace::OnStopExecute, this);

        // Debug events
        EventNotifier::Get()->Unbind(
            wxEVT_QUICK_DEBUG_DLG_SHOWING, &clFileSystemWorkspace::OnQuickDebugDlgShowing, this);
        EventNotifier::Get()->Unbind(
            wxEVT_QUICK_DEBUG_DLG_DISMISSED_OK, &clFileSystemWorkspace::OnQuickDebugDlgDismissed, this);
        EventNotifier::Get()->Unbind(wxEVT_FILE_SAVED, &clFileSystemWorkspace::OnFileSaved, this);
        EventNotifier::Get()->Unbind(wxEVT_FILE_RENAMED, &clFileSystemWorkspace::OnFileRenamed, this);
        EventNotifier::Get()->Unbind(wxEVT_FILE_DELETED, &clFileSystemWorkspace::OnFileDeleted, this);
        EventNotifier::Get()->Unbind(wxEVT_PATH_MOVED, &clFileSystemWorkspace::OnPathMoved, this);
        EventNotifier::Get()->Unbind(
            wxEVT_FILES_MODIFIED_REPLACE_IN_FILES, &clFileSystemWorkspace::OnReplaceInFiles, this);
        EventNotifier::Get()->Unbind(wxEVT_DBG_UI_START, &clFileSystemWorkspace::OnDebug, this);

        EventNotifier::Get()->Unbind(wxEVT_FILE_CREATED, &clFileSystemWorkspace::OnFileSystemUpdated, this);
    }
}

wxString clFileSystemWorkspace::GetActiveProjectName() const { return ""; }

wxString clFileSystemWorkspace::GetFileName() const { return m_filename.GetFullPath(); }
wxString clFileSystemWorkspace::GetDir() const { return m_filename.GetPath(); }

wxString clFileSystemWorkspace::GetFilesMask() const
{
    clFileSystemWorkspaceConfig::Ptr_t conf = m_settings.GetSelectedConfig();
    if (conf) {
        return conf->GetFileExtensions();
    }
    return wxEmptyString;
}

wxFileName clFileSystemWorkspace::GetProjectFileName(const wxString& projectName) const
{
    wxUnusedVar(projectName);
    return wxFileName();
}

void clFileSystemWorkspace::GetProjectFiles(const wxString& projectName, wxArrayString& files) const {}

wxString clFileSystemWorkspace::GetProjectFromFile(const wxFileName& filename) const { return ""; }

void clFileSystemWorkspace::GetWorkspaceFiles(wxArrayString& files) const
{
    files.clear();
    files.Alloc(m_files.GetSize());
    for (const wxFileName& file : m_files) {
        files.Add(file.GetFullPath());
    }
}

wxArrayString clFileSystemWorkspace::GetWorkspaceProjects() const { return {}; }

bool clFileSystemWorkspace::IsBuildSupported() const { return true; }

bool clFileSystemWorkspace::IsProjectSupported() const { return false; }

void clFileSystemWorkspace::CacheFiles(bool force)
{
    // should we force a rescan of the files?
    if (force) {
        m_files.Clear();
    }
    // sanity
    if (!m_files.IsEmpty()) {
        m_files.Clear();
    }
    std::thread thr(
        [=, this](const wxString& rootFolder) {
            clFilesScanner fs;
            std::vector<wxString> files;
            wxStringSet_t excludeFolders = {".git/", ".svn/", ".codelite/"};

            wxString excludePaths = GetExcludeFolders();
            wxArrayString paths = StringUtils::BuildArgv(excludePaths);
            if (!paths.IsEmpty()) {
                for (wxString& excludePath : paths) {
                    excludePath.Trim().Trim(false);
                    if (excludePath.EndsWith("/") || excludePath.EndsWith("\\")) {
                        excludePath.RemoveLast();
                    }
                    if (excludePath.IsEmpty()) {
                        continue;
                    }

                    wxFileName fnpath(excludePath, "");
                    excludeFolders.insert(fnpath.GetPath());
                }
            }

            fs.Scan(rootFolder, files, GetFilesMask(), "", excludeFolders);
            clFileSystemEvent event(wxEVT_FS_SCAN_COMPLETED);
            wxArrayString arrfiles;
            arrfiles.Alloc(files.size());
            for (const wxString& s : files) {
                wxFileName f(s);
                arrfiles.Add(f.GetFullPath());
            }

            event.SetPaths(arrfiles);
            EventNotifier::Get()->QueueEvent(event.Clone());
        },
        GetDir());
    thr.detach();
}

void clFileSystemWorkspace::OnBuildStarting(clBuildEvent& event)
{
    event.Skip();
    if (IsOpen()) {
        event.Skip(false);
        // before we start the build, save all modified files
        clGetManager()->SaveAll(false);
        DoBuild(event.GetKind());
    }
}

void clFileSystemWorkspace::OnBuildEnded(clBuildEvent& event) { event.Skip(); }

void clFileSystemWorkspace::OnOpenWorkspace(clCommandEvent& event)
{
    event.Skip();
    if (!m_settings.IsOk(event.GetFileName()) && clPHPWorkspaceConverter::IsPHPWorkspace(event.GetFileName())) {
        // Ours, also when the conversion fails: nothing else can open a PHP workspace
        event.Skip(false);
        if (!DoConvertPHPWorkspace(event.GetFileName())) {
            return;
        }
    }

    if (OpenWorkspace(event.GetFileName())) {
        event.Skip(false);
    } else {
        m_filename.Clear();
    }
}

void clFileSystemWorkspace::OnCloseWorkspace(clCommandEvent& event)
{
    event.Skip();
    if (CloseWorkspace()) {
        event.Skip(false);
    }
}

bool clFileSystemWorkspace::DoConvertPHPWorkspace(const wxFileName& file)
{
    wxArrayString warnings;
    wxFileName backup;
    wxString error;
    if (!clPHPWorkspaceConverter::Convert(file, warnings, backup, error)) {
        ::clMessageBox(_("Failed to convert the PHP workspace:\n") + error, "CodeLite", wxOK | wxICON_ERROR);
        return false;
    }

    wxString message;
    message << _("This PHP workspace was converted to a File System Workspace, with XDebug as its debugger.\n")
            << _("The old workspace file was renamed to: ") << backup.GetFullPath();
    if (!warnings.IsEmpty()) {
        message << "\n\n" << wxJoin(warnings, '\n');
    }
    ::clMessageBox(message, "CodeLite", wxOK | (warnings.IsEmpty() ? wxICON_INFORMATION : wxICON_WARNING));
    return true;
}

bool clFileSystemWorkspace::Load(const wxFileName& file)
{
    if (m_isLoaded) {
        return true;
    }
    m_filename = file;
    bool loadOk = m_settings.Load(m_filename);
    if (loadOk && m_settings.GetName().empty()) {
        m_settings.SetName(m_filename.GetName());
    }
    return loadOk;
}

void clFileSystemWorkspace::Save(bool parse)
{
    if (!m_filename.IsOk()) {
        return;
    }
    m_settings.Save(m_filename);

    // Fire 'saved' event
    clCommandEvent eventFileSave(wxEVT_FILE_SAVED);
    eventFileSave.SetFileName(m_filename.GetFullPath());
    eventFileSave.SetString(m_filename.GetFullPath());
    EventNotifier::Get()->AddPendingEvent(eventFileSave);

    GetView()->SetExcludeFilePatterns(
        GetSettings().GetSelectedConfig() ? GetSettings().GetSelectedConfig()->GetExcludeFilesPattern() : "");
    GetView()->UpdateConfigs(GetSettings().GetConfigs(), GetConfig() ? GetConfig()->GetName() : wxString());
    // trigger a file scan
    if (parse) {
        CacheFiles();
    }
}

void clFileSystemWorkspace::RestoreSession()
{
    if (IsOpen()) {
        clGetManager()->LoadWorkspaceSession(m_filename);
    }
}

void clFileSystemWorkspace::DoOpen()
{
    // Close any opened workspace
    auto frame = EventNotifier::Get()->TopFrame();
    wxCommandEvent eventCloseWsp(wxEVT_COMMAND_MENU_SELECTED, XRCID("close_workspace"));
    eventCloseWsp.SetEventObject(frame);
    frame->GetEventHandler()->ProcessEvent(eventCloseWsp);

    // set the working directory to the workspace view
    ::wxSetWorkingDirectory(GetDir());

    // Create the symbols db file
    wxFileName fnFolder(GetFileName());
    fnFolder.SetExt("db");
    fnFolder.AppendDir(".codelite");
    fnFolder.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);

    // Load the backticks cache file, this needs to be done early as we can
    // since it is used
    if (m_backtickCache) {
        m_backtickCache.reset();
    }

    // load the new cache
    m_backtickCache = std::make_shared<clBacktickCache>(GetDir());

    // Init the view
    GetView()->Clear();

    // Update the view exclude patterns
    auto selectedConf = GetSettings().GetSelectedConfig();
    if (selectedConf) {
        GetView()->SetExcludeFilePatterns(selectedConf->GetExcludeFilesPattern());
    }

    // And now load the main folder
    GetView()->AddFolder(GetDir());

    // Notify CodeLite that this workspace is opened
    clGetManager()->GetWorkspaceView()->SelectPage(GetWorkspaceType());
    clWorkspaceManager::Get().SetWorkspace(this);

    // Update the build configurations button
    GetView()->UpdateConfigs(GetSettings().GetConfigs(), GetConfig() ? GetConfig()->GetName() : wxString());

    // and finally, request CodeLite to keep this workspace in the recently opened workspace list
    clGetManager()->AddWorkspaceToRecentlyUsedList(m_filename);

    // Cache the source files from the workspace directories
    CacheFiles();

    // mark the workspace as loaded before restoring the session
    m_isLoaded = true;

    // Notify that the a new workspace is loaded
    clWorkspaceEvent event(wxEVT_WORKSPACE_LOADED);
    event.SetString(GetFileName());
    event.SetFileName(GetFileName());
    EventNotifier::Get()->ProcessEvent(event);

    // Load the workspace session (if any)
    RestoreSession();
}

void clFileSystemWorkspace::DoClose()
{
    if (!m_isLoaded) {
        return;
    }

    // Store the session
    clGetManager()->StoreWorkspaceSession(m_filename);

    // avoid any file re-cache, we are closing
    Save(false);
    DoClear();

    // Clear the UI
    GetView()->Clear();

    // Notify CodeLite to close the currently opened workspace
    wxCommandEvent eventClose(wxEVT_MENU, wxID_CLOSE_ALL);
    eventClose.SetEventObject(EventNotifier::Get()->TopFrame());
    EventNotifier::Get()->TopFrame()->GetEventHandler()->ProcessEvent(eventClose);

    // Notify workspace closed event
    clWorkspaceEvent event_closed(wxEVT_WORKSPACE_CLOSED);
    EventNotifier::Get()->ProcessEvent(event_closed);

    // Free the database
    TagsManagerST::Get()->CloseDatabase();

    m_isLoaded = false;
    m_showWelcomePage = true;

    if (m_backtickCache) {
        m_backtickCache->Save();
        m_backtickCache.reset();
    }

    m_nextBuildCommand.clear();
    wxDELETE(m_buildProcess);
    GetView()->UpdateConfigs({}, wxString());
}

void clFileSystemWorkspace::DoClear()
{
    m_filename.Clear();
    m_settings.Clear();
    m_indentWidth = std::nullopt;
}

void clFileSystemWorkspace::OnAllEditorsClosed(wxCommandEvent& event)
{
    event.Skip();
    if (m_showWelcomePage) {
        m_showWelcomePage = false;
        // Show the 'Welcome Page'
        wxFrame* frame = EventNotifier::Get()->TopFrame();
        wxCommandEvent eventShowWelcomePage(wxEVT_MENU, XRCID("view_welcome_page"));
        eventShowWelcomePage.SetEventObject(frame);
        frame->GetEventHandler()->AddPendingEvent(eventShowWelcomePage);
    }
}

clFileSystemWorkspace& clFileSystemWorkspace::Get()
{
    static clFileSystemWorkspace wsp(false);
    return wsp;
}

void clFileSystemWorkspace::New(const wxString& folder, const wxString& name) { DoCreate(folder, name, true); }

void clFileSystemWorkspace::OnScanCompleted(clFileSystemEvent& event)
{
    clDEBUG() << "FSW: CacheFiles completed. Found" << event.GetPaths().size() << "files";
    m_files.Clear();
    m_files.Alloc(event.GetPaths().size());
    for (const wxString& filename : event.GetPaths()) {
        m_files.Add(filename);
    }
    clGetManager()->SetStatusMessage(_("File system scan completed"));

    clDEBUG() << "Sending wxEVT_WORKSPACE_FILES_SCANNED event..." << endl;
    clWorkspaceEvent event_scan{wxEVT_WORKSPACE_FILES_SCANNED};
    EventNotifier::Get()->ProcessEvent(event_scan);
}

void clFileSystemWorkspace::Close() { DoClose(); }

wxString clFileSystemWorkspace::GetTargetCommand(const wxString& target) const
{
    if (!GetConfig()) {
        return wxEmptyString;
    }
    const auto& M = m_settings.GetSelectedConfig()->GetBuildTargets();
    if (M.count(target)) {
        wxString cmd = M.find(target)->second;
        return cmd;
    }
    return wxEmptyString;
}

void clFileSystemWorkspace::OnBuildProcessTerminated(clProcessEvent& event)
{
    if (event.GetProcess() == m_buildProcess) {
        wxDELETE(m_buildProcess);
        DoPrintBuildMessage(event.GetOutput());

        std::vector<wxString> next;
        next.swap(m_nextBuildCommand);
        if (!next.empty() && wxFileName::FileExists(m_prepareFolder + "/" + clXmake::kInstalledFile)) {
            // For the user, both are one build
            m_buildProcess = CreateBuildProcess(next);
            if (m_buildProcess) {
                return;
            }
        }

        clBuildEvent e(wxEVT_BUILD_PROCESS_ENDED);
        EventNotifier::Get()->AddPendingEvent(e);

        // Notify about build process ended to plugins
        clBuildEvent eventStopped(wxEVT_BUILD_ENDED);
        EventNotifier::Get()->AddPendingEvent(eventStopped);

        // remove any temporary scripts generated by our helper
        m_shell_helper.Cleanup();
    }
}

void clFileSystemWorkspace::OnBuildProcessOutput(clProcessEvent& event)
{
    if (event.GetProcess() == m_buildProcess) {
        // The converted text: a conversion with the locale of the system can lose the whole text
        DoPrintBuildMessage(event.GetOutput());
    }
}

void clFileSystemWorkspace::DoPrintBuildMessage(const wxString& message)
{
    clBuildEvent e(wxEVT_BUILD_PROCESS_ADDLINE);
    e.SetString(message);
    EventNotifier::Get()->ProcessEvent(e);
}

void clFileSystemWorkspace::OnSaveSession(clCommandEvent& event)
{
    event.Skip();
    if (IsOpen()) {
        event.Skip(false);
        clGetManager()->StoreWorkspaceSession(m_filename);
    }
}

void clFileSystemWorkspace::Initialise()
{
    if (m_initialized) {
        return;
    }
    m_view = new clFileSystemWorkspaceView(clGetManager()->GetWorkspaceView()->GetBook(), GetWorkspaceType());
    clGetManager()->GetWorkspaceView()->AddPage(m_view, GetWorkspaceType());
    auto accel_manager = clKeyboardManager::Get();

    // register global accelerators entries
    accel_manager->AddAccelerator(_("File System Workspace"), {{"fsw_refresh_current_folder", _("Refresh")}});
}

void clFileSystemWorkspace::OnExecute(clExecuteEvent& event)
{
    CHECK_EVENT(event);
    CHECK_ACTIVE_CONFIG();

    if (!clProcessLock::CanStart(clProcessLock::Purpose::kRun)) {
        return;
    }

    // Run again: close the window of the program started before (it may only wait for "Press any key"), like a new
    // "Run" terminal tab replaces the old one on Linux
    if (m_execPID != wxNOT_FOUND) {
        ::clKill(m_execPID, wxSIGTERM, true);
        m_execPID = wxNOT_FOUND;
    }

    wxString exe, args, wd;
    GetExecutable(exe, args, wd);
    clEnvList_t envList = GetEnvList();
#ifndef __WXMSW__
    // Run it in a tab of the "Terminal" pane, like the programs of a C++ workspace. An external terminal is not always
    // installed, and nobody sees that it did not start
    const clEnvironment env{&envList};
    wxString why;
    if (!CheckProgram(exe, wd, why)) {
        ::clMessageBox(why, "CodeLite", wxICON_WARNING | wxCENTER);
        return;
    }
    if (exe.find('/') == wxString::npos && wxFileName::IsFileExecutable(wxFileName(wd, exe).GetFullPath()) &&
        !ThePlatform->Which(exe)) {
        exe.Prepend("./");
    }
    wxString command =
        wxString::FromUTF8(ShellText::BuildRunCommand({}, {exe.ToStdString(wxConvUTF8)}, args.ToStdString(wxConvUTF8)));
    if (!clProcessLock::ApplyToShellCommand(command, wd, why)) {
        ::clMessageBox(why, "CodeLite", wxICON_WARNING | wxCENTER);
        return;
    }

    auto* terminals = clGetManager()->GetTerminalManager();
    CHECK_PTR_RET(terminals);
    // A new shell every time: the previous program could still wait for input
    terminals->CloseTerminal(m_runTerminal.get());
    m_runTerminal = terminals->AddTerminal(
        terminals->GetDefaultShell(), wd, std::nullopt, _("Run: ") + wxFileName(exe).GetFullName());
    if (!m_runTerminal) {
        ::clMessageBox(_("Failed to start Terminal!"), "CodeLite", wxICON_WARNING | wxCENTER);
        return;
    }
    m_runTerminal->GetCtrl()->SendCommand(command);
    m_runTerminal->GetCtrl()->CallAfter(&wxWindow::SetFocus);
#else
    {
        const clEnvironment env{&envList};
        wxString why;
        if (!CheckProgram(exe, wd, why)) {
            ::clMessageBox(why, "CodeLite", wxICON_WARNING | wxCENTER);
            return;
        }
        wxString command = StringUtils::WrapWithDoubleQuotes(exe) + " " + args;
        const wxString before = command;
        if (!clProcessLock::ApplyToShellCommand(command, wd, why)) {
            ::clMessageBox(why, "CodeLite", wxICON_WARNING | wxCENTER);
            return;
        }
        if (command != before) {
            exe = command.BeforeFirst(' ', &args);
        }
    }
    clConsoleBase::Ptr_t console = clConsoleBase::GetTerminal();
    console->SetAutoTerminate(true);
    console->SetCommand(exe, args);
    console->SetWorkingDirectory(wd);
    console->SetWaitWhenDone(true);
    // The end of an older program must not clear m_execPID of this one
    m_execUid = wxString::Format("%d", ++m_execCounter);
    console->SetSink(this, m_execUid);
    console->SetEnvironment(envList);
    console->SetTerminalNeeded(true);

    if (!console->Start()) {
        ::clMessageBox(_("Failed to start Terminal!"), "CodeLite", wxICON_WARNING | wxCENTER);
        return;
    }
    m_execPID = console->GetPid();

    // Notify about program execution
    clExecuteEvent startEvent(wxEVT_PROGRAM_STARTED);
    EventNotifier::Get()->AddPendingEvent(startEvent);
#endif
}

clEnvList_t clFileSystemWorkspace::GetEnvList()
{
    clEnvList_t envList;
    if (!GetConfig()) {
        return envList;
    }
    wxString envstr;
    EnvVarList env = EnvironmentConfig::Instance()->GetSettings();
    EnvMap envMap = env.GetVariables(env.GetActiveSet(), false, "", "");

    // Add the global variables
    envstr += envMap.String();
    envstr += "\n";

    // include special environment variable with the default compiler paths
    const wxString& compiler_name = GetConfig()->GetCompiler();
    if (!compiler_name.empty()) {
        auto cmp = BuildSettingsConfigST::Get()->GetCompiler(compiler_name);
        const wxArrayString paths = cmp ? cmp->GetDefaultIncludePaths() : wxArrayString();
        if (!paths.empty()) {
            wxString env_value;
            for (const auto& path : paths) {
                if (!env_value.empty()) {
                    env_value << ";";
                }
                env_value << path;
            }
            envstr += "CXX_INCLUDE_PATHS=" + env_value + "\n";
        }
    }

    // and finally, include the user environment variables
    envstr += GetConfig()->GetEnvironment();

    // Append the workspace environment
    envstr = MacroManager::Instance()->Expand(envstr, nullptr, wxEmptyString);
    envList = FileUtils::CreateEnvironment(envstr);

    return envList;
}

void clFileSystemWorkspace::OnIsBuildInProgress(clBuildEvent& event)
{
    CHECK_EVENT(event);
    CHECK_ACTIVE_CONFIG();
    event.SetIsRunning(m_buildProcess != nullptr || clXmakeProject::Get().IsPreparingBuild() ||
                       clCargoProject::Get().IsPreparingBuild());
}

void clFileSystemWorkspace::OnIsProgramRunning(clExecuteEvent& event)
{
    CHECK_EVENT(event);
    CHECK_ACTIVE_CONFIG();
#ifdef __WXMSW__
    // Only Stop needs to know: "Run" stays enabled, since it replaces the old program window
    if (event.GetString() != "stop") {
        event.Skip();
        return;
    }
#endif
    event.SetAnswer(m_execPID != wxNOT_FOUND);
}

void clFileSystemWorkspace::OnStopExecute(clExecuteEvent& event)
{
    CHECK_EVENT(event);
    if (m_execPID != wxNOT_FOUND) {
        ::clKill(m_execPID, wxSIGTERM, true);
        m_execPID = wxNOT_FOUND;
    }
}

void clFileSystemWorkspace::OnStopBuild(clBuildEvent& event)
{
    CHECK_EVENT(event);
    clXmakeProject::Get().StopPreparing();
    clCargoProject::Get().StopPreparing();
    m_nextBuildCommand.clear();
    if (m_buildProcess) {
        m_buildProcess->Terminate();
    }
}

void clFileSystemWorkspace::OnQuickDebugDlgShowing(clDebugEvent& event)
{
    CHECK_EVENT(event);
    CHECK_ACTIVE_CONFIG();

    wxString args = MacroManager::Instance()->Expand(GetConfig()->GetArgs(), nullptr, "", "");
    wxString exec = MacroManager::Instance()->Expand(GetConfig()->GetExecutable(), nullptr, "", "");
    event.SetArguments(args);
    event.SetExecutableName(exec);
}

void clFileSystemWorkspace::OnQuickDebugDlgDismissed(clDebugEvent& event)
{
    CHECK_EVENT(event);
    CHECK_ACTIVE_CONFIG();
}

clFileSystemWorkspaceConfig::Ptr_t clFileSystemWorkspace::GetConfig() const
{
    return GetSettings().GetSelectedConfig();
}

void clFileSystemWorkspace::OnMenuCustomTarget(wxCommandEvent& event)
{
    if (m_buildTargetMenuIdToName.count(event.GetId()) == 0) {
        return;
    }
    const wxString& target = m_buildTargetMenuIdToName.find(event.GetId())->second;
    if (GetConfig()->GetBuildTargets().count(target) == 0) {
        return;
    }
    DoBuild(target);
    m_buildTargetMenuIdToName.clear();
}

void clFileSystemWorkspace::OnCustomTargetMenu(clContextMenuEvent& event)
{
    CHECK_EVENT(event);
    CHECK_ACTIVE_CONFIG();
    wxMenu* menu = event.GetMenu();
    wxArrayString arrTargets;
    const auto& targets = GetConfig()->GetBuildTargets();
    // Copy the targets to std::map to get a sorted results
    std::map<wxString, wxString> M;
    M.insert(targets.begin(), targets.end());
    m_buildTargetMenuIdToName.clear();

    for (const auto& vt : M) {
        const wxString& name = vt.first;
        int menuId = wxXmlResource::GetXRCID(vt.first);
        menu->Append(menuId, name, name, wxITEM_NORMAL);
        menu->Bind(wxEVT_MENU, &clFileSystemWorkspace::OnMenuCustomTarget, this, menuId);
        m_buildTargetMenuIdToName.insert({menuId, name});
    }
}

void clFileSystemWorkspace::DoBuild(const wxString& target)
{
    if (!GetConfig()) {
        ::clMessageBox(_("You should have at least one workspace configuration.\n0 found\nOpen the project "
                         "settings and add one"),
                       "CodeLite",
                       wxICON_WARNING | wxCENTER);
        return;
    }

    wxString cmd = GetTargetCommand(target);
    const bool is_xmake = (target == "build" || target == "clean") && clXmakeProject::Get().HasBuildCommand();
    const bool is_cargo = clCargoProject::IsCommand(target) && clCargoProject::Get().HasBuildCommand();
    if (cmd.IsEmpty() && (is_xmake || is_cargo)) {
        if (m_buildProcess || !clProcessLock::CanStart(clProcessLock::Purpose::kBuild)) {
            clBuildEvent not_started(wxEVT_BUILD_NOT_STARTED);
            EventNotifier::Get()->AddPendingEvent(not_started);
            return;
        }
        if (is_xmake) {
            clXmakeProject::Get().Build(target);
        } else {
            clCargoProject::Get().Build(target);
        }
        return;
    }
    if (cmd.IsEmpty()) {
        ::clMessageBox(_("Don't know how to run '") + target + "'", "CodeLite", wxICON_WARNING | wxCENTER);
        return;
    }

    if (m_buildProcess || !clProcessLock::CanStart(clProcessLock::Purpose::kBuild)) {
        return;
    }

    m_shell_helper.Cleanup(); // clear any scripts generated earlier
    size_t flags = IProcessCreateDefault | IProcessCreateWithHiddenConsole | IProcessRawOutput | IProcessBuildInLock;
    // Check that the remote development is enabled AND remote build
    if (GetConfig()->IsRemoteTargetEnabled() && GetConfig()->IsRemoteBuild()) {
        flags |= IProcessCreateSSH;
    } else {
        flags |= IProcessWrapInShell;
    }

    // Replace all workspace macros from the command
    cmd = MacroManager::Instance()->Expand(cmd, nullptr, wxEmptyString);

    // Build the environment to use
    clEnvList_t envList = GetEnvList();

    // pass TERM to get colours from the build process
    envList.push_back({"TERM", "xterm-256color"});

    // Start the process with the environment
    wxString ssh_account;
    wxString wd = GetDir();

    // make changes if SSH is enabled here
    if (flags & IProcessCreateSSH) {
        ssh_account = GetConfig()->GetRemoteAccount();
        wd = GetConfig()->GetRemoteFolder();
    }

    // See if the command requires modifications
    if (!(flags & IProcessCreateSSH) && m_shell_helper.ProcessCommand(cmd)) {
        cmd = m_shell_helper.GetCommand();
        flags |= m_shell_helper.GetProcessCreateFlags();
    }

    m_buildProcess = ::CreateAsyncProcess(this, cmd, flags, wd, &envList, ssh_account);
    ReportBuildStarted();
}

IProcess* clFileSystemWorkspace::CreateBuildProcess(const std::vector<wxString>& command)
{
    clEnvList_t envList = GetEnvList();
    envList.push_back({"TERM", "xterm-256color"});
    return ::CreateAsyncProcess(
        this,
        command,
        IProcessCreateDefault | IProcessCreateWithHiddenConsole | IProcessRawOutput | IProcessBuildInLock,
        GetDir(),
        &envList);
}

bool clFileSystemWorkspace::StartBuild(const std::vector<wxString>& command,
                                       const std::vector<wxString>& prepare,
                                       const wxString& prepare_folder)
{
    if (m_buildProcess || !GetConfig()) {
        return false;
    }
    m_nextBuildCommand.clear();
#ifdef __WXMSW__
    // Windows can not replace a program that runs: stop it, and its window, before the build
    if (m_execPID != wxNOT_FOUND) {
        ::clKill(m_execPID, wxSIGKILL, true);
        m_execPID = wxNOT_FOUND;
    }
#endif
    if (prepare.empty()) {
        m_buildProcess = CreateBuildProcess(command);
    } else {
        // Not in the lock of the AI. So nothing of the project is used here, also not its folder or its environment
        m_nextBuildCommand = command;
        m_prepareFolder = prepare_folder;
        m_buildProcess = ::CreateAsyncProcess(
            this, prepare, IProcessCreateDefault | IProcessCreateWithHiddenConsole | IProcessRawOutput, prepare_folder);
    }
    ReportBuildStarted();
    return m_buildProcess != nullptr;
}

void clFileSystemWorkspace::ReportBuildStarted()
{
    if (!m_buildProcess) {
        clBuildEvent e(wxEVT_BUILD_PROCESS_ENDED);
        EventNotifier::Get()->AddPendingEvent(e);

    } else {

        // notify about starting build process.
        // we pass the selected compiler in the event
        clBuildEvent e(wxEVT_BUILD_PROCESS_STARTED);
        e.SetToolchain(GetConfig()->GetCompiler());
        EventNotifier::Get()->AddPendingEvent(e);

        // Notify about build process started
        clBuildEvent eventStart(wxEVT_BUILD_STARTED);
        eventStart.SetConfigurationName(GetConfig()->GetName());
        eventStart.SetProjectName(wxEmptyString);
        EventNotifier::Get()->AddPendingEvent(eventStart);
    }
}

void clFileSystemWorkspace::OnNewWorkspace(clCommandEvent& event)
{
    event.Skip();
    if (event.GetString() == GetWorkspaceType()) {
        event.Skip(false);
        // Prompt the user for folder and name
        NewFileSystemWorkspaceDialog dlg(EventNotifier::Get()->TopFrame());
        if (dlg.ShowModal() == wxID_OK) {
            DoCreate(dlg.GetWorkspacePath(), dlg.GetWorkspaceName(), false);
        }
    }
}

void clFileSystemWorkspace::DoCreate(const wxString& path, const wxString& name, bool loadIfExists)
{
    wxFileName fn(path, wxEmptyString);
    if (fn.GetDirCount() == 0) {
        ::clMessageBox(_("Unable to create a workspace on the root folder"), "CodeLite", wxICON_ERROR | wxCENTER);
        return;
    }

    wxString default_name = fn.GetDirs().back();
    fn = wxFileName(path, name.empty() ? default_name : name, wxPATH_NATIVE);
    fn.SetExt("workspace");

    if (loadIfExists) {
        // Check to see if any workspace already exists in this folder
        clFilesScanner fs;
        clFilesScanner::EntryData::Vec_t results;
        fs.ScanNoRecurse(path, results, "*.workspace");
        for (const auto& f : results) {
            if (clFileSystemWorkspaceSettings::IsOk(f.fullpath)) {
                fn = f.fullpath;
                break;
            }
        }
    }

    // If a workspace is opened and it is the same one as this, do nothing
    if (m_isLoaded && (GetFileName() == fn.GetFullPath())) {
        return;
    }

    // Call close here, it does nothing if a workspace is not opened
    DoClose();
    DoClear();

    SetName(fn.GetName());

    // Creates an empty workspace file
    m_filename = fn;
    if (!fn.FileExists()) {
        Save(false);

        // Check if we detect a:
        // CMakeLists.txt file, if we do, prompt the user to add some custom commands
        CheckForCMakeLists();

        if ((clXmake::IsProject(GetDir()) || clCargo::IsProject(GetDir())) && !GetSettings().GetConfig("Release")) {
            // Xmake and Cargo have these two ways to build. The list above the files chooses one
            GetSettings().AddConfig("Release", "Debug");
            Save(false);
        }

        // let the plugins know that we just created a new workspace file and we
        // are about to load it
        clFileSystemEvent createEvent(wxEVT_FS_NEW_WORKSPACE_FILE_CREATED);
        createEvent.SetPath(m_filename.GetFullPath());
        EventNotifier::Get()->ProcessEvent(createEvent);
    }

    // and load it
    if (Load(m_filename)) {
        // Now load it
        DoOpen();
    } else {
        m_filename.Clear();
    }
}

std::optional<wxString> clFileSystemWorkspace::GetRemoteSyncPath(const wxString& localPath) const
{
    if (!IsOpen() || !GetSettings().GetSelectedConfig()) {
        return std::nullopt;
    }

    if (!GetConfig()->IsRemoteTargetEnabled() || !GetConfig()->IsSyncOnSave()) {
        return std::nullopt;
    }

    // Files outside of our root folder are not synced
    wxString filePath = wxFileName(localPath).GetPath();
    if (!filePath.StartsWith(GetDir())) {
        return std::nullopt;
    }

    // Make the local file path relative to the workspace location
    wxFileName fnLocalFile(localPath);
    fnLocalFile.MakeRelativeTo(GetDir());

    wxString remoteFilePath = fnLocalFile.GetFullPath(wxPATH_UNIX);
    remoteFilePath.Prepend(GetConfig()->GetRemoteFolder() + "/");
    return wxFileName(remoteFilePath).GetFullPath(wxPATH_UNIX);
}

void clFileSystemWorkspace::DoUploadFile(const wxString& localPath)
{
    auto remotePath = GetRemoteSyncPath(localPath);
    if (!remotePath) {
        return;
    }

    clSFTPEvent eventSave(wxEVT_SFTP_SAVE_FILE);
    eventSave.SetAccount(GetConfig()->GetRemoteAccount());
    eventSave.SetLocalFile(localPath);
    eventSave.SetRemoteFile(*remotePath);
    EventNotifier::Get()->AddPendingEvent(eventSave);
}

void clFileSystemWorkspace::OnFileSaved(clCommandEvent& event)
{
    event.Skip();

    // If the file was opened by the sftp plugin, don't attempt to save it remotely
    // it will be done by the sftp plugin
    const wxString& filename = event.GetFileName();
    IEditor* editor = clGetManager()->FindEditor(filename);
    if (editor && editor->IsRemoteFile()) {
        return;
    }
    DoUploadFile(filename);
}

void clFileSystemWorkspace::OnPathMoved(clFileSystemEvent& event)
{
    event.Skip();
    if (!IsOpen()) {
        return;
    }
    const auto new_path = GetMovedPath(m_filename.GetFullPath(), event.GetPath(), event.GetNewpath());
    if (!new_path) {
        return;
    }

    // The folder of the workspace, or one above it, has a new name
    m_filename = *new_path;
    ::wxSetWorkingDirectory(GetDir());
    m_backtickCache = std::make_shared<clBacktickCache>(GetDir());
    clGetManager()->AddWorkspaceToRecentlyUsedList(m_filename);
    // The sender still uses the tree
    CallAfter([this]() {
        if (!IsOpen()) {
            return;
        }
        GetView()->Clear();
        GetView()->AddFolder(GetDir());
        CacheFiles(true);
    });
}

void clFileSystemWorkspace::OnFileRenamed(clFileSystemEvent& event)
{
    // This event is sent before the rename. Always skip it: a handler that does not skip
    // tells the sender that it did the rename itself
    event.Skip();
    if (event.IsRemoteFile()) {
        return;
    }

    auto oldRemotePath = GetRemoteSyncPath(event.GetPath());
    auto newRemotePath = GetRemoteSyncPath(event.GetNewpath());
    if (!oldRemotePath || !newRemotePath) {
        return;
    }

    clSFTPEvent eventRename(wxEVT_SFTP_RENAME_FILE);
    eventRename.SetAccount(GetConfig()->GetRemoteAccount());
    eventRename.SetRemoteFile(*oldRemotePath);
    eventRename.SetNewRemoteFile(*newRemotePath);
    EventNotifier::Get()->AddPendingEvent(eventRename);
}

void clFileSystemWorkspace::OnFileDeleted(clFileSystemEvent& event)
{
    event.Skip();
    if (event.IsRemoteFile()) {
        return;
    }

    for (const wxString& path : event.GetPaths()) {
        auto remotePath = GetRemoteSyncPath(path);
        if (!remotePath) {
            continue;
        }

        clSFTPEvent eventDelete(wxEVT_SFTP_DELETE_FILE);
        eventDelete.SetAccount(GetConfig()->GetRemoteAccount());
        eventDelete.SetRemoteFile(*remotePath);
        EventNotifier::Get()->AddPendingEvent(eventDelete);
    }
}

void clFileSystemWorkspace::OnReplaceInFiles(clFileSystemEvent& event)
{
    event.Skip();
    for (const wxString& filename : event.GetStrings()) {
        DoUploadFile(filename);
    }
}

void clFileSystemWorkspace::OnSourceControlPulled(clSourceControlEvent& event)
{
    event.Skip();
    clDEBUG() << "Source control '" << event.GetSourceControlName() << "' pulled.";
    clDEBUG() << "Refreshing tree + re-parsing";
    GetView()->RefreshTree();

    // Re-Cache the files and trigger a workspace parse
    CacheFiles(true);
}

void clFileSystemWorkspace::FileSystemUpdated() { CacheFiles(true); }

void clFileSystemWorkspace::OnDebug(clDebugEvent& event)
{
    if (!IsOpen() || (event.GetDebuggerName() != "GNU gdb debugger")) {
        event.Skip();
        return;
    }

    // This is ours to handle. Stop processing it here
    event.Skip(false);

    DebuggerMgr::Get().SetActiveDebugger(GetConfig()->GetDebugger());
    IDebugger* dbgr = DebuggerMgr::Get().GetActiveDebugger();
    if (!dbgr) {
        return;
    }
    // if already running, skip this
    // the default behaviour is to "continue"
    if (dbgr->IsRunning()) {
        event.Skip();
        return;
    }

    // Update the debugger information
    DebuggerInformation dinfo = dbgr->GetDebuggerInformation();
    dinfo.breakAtWinMain = false;
    dinfo.consoleCommand = EditorConfigST::Get()->GetOptions()->GetProgramConsoleCommand();
    dbgr->SetDebuggerInformation(dinfo);

    // Setup remote debugging
    if (GetConfig()->GetDebuggerRemoteEnabled()) {
        dbgr->SetIsRemoteDebugging(GetConfig()->GetDebuggerRemoteEnabled());
        dbgr->SetIsRemoteExtended(GetConfig()->GetDebuggerRemoteExtended());
        dbgr->SetPostRemoteConnectCommands(GetConfig()->GetDebuggerRemoteCommands());
    }

    // Setup the debug session
    wxString exe, args, wd;
    GetExecutable(exe, args, wd);

    if (!GetConfig()->GetDebuggerRemoteEnabled()) {
        clEnvList_t envList = GetEnvList();
        const clEnvironment env{&envList};
        wxString why;
        if (!CheckProgram(exe, wd, why)) {
            ::clMessageBox(why, "CodeLite", wxICON_WARNING | wxCENTER);
            return;
        }
    }

    const wxString& user_debugger = GetConfig()->GetDebuggerPath();

    // Start the debugger
    DebugSessionInfo session_info;
    session_info.exeName = StringUtils::WrapWithDoubleQuotes(exe);
    session_info.cwd = wd;
    session_info.init_file_content = GetConfig()->GetDebuggerCommands();
    if (clCargoProject::Get().IsOpen()) {
        session_info.init_file_content.Prepend(clCargo::GetGdbCommands());
        session_info.main_function = clCargo::GetMainFunction(exe);
    }
    session_info.bpList = clGetManager()->GetBreakpoints();

    // Start terminal (doesn't do anything under MSW)
    m_debuggerTerminal.Clear();
    m_debuggerTerminal.Launch(dbgr->GetName());
    session_info.ttyName = m_debuggerTerminal.GetTty();
    session_info.enablePrettyPrinting = dinfo.enableGDBPrettyPrinting;

    // Fire "starting" event
    clDebugEvent eventStarting(wxEVT_DEBUG_STARTING);
    eventStarting.SetDebuggerName(GetConfig()->GetDebugger());
    eventStarting.SetClientData(&session_info);
    if (EventNotifier::Get()->ProcessEvent(eventStarting)) {
        return;
    }

    // Check if any plugins provided us with new breakpoints
    if (!eventStarting.GetBreakpoints().empty()) {
        session_info.bpList.swap(eventStarting.GetBreakpoints());
    }

    // Set the gdb executable
    if (!user_debugger.empty()) {
        session_info.debuggerPath = user_debugger;
    } else {
        CompilerPtr cmp = GetCompiler();
        if (cmp && !cmp->GetTool("Debugger").empty()) {
            session_info.debuggerPath = cmp->GetTool("Debugger");
        }
    }

    // convert the envlist into map
    auto envlist = FileUtils::CreateEnvironment(GetConfig()->GetEnvironment());
    //    wxStringMap_t envmap;
    //    envmap.reserve(envlist.size());
    //    envmap.insert(envlist.begin(), envlist.end());
    if (!dbgr->Start(session_info, &envlist)) {
        m_debuggerTerminal.Clear();
        ::clMessageBox(
            _("The debugger could not start. Is gdb installed?") + " " + clSystemPackages::GetInstallHint({"gdb"}),
            "CodeLite",
            wxICON_WARNING | wxCENTER);
        return;
    }

    // Notify that debug session started
    // this will ensure that the debug layout is loaded
    clDebugEvent eventStarted(wxEVT_DEBUG_STARTED);
    eventStarted.SetClientData(&session_info);
    EventNotifier::Get()->ProcessEvent(eventStarted);

    if (dbgr->GetIsRemoteDebugging()) {
        // debugging remote target
        wxString host = GetConfig()->GetDebuggerRemoteHost();
        wxString port = GetConfig()->GetDebuggerRemotePort();

        // Trim whitespaces
        host = host.Trim(false).Trim();
        port = port.Trim(false).Trim();

        // Add port
        if (!port.IsEmpty()) {
            host << wxT(":") << port;
        }

        // Now run the debuggee (remote)
        dbgr->Run(args, host);

    } else {
        // Now run the debuggee (local)
        dbgr->Run(args, "");
    }
}

bool clFileSystemWorkspace::HasExecutable() const
{
    const auto config = GetConfig();
    return config && (!config->GetExecutable().empty() || clXmakeProject::Get().HasProgram() ||
                      clCargoProject::Get().HasProgram());
}

bool clFileSystemWorkspace::HasBuildCommand() const
{
    const auto config = GetConfig();
    if (!config) {
        return false;
    }
    const auto& targets = config->GetBuildTargets();
    const auto iter = targets.find("build");
    return (iter != targets.end() && !iter->second.empty()) || clXmakeProject::Get().HasBuildCommand() ||
           clCargoProject::Get().HasBuildCommand();
}

void clFileSystemWorkspace::GetExecutable(wxString& exe, wxString& args, wxString& wd)
{
    exe = GetConfig()->GetExecutable();
    args = GetConfig()->GetArgs();
    wd = GetConfig()->GetWorkingDirectory().IsEmpty() ? GetDir() : GetConfig()->GetWorkingDirectory();

    // build the arguments
    args.Replace("\r", wxEmptyString);
    args.Replace("\n", " ");
    auto args_arr = StringUtils::BuildArgv(args);

    args.clear();
    for (auto& arg : args_arr) {
        if (!args.empty()) {
            args << " ";
        }
        arg.Trim().Trim(false);
        // wrap with quotes if required
        StringUtils::WrapWithQuotes(arg);
        args << arg;
    }

    exe = MacroManager::Instance()->Expand(exe, nullptr, wxEmptyString);
    // The quotes are not needed around a path with a space, but people type them
    exe = StringUtils::StripDoubleQuotes(exe.Trim().Trim(false));
    if (clXmakeProject::Get().HasProgram()) {
        exe = clXmakeProject::Get().GetProgram();
    } else if (clCargoProject::Get().HasProgram()) {
        exe = clCargoProject::Get().GetProgram();
        args = clCargoProject::Get().GetProgramArguments().value_or(args);
    }
    args = MacroManager::Instance()->Expand(args, nullptr, wxEmptyString);
    wd = MacroManager::Instance()->Expand(wd, nullptr, wxEmptyString);
}

CompilerPtr clFileSystemWorkspace::GetCompiler()
{
    return BuildSettingsConfigST::Get()->GetCompiler(GetConfig()->GetCompiler());
}

void clFileSystemWorkspace::OnExecProcessTerminated(clProcessEvent& event)
{
    event.Skip();
    if (event.GetString() != m_execUid) {
        return;
    }
    m_execPID = wxNOT_FOUND;

    // Notify about program stopped execution
    clExecuteEvent startEvent(wxEVT_PROGRAM_TERMINATED);
    EventNotifier::Get()->AddPendingEvent(startEvent);
}

void clFileSystemWorkspace::OnFileSystemUpdated(clFileSystemEvent& event)
{
    event.Skip();
    if (IsOpen()) {
        const wxArrayString& paths = event.GetPaths();
        if (paths.empty()) {
            return;
        }

        for (const wxString& path : paths) {
            m_files.Add(path);
        }
    }
}

wxString clFileSystemWorkspace::GetCompileFlags()
{
    const wxFileName& filename = clFileSystemWorkspace::Get().GetFileName();
    auto backticks_cache = clFileSystemWorkspace::Get().GetBackticksCache();

    auto selectedConfig = m_settings.GetSelectedConfig();
    if (!selectedConfig) {
        return wxEmptyString;
    }
    // Create a compile flags from the following info:
    // - Get list of folders from the current workspace
    // - Any command that is displayed in the text box, expand it
    // - Selected compiler paths
    auto compilerOptions = selectedConfig->GetCompilerOptions(backticks_cache);
    auto includes = selectedConfig->ExpandUserCompletionFlags(filename.GetPath(), backticks_cache, true);

    wxString compile_flags_txt;
    // Include the workspace path by default. Each line is one argument, so a path with spaces must not have quotes
    compile_flags_txt << "-I" << filename.GetPath() << "\n";
    for (const auto& s : includes) {
        compile_flags_txt << s << "\n";
    }

    for (const auto& s : compilerOptions) {
        compile_flags_txt << s << "\n";
    }

    // replace any placeholders
    return MacroManager::Instance()->Expand(compile_flags_txt, nullptr, "", "");
}

void clFileSystemWorkspace::UpdateCompileFlagsFile(const wxString& old_flags)
{
    const wxString new_flags = GetCompileFlags();
    // Xmake writes compile_commands.json, and Rust does not need it
    if (new_flags.empty() || new_flags == old_flags || clXmakeProject::Get().HasBuildCommand() ||
        clCargoProject::Get().IsOpen()) {
        return;
    }

    const wxFileName compile_flags{GetDir(), "compile_flags.txt"};
    if (compile_flags.FileExists()) {
        wxString content;
        if (!FileUtils::ReadFileContent(compile_flags, content) || content != old_flags) {
            return;
        }
    } else {
        wxFileName compile_commands{GetDir(), "compile_commands.json"};
        if (compile_commands.FileExists()) {
            return;
        }
        compile_commands.AppendDir("build");
        if (compile_commands.FileExists()) {
            return;
        }
    }

    // The language server manager finds the change
    FileUtils::WriteFileContent(compile_flags, new_flags, wxConvUTF8);
    clGetManager()->SetStatusMessage(_("compile_flags.txt was updated"), 3);
}

void clFileSystemWorkspace::CreateCompileFlagsFile()
{
    wxBusyCursor bc;
    const wxString compile_flags_txt = GetCompileFlags();
    if (!compile_flags_txt.empty()) {
        wxFileName fnCompileFlags(GetFileName());
        fnCompileFlags.SetFullName("compile_flags.txt");
        FileUtils::WriteFileContent(fnCompileFlags, compile_flags_txt, wxConvUTF8);

        // Fire JSON Generated event
        clCommandEvent eventCompileCommandsGenerated(wxEVT_COMPILE_COMMANDS_JSON_GENERATED);
        EventNotifier::Get()->QueueEvent(eventCompileCommandsGenerated.Clone());
        clDEBUG() << "File:" << fnCompileFlags << "generated" << clEndl;

        wxString msg;
        msg << _("Successfully generated file:\n") << fnCompileFlags.GetFullPath();
        ::clMessageBox(msg, "CodeLite");
    }
}

wxString clFileSystemWorkspace::GetExcludeFolders() const
{
    clFileSystemWorkspaceConfig::Ptr_t conf = m_settings.GetSelectedConfig();
    if (conf) {
        // expand the any macros
        return MacroManager::Instance()->Expand(conf->GetExecludePaths(), nullptr, wxEmptyString, wxEmptyString);
    }
    return wxEmptyString;
}

void clFileSystemWorkspace::SetProjectActive(const wxString& project)
{
    // no projects in a file system workspace
    wxUnusedVar(project);
}

bool clFileSystemWorkspace::OpenWorkspace(const wxString& filepath)
{
    // Test that this is our workspace
    if (m_settings.IsOk(filepath) && Load(filepath)) {
        DoOpen();
        return true;
    } else {
        return false;
    }
}

bool clFileSystemWorkspace::CloseWorkspace()
{
    if (!IsOpen()) {
        return false;
    }
    DoClose();
    return true;
}

void clFileSystemWorkspace::OnReloadWorkspace(clCommandEvent& event)
{
    if (!IsOpen()) {
        event.Skip();
        return;
    }

    event.Skip(false);
    wxString current_file = m_filename.GetFullPath();
    if (CloseWorkspace()) {
        OpenWorkspace(current_file);
    }
}

wxString clFileSystemWorkspace::GetDebuggerName() const
{
    if (GetConfig()) {
        return GetConfig()->GetDebugger();
    } else {
        return wxEmptyString;
    }
}

clEnvList_t clFileSystemWorkspace::GetEnvironment() const
{
    clEnvList_t env_list;
    auto config = clFileSystemWorkspace::Get().GetSettings().GetSelectedConfig();
    if (config) {
        const wxString& envstr = config->GetEnvironment();
        env_list = BuildEnvFromString(envstr);
    }
    return env_list;
}

void clFileSystemWorkspace::CheckForCMakeLists()
{
    // Check for the existence of a CMakeLists.txt file
    wxFileName cmakeListsTxt{m_filename.GetPath(), "CMakeLists.txt"};
    if (!cmakeListsTxt.FileExists()) {
        return;
    }

    // Prompt the user for configuring the workspace
    auto answer =
        ::clMessageBox(_("A CMakeLists.txt file was found in the workspace folder, would you like to use it?"),
                       "CodeLite",
                       wxYES_NO | wxYES_DEFAULT | wxCENTER);
    if (answer != wxYES) {
        return;
    }

    auto cmp = BuildSettingsConfigST::Get()->GetDefaultCompiler(COMPILER_FAMILY_CLANG);
    if (!cmp) {
        cmp = BuildSettingsConfigST::Get()->GetDefaultCompiler(COMPILER_FAMILY_GCC);
    }

    // Add 2 configurations: Debug and Release
    auto& settings = GetSettings();
    const std::vector<wxString> configurations = {"Debug", "Release"};

    for (const auto& config_name : configurations) {
        wxString cmake_generator;
        wxString make_command;
        wxString build_dir = "build-" + config_name.Lower();
        wxString cmpiler_name = cmp ? cmp->GetName() : wxString();

#ifdef __WXMSW__
        make_command = "mingw32-make";
        cmake_generator = "\"MinGW Makefiles\"";
#else
        make_command = "make";
        cmake_generator = "\"Unix Makefiles\"";
#endif

        make_command << " -j" << std::thread::hardware_concurrency();

        // the file exists, update the debug configuration
        auto config = settings.GetConfig(config_name);
        if (!config) {
            settings.AddConfig(config_name);
            config = settings.GetConfig(config_name);
        }

        if (!config) {
            continue;
        }

        clDEBUG() << "Configuring workspace config:" << config_name << endl;
        config->SetBuildTargets({{"build", wxString() << "cd " << build_dir << " && " << make_command},
                                 {"clean", wxString() << "cd " << build_dir << " && " << make_command << " clean"},
                                 {"cmake",
                                  wxString() << "mkdir -p " << build_dir << " && cd " << build_dir << " && cmake -G"
                                             << cmake_generator << " .. -DCMAKE_BUILD_TYPE=" << config_name}});
        config->SetCompiler(cmpiler_name);
    }
    settings.Save(m_filename.GetFullPath());
}

int clFileSystemWorkspace::GetIndentWidth()
{
    if (!IsOpen()) {
        return wxNOT_FOUND;
    }

    if (m_indentWidth.has_value()) {
        return *m_indentWidth;
    }

    wxFileName clang_format_config{GetFileName()};
    clang_format_config.SetFullName(".clang-format");
    if (!clang_format_config.FileExists()) {
        return wxNOT_FOUND;
    }

    wxString content;
    if (!FileUtils::ReadFileContent(clang_format_config, content)) {
        return wxNOT_FOUND;
    }

    m_indentWidth = ::GetClangFormatIntProperty(content, "IndentWidth");
    return *m_indentWidth;
}

void clFileSystemWorkspace::OnTerminalLineClicked(clBuildEvent& event)
{
    if (!IsOpen()) {
        event.Skip();
        return;
    }

    int nLine = event.GetLineNumber();
    auto cb = [=](IEditor* editor) {
        editor->GetCtrl()->ClearSelections();
        // compilers report line numbers starting from `1`
        // our editor sees line numbers starting from `0`
        editor->CenterLine(nLine > 0 ? nLine - 1 : 0, wxNOT_FOUND);
        editor->SetActive();
    };
    clGetManager()->OpenFileAndAsyncExecute(event.GetFileName(), std::move(cb));
}

std::optional<IWorkspace::CommandResult> clFileSystemWorkspace::GetCommand(bool for_debug) const
{
    wxUnusedVar(for_debug);
    auto config = m_settings.GetSelectedConfig();
    if (config == nullptr) {
        return std::nullopt;
    }
    const wxString executable = clXmakeProject::Get().HasProgram()   ? clXmakeProject::Get().GetProgram()
                                : clCargoProject::Get().HasProgram() ? clCargoProject::Get().GetProgram()
                                                                     : config->GetExecutable();
    if (executable.empty()) {
        return std::nullopt;
    }

    IWorkspace::CommandResult result;
    result.working_directory = config->GetWorkingDirectory().empty() ? GetDir() : config->GetWorkingDirectory();
    result.Add(executable);

    auto command_args = StringUtils::BuildCommandArrayFromString(config->GetArgs());
    if (!command_args.empty()) {
        result.Add(command_args);
    }
    return result;
}
