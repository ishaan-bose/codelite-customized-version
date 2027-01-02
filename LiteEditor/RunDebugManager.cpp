#include "RunDebugManager.h"

#include "AsyncProcess/processreaderthread.h"
#include "BreakpointsView.hpp"
#include "Debugger/debuggermanager.h"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "JSON.h"
#include "Keyboard/clKeyboardManager.h"
#include "LSP/PythonTools.hpp"
#include "MovedPath.hpp"
#include "Platform/Platform.hpp"
#include "Problems/RunErrors.hpp"
#include "Python/clPython.hpp"
#include "RunDebug/InlineValuesView.hpp"
#include "RunDebug/ShellText.hpp"
#include "Rust/clCargoProject.hpp"
#include "StringUtils.h"
#include "Xmake/clXmakeProject.hpp"
#include "bookmark_manager.h"
#include "breakpointsmgr.h"
#include "build_settings_config.h"
#include "clProcessLock.hpp"
#include "clSystemPackages.hpp"
#include "clWorkspaceManager.h"
#include "cl_editor.h"
#include "cl_standard_paths.h"
#include "codelite_events.h"
#include "debuggerpane.h"
#include "event_notifier.h"
#include "fileutils.h"
#include "frame.h"
#include "globals.h"
#include "macros.h"
#include "manager.h"
#include "procutils.h"
#include "terminal_view.h"
#include "workspace.h"
#include "wxTerminalCtrl/clBuiltinTerminalPane.hpp"

#include <filesystem>
#include <functional>
#include <wx/log.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/xrc/xmlres.h>

using Lang = SourceScan::Language;

wxDEFINE_EVENT(wxEVT_EDITOR_RUN_ICON_CLICKED, clEditorEvent);

namespace
{
#ifdef __WXMSW__
const wxString EXE = ".exe";
#else
const wxString EXE = "";
#endif

const wxString GDB_NAME = "GNU gdb debugger";
const wxString DEBUGPY_NAME = "debugpy";

wxFileName GetConfigurationsFile()
{
    wxFileName fn(clStandardPaths::Get().GetUserDataDir(), "run-configurations.json");
    fn.AppendDir("config");
    return fn;
}

Lang GetLanguage(const wxString& filename)
{
    return SourceScan::GetLanguage(wxFileName(filename).GetFullName().ToStdString(wxConvUTF8));
}

bool IsC(Lang lang) { return lang == Lang::C || lang == Lang::CXX; }

wxString GetDefaultOptions(Lang lang)
{
    switch (lang) {
    case Lang::C:
        return "-g -O0 -Wall";
    case Lang::CXX:
        return "-g -O0 -Wall -std=c++20";
    case Lang::RUST:
        return "-g";
    default:
        return wxEmptyString;
    }
}

/// The compiler command: the default compiler of CodeLite, or the first one that is found in the PATH
wxString GetCompilerCommand(Lang lang, wxString* toolchain)
{
    auto compiler = BuildSettingsConfigST::Get()->GetDefaultCompiler(wxEmptyString);
    if (compiler) {
        *toolchain = compiler->GetName();
        wxString command = compiler->GetTool(lang == Lang::C ? "CC" : "CXX");
        command.Trim().Trim(false);
        if (!command.empty()) {
            return command;
        }
    }
    wxArrayString names;
    if (lang == Lang::C) {
        names.Add("gcc");
        names.Add("clang");
    } else {
        names.Add("g++");
        names.Add("clang++");
    }
    return ThePlatform->AnyWhich(names).value_or(wxString());
}

/// The command that is typed in the terminal of "Run"
wxString
BuildTypedCommand(const ShellText::Environment_t& env, const std::vector<std::string>& program, const std::string& args)
{
#ifdef __WXMSW__
    return wxString::FromUTF8(ShellText::BuildCmdCommand(env, program, args));
#else
    return wxString::FromUTF8(ShellText::BuildRunCommand(env, program, args));
#endif
}

wxString GetPython() { return PythonTools::FindSystemPython(); }

/// The debugger runs with the Python that has debugpy, and this is often not the one of the virtual environment. Return
/// the packages folder of the virtual environment of `filename`, so the debugged program finds them too. Return an
/// empty string if there is none, or if it is for another version of Python
wxString GetPythonPackages(const wxString& filename, const wxString& version)
{
    wxFileName fn(PythonTools::FindInterpreter(wxFileName(filename).GetPath())); // <environment>/bin/python
    if (!fn.IsOk() || fn.GetDirCount() < 2) {
        return wxEmptyString;
    }
    fn.RemoveLastDir();
    const wxString root = fn.GetPath();
#ifdef __WXMSW__
    wxUnusedVar(version);
    const wxString packages = root + "/Lib/site-packages";
#else
    const wxString packages = root + "/lib/python" + version + "/site-packages";
#endif
    return wxFileName::FileExists(root + "/pyvenv.cfg") && wxFileName::DirExists(packages) ? packages : wxString();
}

/// Every source file has its own output folder, so two `main.cpp` files do not replace each other
wxFileName GetExecutable(const wxString& filename)
{
    const std::string path = filename.ToStdString(wxConvUTF8);
    wxFileName fn(clStandardPaths::Get().GetUserDataDir(), wxFileName(filename).GetName() + EXE);
    fn.AppendDir("run");
    fn.AppendDir(wxString::Format("%zx", std::hash<std::string>{}(path)));
    return fn;
}

bool IsDebuggerRunning()
{
    clDebugEvent event(wxEVT_DBG_IS_RUNNING);
    EventNotifier::Get()->ProcessEvent(event);
    IDebugger* dbgr = DebuggerMgr::Get().GetActiveDebugger();
    return (dbgr && dbgr->IsRunning()) || event.IsAnswer();
}

clEditor* GetActiveEditor() { return clMainFrame::Get()->GetMainBook()->GetActiveEditor(); }

std::vector<SourceScan::Test> FindTests(const std::string& text, Lang lang)
{
    return lang == Lang::PYTHON ? SourceScan::FindPythonTests(text) : SourceScan::FindRustTests(text);
}

/// The folder of the Python project of a file, or the folder of the file
wxString GetPythonFolder(const wxString& filename)
{
    const auto& workspace = clFileSystemWorkspace::Get();
    const wxString project = clPython::FindProject(filename, workspace.IsOpen() ? workspace.GetDir() : wxString());
    return project.empty() ? wxFileName(filename).GetPath() : project;
}

bool HasPytest(const wxString& folder) { return clPython::ReadInstalled(folder).contains("pytest"); }

/// Has a test file of the project a test as a plain function? unittest, which comes with Python, does not run these
bool HasTestFunctions(const wxString& folder)
{
    namespace fs = std::filesystem;
    constexpr int kMaxEntries = 2000; // of a very large project, look only at the start
    std::error_code ec;
    int count = 0;
    fs::recursive_directory_iterator it{
        fs::path(folder.ToStdWstring()), fs::directory_options::skip_permission_denied, ec};
    for (; !ec && it != fs::recursive_directory_iterator() && count < kMaxEntries; it.increment(ec), ++count) {
        const wxString name = it->path().filename().wstring();
        if (it->is_directory(ec)) {
            if (name.StartsWith(".") || name == "venv" || name == "__pycache__" || name == "node_modules") {
                it.disable_recursion_pending();
            }
            continue;
        }
        wxString base;
        if (!name.EndsWith(".py", &base) || (!base.StartsWith("test") && !base.EndsWith("_test"))) {
            continue;
        }
        wxString text;
        if (FileUtils::ReadFileContent(wxFileName(it->path().wstring()), text, wxConvUTF8)) {
            for (const auto& test : SourceScan::FindPythonTests(text.ToStdString(wxConvUTF8))) {
                if (test.name.find("::") == std::string::npos) {
                    return true;
                }
            }
        }
    }
    return false;
}

void OpenPythonSetup()
{
    wxCommandEvent event(wxEVT_MENU, XRCID("setup_python"));
    clMainFrame::Get()->GetEventHandler()->AddPendingEvent(event);
}

void ShowError(const wxString& message)
{
    ::wxMessageBox(message, "CodeLite", wxICON_WARNING | wxOK | wxCENTRE, clMainFrame::Get());
}

void SetStatusMessage(const wxString& message) { clGetManager()->SetStatusMessage(message, 5); }
} // namespace

RunDebugManager::RunDebugManager()
{
    Load();

    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &RunDebugManager::OnBuildOutput, this);
    m_run_timer.SetOwner(this);
    Bind(wxEVT_TIMER, &RunDebugManager::OnCheckRunOutput, this, m_run_timer.GetId());
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &RunDebugManager::OnBuildTerminated, this);

    auto notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_GET_IS_BUILD_IN_PROGRESS, &RunDebugManager::OnIsBuildInProgress, this);
    notifier->Bind(wxEVT_STOP_BUILD, &RunDebugManager::OnStopBuild, this);
    notifier->Bind(wxEVT_EDITOR_RUN_ICON_CLICKED, &RunDebugManager::OnRunIconClicked, this);
    notifier->Bind(wxEVT_FILE_LOADED, &RunDebugManager::OnFileLoaded, this);
    notifier->Bind(wxEVT_FILE_SAVED, &RunDebugManager::OnFileLoaded, this);
    notifier->Bind(wxEVT_PATH_MOVED, &RunDebugManager::OnPathMoved, this);
    notifier->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &RunDebugManager::OnActiveEditorChanged, this);

    auto frame = clMainFrame::Get();
    frame->Bind(wxEVT_MENU, &RunDebugManager::OnRunConfigurations, this, XRCID("run_configurations"));
    frame->Bind(wxEVT_MENU, &RunDebugManager::OnRunFile, this, XRCID("run_current_file"));
    frame->Bind(wxEVT_MENU, &RunDebugManager::OnDebugFile, this, XRCID("debug_current_file"));
    frame->Bind(wxEVT_MENU, &RunDebugManager::OnRunSafetyChecks, this, XRCID("run_safety_checks"));
    frame->Bind(wxEVT_MENU, &RunDebugManager::OnLogpoint, this, XRCID("insert_logpoint"));
    frame->Bind(wxEVT_MENU, &RunDebugManager::OnHitCount, this, XRCID("set_breakpoint_hit_count"));
    frame->Bind(wxEVT_MENU, &RunDebugManager::OnToggleStepMyCode, this, XRCID("toggle_step_my_code_only"));
    frame->Bind(wxEVT_MENU, &RunDebugManager::OnToggleInlineValues, this, XRCID("toggle_inline_values"));

    frame->GetMessageBar()->Bind(
        wxEVT_BUTTON,
        [this](wxCommandEvent& event) {
            event.Skip(); // this closes the message
            clMainFrame::Get()->OpenProject(m_offered_project);
        },
        XRCID("open_rust_project_of_file"));

    // No default keys: F5, Ctrl-F5 and F7 already work on the current file when there is no
    // workspace, or only a folder
    clKeyboardManager::Get()->AddAccelerator(_("Run"),
                                             {{"run_configurations", _("Run Configurations...")},
                                              {"run_current_file", _("Run Current File")},
                                              {"run_safety_checks", _("Run with Safety Checks")}});
    clKeyboardManager::Get()->AddAccelerator(_("Debug"),
                                             {{"debug_current_file", _("Debug Current File")},
                                              {"insert_logpoint", _("Add or Edit Logpoint...")},
                                              {"set_breakpoint_hit_count", _("Set Breakpoint Hit Count...")},
                                              {"toggle_step_my_code_only", _("Toggle Step Into My Code Only")},
                                              {"toggle_inline_values", _("Toggle Inline Variable Values")}});
}

RunDebugManager::~RunDebugManager()
{
    auto notifier = EventNotifier::Get();
    notifier->Unbind(wxEVT_GET_IS_BUILD_IN_PROGRESS, &RunDebugManager::OnIsBuildInProgress, this);
    notifier->Unbind(wxEVT_STOP_BUILD, &RunDebugManager::OnStopBuild, this);
    notifier->Unbind(wxEVT_EDITOR_RUN_ICON_CLICKED, &RunDebugManager::OnRunIconClicked, this);
    notifier->Unbind(wxEVT_FILE_LOADED, &RunDebugManager::OnFileLoaded, this);
    notifier->Unbind(wxEVT_FILE_SAVED, &RunDebugManager::OnFileLoaded, this);
    notifier->Unbind(wxEVT_PATH_MOVED, &RunDebugManager::OnPathMoved, this);
    notifier->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &RunDebugManager::OnActiveEditorChanged, this);

    auto frame = clMainFrame::Get();
    frame->Unbind(wxEVT_MENU, &RunDebugManager::OnRunConfigurations, this, XRCID("run_configurations"));
    frame->Unbind(wxEVT_MENU, &RunDebugManager::OnRunFile, this, XRCID("run_current_file"));
    frame->Unbind(wxEVT_MENU, &RunDebugManager::OnDebugFile, this, XRCID("debug_current_file"));
    frame->Unbind(wxEVT_MENU, &RunDebugManager::OnRunSafetyChecks, this, XRCID("run_safety_checks"));
    frame->Unbind(wxEVT_MENU, &RunDebugManager::OnLogpoint, this, XRCID("insert_logpoint"));
    frame->Unbind(wxEVT_MENU, &RunDebugManager::OnHitCount, this, XRCID("set_breakpoint_hit_count"));
    frame->Unbind(wxEVT_MENU, &RunDebugManager::OnToggleStepMyCode, this, XRCID("toggle_step_my_code_only"));
    frame->Unbind(wxEVT_MENU, &RunDebugManager::OnToggleInlineValues, this, XRCID("toggle_inline_values"));
    wxDELETE(m_process);
}

// ---------------------------------------------------------------------------
// Configurations
// ---------------------------------------------------------------------------

void RunDebugManager::Load()
{
    const wxFileName fn = GetConfigurationsFile();
    if (!fn.FileExists()) {
        return;
    }
    JSON root(fn);
    if (!root.isOk()) {
        return;
    }

    auto json = root.toElement();
    m_use_current_file = json["use_current_file"].toBool(false);
    for (const auto& item : json["files"].GetAsVector()) {
        RunConfiguration config;
        config.args = item["args"].toString();
        config.working_dir = item["working_dir"].toString();
        config.environment = item["environment"].toString();
        config.compiler_options = item["compiler_options"].toString();
        m_configurations[item["file"].toString()] = config;
    }
}

void RunDebugManager::Save() const
{
    JSON root(JsonType::Object);
    auto json = root.toElement();
    json.addProperty("use_current_file", m_use_current_file);
    auto files = json.AddArray("files");
    for (const auto& [filename, config] : m_configurations) {
        auto item = JSONItem::createObject();
        item.addProperty("file", filename);
        item.addProperty("args", config.args);
        item.addProperty("working_dir", config.working_dir);
        item.addProperty("environment", config.environment);
        item.addProperty("compiler_options", config.compiler_options);
        files.arrayAppend(std::move(item));
    }
    root.save(GetConfigurationsFile());
}

void RunDebugManager::OnPathMoved(clFileSystemEvent& event)
{
    event.Skip();
    bool changed = false;
    std::map<wxString, RunConfiguration> configurations;
    for (const auto& [filename, config] : m_configurations) {
        const auto new_name = GetMovedPath(filename, event.GetPath(), event.GetNewpath());
        const auto new_dir = GetMovedPath(config.working_dir, event.GetPath(), event.GetNewpath());
        changed = changed || new_name || new_dir;
        auto& new_config = configurations[new_name.value_or(filename)];
        new_config = config;
        new_config.working_dir = new_dir.value_or(config.working_dir);
    }
    std::map<wxString, wxWeakRef<TerminalHost>> terminals;
    for (const auto& [filename, terminal] : m_run_terminals) {
        terminals[GetMovedPath(filename, event.GetPath(), event.GetNewpath()).value_or(filename)] = terminal;
    }
    m_run_terminals.swap(terminals);
    if (changed) {
        m_configurations.swap(configurations);
        Save();
    }
}

RunConfiguration RunDebugManager::GetConfiguration(const wxString& filename) const
{
    auto iter = m_configurations.find(filename);
    return iter == m_configurations.end() ? RunConfiguration{} : iter->second;
}

// ---------------------------------------------------------------------------
// Build, run and debug
// ---------------------------------------------------------------------------

bool RunDebugManager::IsCurrentFileMode(Action action) const
{
    clEditor* editor = GetActiveEditor();
    if (editor && !m_use_current_file && clWorkspaceManager::Get().IsWorkspaceOpened()) {
        const auto& folder = clFileSystemWorkspace::Get();
        if (folder.IsOpen()) {
            // A folder that was only opened has nothing to build or run: use the file, as without a folder
            if (action == Action::BUILD ? folder.HasBuildCommand() : folder.HasExecutable()) {
                return false;
            }
        } else {
            // A program that is in no project of the open workspace: a Python file, or a file that has the run icon
            // next to its main function. The user wants to start this file, not the active project
            const bool is_program = editor->MarkerNext(0, 1 << smt_run_main) != wxNOT_FOUND ||
                                    GetLanguage(editor->GetFileName().GetFullName()) == Lang::PYTHON;
            const bool is_other_program =
                clCxxWorkspaceST::Get()->IsOpen() && editor->GetProjectName().empty() && is_program;
            if (action == Action::BUILD || !is_other_program) {
                return false;
            }
        }
    }
    return editor && !editor->IsRemoteFile() && GetLanguage(editor->GetFileName().GetFullName()) != Lang::NONE;
}

void RunDebugManager::OpenPythonMain()
{
    const auto& workspace = clFileSystemWorkspace::Get();
    clEditor* active = GetActiveEditor();
    if (workspace.IsOpen() && !workspace.HasExecutable() &&
        (!active || GetLanguage(active->GetFileName().GetFullName()) == Lang::NONE) &&
        wxFileName::FileExists(workspace.GetDir() + "/" + clPython::kProjectFile) &&
        wxFileName::FileExists(workspace.GetDir() + "/main.py")) {
        clMainFrame::Get()->GetMainBook()->OpenFile(workspace.GetDir() + "/main.py");
    }
}

bool RunDebugManager::Start(Action action)
{
    if (action != Action::BUILD) {
        OpenPythonMain();
    }
    if (!IsCurrentFileMode(action)) {
        return false;
    }
    DoStart(GetActiveEditor(), action);
    return true;
}

wxArrayString RunDebugManager::GetCompileCommand(const Session& session, wxString* toolchain) const
{
    const wxString& options =
        session.config.compiler_options.empty() ? GetDefaultOptions(session.language) : session.config.compiler_options;
    wxArrayString command;
    if (session.language == Lang::RUST) {
        const wxString compiler = clCargo::FindTool("rustc");
        if (compiler.empty()) {
            return command;
        }
        *toolchain = "rustc";
        command.Add(compiler);
        command.Add("--color=always");
        command.Add("--edition=" + clCargo::GetEdition(session.filename));
        // The name of the file is not always a name for the compiler
        command.Add("--crate-name=" + clCargo::GetCrateName(wxFileName(session.executable).GetName()));
        if (!session.test.empty()) {
            command.Add("--test");
        }
    } else {
        const wxString compiler = GetCompilerCommand(session.language, toolchain);
        if (wxFileName::FileExists(compiler)) {
            command.Add(compiler); // a path with a space is one word
        } else {
            command = StringUtils::BuildArgv(compiler);
        }
        if (command.empty()) {
            return command;
        }
    }

    // <compiler> <file> -o <program> <options>. The options come last, so they can contain libraries
    command.Add(session.filename);
    command.Add("-o");
    command.Add(session.executable);
    for (const wxString& option : StringUtils::BuildArgv(options)) {
        command.Add(option);
    }
    if (session.safety_checks) {
        // The program stops with a report at the first wrong use of memory, and at other undefined behaviour
        for (const char* option :
             {"-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-D_GLIBCXX_ASSERTIONS"}) {
            command.Add(option);
        }
    }
    if (IsC(session.language)) {
        command.Add("-lm");
        command.Add("-pthread");
#ifdef __WXMSW__
        // The program then runs without the DLL files of the compiler, also for a friend
        command.Add("-static");
#endif
    }
    return command;
}

bool RunDebugManager::OfferProject(const wxString& filename)
{
    const wxString project = m_use_current_file ? wxString() : clCargo::FindProject(filename);
    if (project.empty()) {
        return false;
    }
    m_offered_project = project;
    clMainFrame::Get()->GetMessageBar()->DisplayMessage(
        wxString::Format(_("This file is a part of the Rust project \"%s\". To build and start it, open the project."),
                         wxFileName(project).GetFullName()),
        wxICON_INFORMATION,
        {{XRCID("open_rust_project_of_file"), _("Open Project")}, {wxID_CLOSE, _("Not Now")}});
    return true;
}

bool RunDebugManager::DoStart(clEditor* editor, Action action, const wxString& test)
{
    if (!editor || editor->IsRemoteFile()) {
        return false;
    }
    if (GetLanguage(editor->GetFileName().GetFullName()) == Lang::NONE) {
        SetStatusMessage(_("Only C, C++, Rust and Python files can be started without a project"));
        return false;
    }
    if (ManagerST::Get()->IsBuildInProgress()) {
        SetStatusMessage(_("A build is already in progress"));
        return false;
    }
    if (action == Action::DEBUG && IsDebuggerRunning()) {
        SetStatusMessage(_("The debugger is already running"));
        return false;
    }
    if (GetLanguage(editor->GetFileName().GetFullName()) == Lang::RUST &&
        OfferProject(editor->GetFileName().GetFullPath())) {
        return false;
    }
    using Purpose = clProcessLock::Purpose;
    if (!clProcessLock::CanStart(action == Action::BUILD   ? Purpose::kBuild
                                 : action == Action::DEBUG ? Purpose::kDebug
                                                           : Purpose::kRun)) {
        return false;
    }
    if (!editor->SaveFile()) {
        return false;
    }

    Session session;
    session.filename = editor->GetFileName().GetFullPath();
    session.language = GetLanguage(session.filename);
    session.action = action;
    session.config = GetConfiguration(session.filename);
    session.test = test;
    session.safety_checks = m_safetyChecks && IsC(session.language);
    if (!test.empty() && session.language == Lang::RUST) {
        session.config.args = test + " --exact --nocapture --test-threads=1";
    }

    if (!session.config.working_dir.empty() && !wxFileName::DirExists(session.config.working_dir)) {
        ShowError(_("The working directory does not exist:\n") + session.config.working_dir);
        return false;
    }

    if (session.language == Lang::PYTHON) {
        // the same Python as the editor: it knows the libraries of the environment of the project
        session.python = PythonTools::FindInterpreter(wxFileName(session.filename).GetPath());
        if (session.python.empty()) {
            // uv downloads one
            OpenPythonSetup();
            return false;
        }
        if (!test.empty() && test.Contains("::") == false && !HasPytest(GetPythonFolder(session.filename))) {
            clMainFrame::Get()->GetMessageBar()->DisplayMessage(
                _("A test function like this needs the library pytest, and your project does not have it."),
                wxICON_INFORMATION,
                {{XRCID("add_pytest"), _("Add pytest...")}, {wxID_CLOSE, _("Not Now")}});
            return false;
        }
        m_session = session;
        if (action == Action::RUN) {
            DoRun();
        } else if (action == Action::DEBUG) {
            DoDebug();
        } else {
            SetStatusMessage(_("A Python file does not need a build"));
        }
        return true;
    }

    const wxFileName executable = GetExecutable(session.filename);
    session.executable = executable.GetFullPath();
    wxString toolchain;
    const wxArrayString command = GetCompileCommand(session, &toolchain);
    if (command.empty() && session.language == Lang::RUST) {
        wxCommandEvent setup(wxEVT_MENU, XRCID("setup_rust"));
        clMainFrame::Get()->GetEventHandler()->AddPendingEvent(setup);
        return false;
    }
    if (command.empty()) {
        ShowError(_("No C / C++ compiler was found.") + " " + clSystemPackages::GetInstallHint({"c++", "gdb"}));
        return false;
    }

    executable.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
#ifdef __WXMSW__
    // Windows can not delete a program that runs: close its terminal first, and give the program a moment to end
    if (auto terminals = clGetManager()->GetTerminalManager()) {
        terminals->CloseTerminal(m_run_terminals[session.filename].get());
    }
    for (int i = 0; i < 40 && executable.FileExists(); ++i) {
        wxLogNull no_log;
        if (::wxRemoveFile(session.executable)) {
            break;
        }
        ::wxMilliSleep(50);
    }
    if (executable.FileExists()) {
#else
    if (executable.FileExists() && !::wxRemoveFile(session.executable)) {
#endif
        ShowError(_("Could not replace the program:\n") + session.executable);
        return false;
    }

    m_session = session;
    m_process = ::CreateAsyncProcess(
        this, command, IProcessCreateDefault | IProcessBuildInLock, wxFileName(session.filename).GetPath());
    if (!m_process) {
        ShowError(_("Could not start the compiler:\n") + command.Item(0));
        return false;
    }

    clBuildEvent start_event(wxEVT_BUILD_PROCESS_STARTED);
    start_event.SetToolchain(toolchain);
    EventNotifier::Get()->ProcessEvent(start_event);

    clBuildEvent line_event(wxEVT_BUILD_PROCESS_ADDLINE);
    line_event.SetString(wxJoin(command, ' ', 0) + "\n");
    EventNotifier::Get()->ProcessEvent(line_event);
    return true;
}

void RunDebugManager::OnBuildOutput(clProcessEvent& event)
{
    if (event.GetProcess() != m_process) {
        return;
    }
    clBuildEvent line_event(wxEVT_BUILD_PROCESS_ADDLINE);
    line_event.SetString(event.GetOutput());
    EventNotifier::Get()->ProcessEvent(line_event);
}

void RunDebugManager::OnBuildTerminated(clProcessEvent& event)
{
    if (event.GetProcess() != m_process) {
        return;
    }
    wxDELETE(m_process);

    clBuildEvent end_event(wxEVT_BUILD_PROCESS_ENDED);
    EventNotifier::Get()->ProcessEvent(end_event);

    // The old program was deleted before the build, so this file exists only when the build succeeded
    if (!wxFileName::FileExists(m_session.executable)) {
        SetStatusMessage(_("The build failed"));
        return;
    }
    if (m_session.action == Action::RUN) {
        DoRun();
    } else if (m_session.action == Action::DEBUG) {
        DoDebug();
    }
}

void RunDebugManager::OnIsBuildInProgress(clBuildEvent& event)
{
    if (m_process) {
        event.SetIsRunning(true);
    } else {
        event.Skip();
    }
}

void RunDebugManager::OnStopBuild(clBuildEvent& event)
{
    if (m_process) {
        m_session.action = Action::BUILD; // do not run it
        m_process->Terminate();
    } else {
        event.Skip();
    }
}

wxString RunDebugManager::GetWorkingDirectory() const
{
    if (!m_session.config.working_dir.empty()) {
        return m_session.config.working_dir;
    }
    // A test imports the code of the project from its folder
    return m_session.test.empty() || m_session.language != Lang::PYTHON ? wxFileName(m_session.filename).GetPath()
                                                                        : GetPythonFolder(m_session.filename);
}

void RunDebugManager::DoRun()
{
    std::vector<std::string> program;
    if (m_session.language == Lang::PYTHON && !m_session.test.empty()) {
        program = {m_session.python.ToStdString(wxConvUTF8), "-m"};
        const std::string file = m_session.filename.ToStdString(wxConvUTF8);
        if (HasPytest(GetPythonFolder(m_session.filename))) {
            program.insert(program.end(), {"pytest", "-s", file + "::" + m_session.test.ToStdString(wxConvUTF8)});
        } else {
            program.insert(
                program.end(), {"unittest", "-v", "-k", m_session.test.AfterLast(':').ToStdString(wxConvUTF8), file});
        }
    } else if (m_session.language == Lang::PYTHON) {
        program = {m_session.python.ToStdString(wxConvUTF8), m_session.filename.ToStdString(wxConvUTF8)};
    } else {
        program = {m_session.executable.ToStdString(wxConvUTF8)};
    }
    auto env = ShellText::ParseEnvironment(m_session.config.environment.ToStdString(wxConvUTF8));
    if (m_session.safety_checks) {
        // The report then shows the line also when the program stops by itself (a failed check of the library)
        env.insert(
            env.begin(), {{"ASAN_OPTIONS", "handle_abort=1:print_legend=0"}, {"UBSAN_OPTIONS", "print_stacktrace=1"}});
    }
    wxString command = BuildTypedCommand(env, program, m_session.config.args.ToStdString(wxConvUTF8));
    if (wxString why; !clProcessLock::ApplyToShellCommand(command, GetWorkingDirectory(), why)) {
        ShowError(why);
        return;
    }

    // One terminal for each file. A new shell every time: the previous program could still wait for input
    const wxFileName file(m_session.filename);
    wxString title = _("Run: ") + file.GetFullName();
    auto terminals = clGetManager()->GetTerminalManager();
    CHECK_PTR_RET(terminals);
    terminals->CloseTerminal(m_run_terminals[m_session.filename].get());
    std::erase_if(m_run_terminals, [](const auto& entry) { return !entry.second; }); // these tabs were closed
    const bool has_same_name = std::any_of(m_run_terminals.begin(), m_run_terminals.end(), [&](const auto& entry) {
        return wxFileName(entry.first).GetFullName() == file.GetFullName();
    });
    if (has_same_name && file.GetDirCount() > 0) {
        title << " (" << file.GetDirs().Last() << ")";
    }
    auto terminal = terminals->AddTerminal(terminals->GetDefaultShell(), GetWorkingDirectory(), std::nullopt, title);
    if (!terminal) {
        ShowError(_("Failed to start Terminal!"));
        return;
    }
    m_run_terminals[m_session.filename] = terminal;
    terminal->GetCtrl()->SendCommand(command);

    // The program can fail at any time, so check its output until the terminal is closed
    constexpr int kCheckIntervalMs = 1000;
    m_run_terminal = terminal;
    m_run_output.clear();
    SendRunOutput();
    m_run_timer.Start(kCheckIntervalMs);
    terminal->GetCtrl()->CallAfter(&wxWindow::SetFocus);
}

void RunDebugManager::SendRunOutput()
{
    clCommandEvent event(wxEVT_RUN_OUTPUT_CHANGED);
    event.SetString(m_run_output);
    EventNotifier::Get()->ProcessEvent(event);
}

void RunDebugManager::OnCheckRunOutput(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (!m_run_terminal || !m_run_terminal->GetCtrl()) {
        m_run_timer.Stop();
        return;
    }
    // An error message is at the end of the output
    constexpr size_t kMaxLines = 300;
    const auto terminal = m_run_terminal->GetCtrl();
    const size_t count = terminal->GetLineCount();
    const wxString output = terminal->GetText(count > kMaxLines ? count - kMaxLines : 0);
    if (output != m_run_output) {
        m_run_output = output;
        SendRunOutput();
    }
}

bool RunDebugManager::HasBreakpoints(const wxString& filename) const
{
    const wxString real_path = FileUtils::RealPath(filename);
    for (const auto& bp : ManagerST::Get()->GetBreakpointsMgr()->GetBreakpoints()) {
        if (bp.is_enabled && !bp.IsLogpoint() &&
            (wxFileName(bp.file) == wxFileName(filename) || wxFileName(bp.file) == wxFileName(real_path))) {
            return true;
        }
    }
    return false;
}

void RunDebugManager::DoDebug()
{
    clDebugEvent event(wxEVT_QUICK_DEBUG);
    wxString python_packages;
    if (m_session.language == Lang::PYTHON) {
        if (clPython::HasDebugger()) {
            // The debugger of CodeLite, with the Python of the project
            python_packages = clPython::GetDebuggerFolder();
            event.SetString(m_session.python);
        } else {
            // One of the computer: it runs with its own Python. The word is built by Python, so it is not a part of an
            // error message
            const wxString python = GetPython();
            const std::vector<wxString> command = {
                python, "-c", "import debugpy, sys; print('debugpy-' + 'found %d.%d' % sys.version_info[:2])"};
            const wxString debugpy =
                python.empty() ? wxString() : ProcUtils::GrepCommandOutput(command, "debugpy-found");
            if (debugpy.empty()) {
                OpenPythonSetup();
                return;
            }
            python_packages = GetPythonPackages(m_session.filename, debugpy.AfterLast(' ').Trim());
        }
        if (!m_session.test.empty()) {
            // Instead of the file: its test
            wxString arguments;
            if (HasPytest(GetPythonFolder(m_session.filename))) {
                arguments << "-m pytest -s $(CurrentFileFullPath)::" << m_session.test;
            } else {
                arguments << "-m unittest -v -k " << m_session.test.AfterLast(':') << " $(CurrentFileFullPath)";
            }
            event.SetStartupCommands(arguments);
        }
        SetStatusMessage(_("Debugging ") + wxFileName(m_session.filename).GetFullName());
        event.SetDebuggerName(DEBUGPY_NAME);
        event.SetExecutableName(m_session.filename);
    } else {
        SetStatusMessage(_("Debugging ") + wxFileName(m_session.filename).GetFullName());
        event.SetDebuggerName(GDB_NAME);
        event.SetExecutableName("\"" + m_session.executable + "\"");
        if (m_session.language == Lang::RUST) {
            event.SetStartupCommands(clCargo::GetGdbCommands());
            event.SetString(clCargo::GetMainFunction(m_session.executable)); // to stop there
        }
    }

    wxArrayString environment;
    for (const auto& [name, value] :
         ShellText::ParseEnvironment(m_session.config.environment.ToStdString(wxConvUTF8))) {
        if (name == "PYTHONPATH" && !python_packages.empty()) {
            python_packages.Prepend(wxString::FromUTF8(value) + wxPATH_SEP);
        } else {
            environment.Add(wxString::FromUTF8(name + "=" + value));
        }
    }
    if (!python_packages.empty()) {
        environment.Add("PYTHONPATH=" + python_packages);
    }
    if (m_session.language == Lang::PYTHON) {
        // Its warning about parts of Python that are built in only confuses
        environment.Add("PYDEVD_DISABLE_FILE_VALIDATION=1");
    }
    event.SetEnvironment(environment);
    event.SetArguments(m_session.config.args);
    event.SetWorkingDirectory(GetWorkingDirectory());
    event.SetBreakAtMain(m_session.test.empty() && !HasBreakpoints(m_session.filename));
    EventNotifier::Get()->ProcessEvent(event);
}

// ---------------------------------------------------------------------------
// The run icon
// ---------------------------------------------------------------------------

void RunDebugManager::UpdateRunIcon(clEditor* editor)
{
    if (!editor || editor->IsRemoteFile()) {
        return;
    }
    editor->MarkerDeleteAll(smt_run_main);
    const Lang lang = GetLanguage(editor->GetFileName().GetFullName());
    if (lang == Lang::NONE) {
        editor->UpdateRunMargin();
        return;
    }
    const std::string text = editor->GetText().ToStdString(wxConvUTF8);
    const int line = SourceScan::FindMainLine(text, lang);
    if (line >= 0) {
        editor->MarkerAdd(line, smt_run_main);
    }
    if (lang == Lang::RUST || lang == Lang::PYTHON) {
        for (const auto& test : FindTests(text, lang)) {
            editor->MarkerAdd(test.line, smt_run_main);
        }
    }
    editor->UpdateRunMargin();
}

void RunDebugManager::UpdateRunIconOfActiveEditor() { UpdateRunIcon(GetActiveEditor()); }

void RunDebugManager::OnFileLoaded(clCommandEvent& event)
{
    event.Skip();
    UpdateRunIcon(clMainFrame::Get()->GetMainBook()->FindEditor(event.GetFileName()));
}

void RunDebugManager::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    UpdateRunIconOfActiveEditor();
}

void RunDebugManager::OnRunIconClicked(clEditorEvent& event)
{
    clEditor* editor = GetActiveEditor();
    CHECK_PTR_RET(editor);

    enum { ID_BREAKPOINT = wxID_HIGHEST + 1, ID_RUN_TEST, ID_DEBUG_TEST };
    wxString test;
    if (const Lang lang = GetLanguage(editor->GetFileName().GetFullName());
        lang == Lang::RUST || lang == Lang::PYTHON) {
        for (const auto& entry : FindTests(editor->GetText().ToStdString(wxConvUTF8), lang)) {
            if (entry.line + 1 == event.GetLineNumber()) { // the event counts from 1
                test = wxString::FromUTF8(entry.name);
            }
        }
    }
    wxMenu menu;
    if (test.empty()) {
        menu.Append(XRCID("run_current_file"), _("Run"));
        menu.Append(XRCID("debug_current_file"), _("Debug"));
        if (IsC(GetLanguage(editor->GetFileName().GetFullName()))) {
            menu.Append(XRCID("run_safety_checks"), _("Run with Safety Checks"));
        }
        menu.Append(XRCID("run_configurations"), _("Run Configurations..."));
    } else {
        menu.Append(ID_RUN_TEST, _("Run Test"));
        menu.Append(ID_DEBUG_TEST, _("Debug Test"));
    }
    menu.AppendSeparator();
    menu.Append(ID_BREAKPOINT, _("Toggle Breakpoint"));

    // The commands of this class are bound to the main frame. Start them when the menu is closed
    const int id = editor->GetPopupMenuSelectionFromUser(menu);
    if (id == ID_BREAKPOINT) {
        editor->ToggleBreakpoint(event.GetLineNumber());
    } else if (id == ID_RUN_TEST || id == ID_DEBUG_TEST) {
        StartTest(editor, test, id == ID_DEBUG_TEST);
    } else if (id != wxID_NONE) {
        wxCommandEvent menu_event(wxEVT_MENU, id);
        clMainFrame::Get()->GetEventHandler()->AddPendingEvent(menu_event);
    }
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

void RunDebugManager::StartTest(clEditor* editor, const wxString& test, bool debug)
{
    const wxString filename = editor->GetFileName().GetFullPath();
    auto& project = clCargoProject::Get();
    if (GetLanguage(filename) == Lang::PYTHON || !project.HasSource(filename)) {
        DoStart(editor, debug ? Action::DEBUG : Action::RUN, test);
    } else if (debug) {
        clMainFrame::Get()->DebugRustTest(filename, test);
    } else if (!ManagerST::Get()->IsBuildInProgress()) {
        project.PrepareTest(filename, test, false);
        clMainFrame::Get()->StartCargoCommand("tests");
    } else {
        SetStatusMessage(_("A build is already in progress"));
    }
}

bool RunDebugManager::StartProjectOfFile(const char* command)
{
    // Without the other files and the libraries of the project, this file does not build
    const clEditor* editor = GetActiveEditor();
    if (!editor || m_use_current_file) {
        return false;
    }
    const wxString filename = editor->GetFileName().GetFullPath();
    const auto& xmake = clXmakeProject::Get();
    const auto& cargo = clCargoProject::Get();
    if (!(xmake.HasProgram() && xmake.HasSource(filename)) && !(cargo.HasProgram() && cargo.HasSource(filename))) {
        return false;
    }
    wxCommandEvent event(wxEVT_MENU, wxXmlResource::GetXRCID(command));
    clMainFrame::Get()->GetEventHandler()->AddPendingEvent(event);
    return true;
}

bool RunDebugManager::RunAllTests()
{
    const auto& workspace = clFileSystemWorkspace::Get();
    if (!workspace.IsOpen() || !clPython::IsProject(workspace.GetDir())) {
        return false;
    }
    const wxString folder = workspace.GetDir();
    const wxString python = PythonTools::FindInterpreter(folder);
    if (python.empty()) {
        OpenPythonSetup();
        return true;
    }
    auto terminals = clGetManager()->GetTerminalManager();
    if (!terminals) {
        return true;
    }
    const bool has_pytest = HasPytest(folder);
    if (!has_pytest && HasTestFunctions(folder)) {
        // The other tests run in any case
        clMainFrame::Get()->GetMessageBar()->DisplayMessage(
            _("Some tests here are plain functions. They run only with the library pytest, and your project does not "
              "have it."),
            wxICON_INFORMATION,
            {{XRCID("add_pytest"), _("Add pytest...")}, {wxID_CLOSE, _("Not Now")}});
    }
    const std::vector<std::string> program = {python.ToStdString(wxConvUTF8), "-m", has_pytest ? "pytest" : "unittest"};
    wxString command = BuildTypedCommand({}, program, "");
    if (wxString why; !clProcessLock::ApplyToShellCommand(command, folder, why)) {
        ShowError(why);
        return true;
    }
    const wxString title = _("Tests");
    terminals->CloseTerminalByTitle(title);
    if (auto terminal = terminals->AddTerminal(terminals->GetDefaultShell(), folder, std::nullopt, title)) {
        terminal->GetCtrl()->SendCommand(command);
        terminal->GetCtrl()->CallAfter(&wxWindow::SetFocus);
    }
    return true;
}

void RunDebugManager::OnRunFile(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (!StartProjectOfFile("execute_no_debug")) {
        DoStart(GetActiveEditor(), Action::RUN);
    }
}

void RunDebugManager::OnRunSafetyChecks(wxCommandEvent& event)
{
    wxUnusedVar(event);
    clEditor* editor = GetActiveEditor();
    CHECK_PTR_RET(editor);
    if (!IsC(GetLanguage(editor->GetFileName().GetFullName()))) {
        SetStatusMessage(_("Safety checks work with C and C++ files"));
        return;
    }
#ifdef __WXMSW__
    wxString toolchain;
    if (!GetCompilerCommand(Lang::CXX, &toolchain).Lower().Contains("clang")) {
        ShowError(_("On Windows, the safety checks need the Clang compiler. GCC for Windows does not have them."));
        return;
    }
#endif
    m_safetyChecks = true;
    DoStart(editor, Action::RUN);
    m_safetyChecks = false;
}

void RunDebugManager::OnDebugFile(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (!StartProjectOfFile("start_debugger")) {
        DoStart(GetActiveEditor(), Action::DEBUG);
    }
}

void RunDebugManager::OnRunConfigurations(wxCommandEvent& event)
{
    wxUnusedVar(event);
    RunConfigurationDlg::Data data;
    clEditor* editor = GetActiveEditor();
    if (editor && !editor->IsRemoteFile()) {
        const Lang lang = GetLanguage(editor->GetFileName().GetFullName());
        if (lang != Lang::NONE) {
            data.filename = editor->GetFileName().GetFullPath();
            data.default_options = GetDefaultOptions(lang);
            data.config = GetConfiguration(data.filename);
        }
    }
    data.has_workspace = clWorkspaceManager::Get().IsWorkspaceOpened();
    data.use_current_file = m_use_current_file;
    data.step_my_code_only = InlineValuesView::IsStepMyCodeOnly();
    data.inline_values = InlineValuesView::IsEnabled();

    RunConfigurationDlg dlg(clMainFrame::Get(), data);
    if (dlg.ShowModal() != wxID_OK) {
        return;
    }

    data = dlg.GetData();
    m_use_current_file = data.use_current_file;
    if (!data.filename.empty()) {
        m_configurations[data.filename] = data.config;
    }
    Save();
    SetStepMyCodeOnly(data.step_my_code_only);
    SetInlineValues(data.inline_values);
}

void RunDebugManager::OnLogpoint(wxCommandEvent& event)
{
    wxUnusedVar(event);
    clEditor* editor = GetActiveEditor();
    CHECK_PTR_RET(editor);
    auto mgr = ManagerST::Get()->GetBreakpointsMgr();
    if (mgr->EditLogMessageByLineno(editor->GetRemotePathOrLocal(), editor->GetCurrentLine() + 1)) {
        clMainFrame::Get()->GetDebuggerPane()->GetBreakpointView()->Initialize();
    }
}

void RunDebugManager::OnHitCount(wxCommandEvent& event)
{
    wxUnusedVar(event);
    clEditor* editor = GetActiveEditor();
    CHECK_PTR_RET(editor);
    auto mgr = ManagerST::Get()->GetBreakpointsMgr();
    if (mgr->EditHitCountByLineno(editor->GetRemotePathOrLocal(), editor->GetCurrentLine() + 1)) {
        clMainFrame::Get()->GetDebuggerPane()->GetBreakpointView()->Initialize();
    }
}

void RunDebugManager::SetStepMyCodeOnly(bool b)
{
    if (b == InlineValuesView::IsStepMyCodeOnly()) {
        return;
    }
    InlineValuesView::SetStepMyCodeOnly(b);
    IDebugger* dbgr = DebuggerMgr::Get().GetActiveDebugger();
    if (dbgr && dbgr->IsRunning() && ManagerST::Get()->DbgCanInteract()) {
        dbgr->SetStepIntoMyCodeOnly(b);
    }
    SetStatusMessage(b ? _("Step into my code only: on") : _("Step into my code only: off"));
}

void RunDebugManager::SetInlineValues(bool b)
{
    if (b == InlineValuesView::IsEnabled()) {
        return;
    }
    InlineValuesView::SetEnabled(b);
    if (!b) {
        for (clEditor* editor : clMainFrame::Get()->GetMainBook()->GetAllEditors()) {
            InlineValuesView::Clear(editor);
        }
    }
    SetStatusMessage(b ? _("Inline variable values: on") : _("Inline variable values: off"));
}

void RunDebugManager::OnToggleStepMyCode(wxCommandEvent& event)
{
    wxUnusedVar(event);
    SetStepMyCodeOnly(!InlineValuesView::IsStepMyCodeOnly());
}

void RunDebugManager::OnToggleInlineValues(wxCommandEvent& event)
{
    wxUnusedVar(event);
    SetInlineValues(!InlineValuesView::IsEnabled());
}
