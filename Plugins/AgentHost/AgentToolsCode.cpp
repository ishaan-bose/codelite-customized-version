// The actions of codelite-tools for the debugger, the code and the parts of CodeLite that the user has to allow
#include "AgentDialogs.hpp"
#include "AgentTools.hpp"
#include "ColoursAndFontsManager.h"
#include "Debugger/debuggermanager.h"
#include "FileSystemWorkspace/clFileSystemWorkspace.hpp"
#include "FontUtils.hpp"
#include "Keyboard/clCommandRunner.hpp"
#include "Keyboard/clKeyboardManager.h"
#include "LSP/LSPEvent.h"
#include "LSP/LSPManager.hpp"
#include "Python/clPython.hpp"
#include "RunDebug/SourceScan.hpp"
#include "StringUtils.h"
#include "build_settings_config.h"
#include "clSettingsAccess.hpp"
#include "clWorkspaceManager.h"
#include "codelite_events.h"
#include "debuggerobserver.h"
#include "event_notifier.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"
#include "project.h"
#include "workspace.h"

#include <algorithm>
#include <wx/filename.h>
#include <wx/fontenum.h>
#include <wx/regex.h>
#include <wx/tokenzr.h>
#include <wx/xrc/xmlres.h>

namespace
{
constexpr long long kDebuggerMs = 10 * 1000;
constexpr long long kDebuggerStartMs = 30 * 1000;
constexpr long long kLanguageServerMs = 40 * 1000;
constexpr size_t kMaxPlaces = 60;
constexpr const char* kPluginDebugger = "plugin"; ///< Job::what of a step in the debugger of a plugin

long long Now() { return wxGetUTCTimeMillis().GetValue(); }

IDebugger* GetClassicDebugger()
{
    IDebugger* debugger = DebuggerMgr::Get().GetActiveDebugger();
    return debugger != nullptr && debugger->IsRunning() ? debugger : nullptr;
}

/// Ask the debugger of a plugin. False: there is no session of this kind
bool Inspect(clDebugEvent& event, const wxString& what, int number = wxNOT_FOUND)
{
    event.SetString(what);
    event.SetInt(number);
    event.SetAnswer(false);
    return EventNotifier::Get()->ProcessEvent(event);
}

wxString GetPlace(const wxString& file, const wxString& line)
{
    return file.empty() ? wxString() : " " + file + ":" + line;
}

/// The user looks at the same file as before when this ends
class SameEditor
{
public:
    SameEditor()
    {
        if (const IEditor* editor = clGetManager()->GetActiveEditor()) {
            m_path = editor->GetRemotePathOrLocal();
        }
    }
    ~SameEditor()
    {
        IEditor* now = clGetManager()->GetActiveEditor();
        if (!m_path.empty() && now != nullptr && now->GetRemotePathOrLocal() != m_path) {
            if (IEditor* before = clGetManager()->FindEditor(m_path)) {
                clGetManager()->SelectPage(before->GetCtrl());
            }
        }
    }

private:
    wxString m_path;
};

bool IsWordCharacter(wxUniChar c) { return wxIsalnum(c) || c == '_'; }

/// Where `name` is in `text` as a whole word, not as a part of a longer one
size_t FindWord(const wxString& text, const wxString& name, size_t from = 0)
{
    for (size_t at = name.empty() ? wxString::npos : text.find(name, from); at != wxString::npos;
         at = text.find(name, at + 1)) {
        const size_t end = at + name.length();
        if ((at == 0 || !IsWordCharacter(text[at - 1])) && (end >= text.length() || !IsWordCharacter(text[end]))) {
            return at;
        }
    }
    return wxString::npos;
}

wxString GetKindName(int kind)
{
    static const std::map<int, wxString> kNames = {{2, "module"},
                                                   {3, "namespace"},
                                                   {5, "class"},
                                                   {6, "method"},
                                                   {7, "property"},
                                                   {8, "field"},
                                                   {9, "constructor"},
                                                   {10, "enum"},
                                                   {11, "interface"},
                                                   {12, "function"},
                                                   {13, "variable"},
                                                   {14, "constant"},
                                                   {22, "enum value"},
                                                   {23, "struct"},
                                                   {26, "type parameter"}};
    const auto name = kNames.find(kind);
    return name == kNames.end() ? wxString() : " (" + name->second + ")";
}
} // namespace

// ---------------------------------------------------------------------------
// Debugger
// ---------------------------------------------------------------------------

AgentTools::DebugState AgentTools::GetDebugState() const
{
    DebugState state;
    if (GetClassicDebugger() != nullptr) {
        state.running = true;
        state.stopped = m_classic.stopped;
        state.stops = m_classic.stops;
        return state;
    }
    clDebugEvent event(wxEVT_DBG_INSPECT);
    if (Inspect(event, "state")) {
        state.running = true;
        state.stopped = event.GetString() != "running";
        state.stops = event.GetInt();
        return state;
    }
    // A session that is still starting
    clDebugEvent is_running(wxEVT_DBG_IS_RUNNING);
    EventNotifier::Get()->ProcessEvent(is_running);
    state.running = is_running.IsAnswer();
    return state;
}

void AgentTools::BindDebugger(bool bind)
{
    auto* notifier = EventNotifier::Get();
    if (bind) {
        notifier->Bind(wxEVT_DEBUG_EDITOR_GOT_CONTROL, &AgentTools::OnClassicStopped, this);
        notifier->Bind(wxEVT_DEBUG_EDITOR_LOST_CONTROL, &AgentTools::OnClassicContinued, this);
        notifier->Bind(wxEVT_DEBUGGER_QUERY_LOCALS, &AgentTools::OnClassicAnswer, this);
        notifier->Bind(wxEVT_DEBUGGER_LIST_FRAMES, &AgentTools::OnClassicAnswer, this);
        notifier->Bind(wxEVT_DEBUGGER_LIST_THREADS, &AgentTools::OnClassicAnswer, this);
    } else {
        notifier->Unbind(wxEVT_DEBUG_EDITOR_GOT_CONTROL, &AgentTools::OnClassicStopped, this);
        notifier->Unbind(wxEVT_DEBUG_EDITOR_LOST_CONTROL, &AgentTools::OnClassicContinued, this);
        notifier->Unbind(wxEVT_DEBUGGER_QUERY_LOCALS, &AgentTools::OnClassicAnswer, this);
        notifier->Unbind(wxEVT_DEBUGGER_LIST_FRAMES, &AgentTools::OnClassicAnswer, this);
        notifier->Unbind(wxEVT_DEBUGGER_LIST_THREADS, &AgentTools::OnClassicAnswer, this);
    }
}

void AgentTools::OnClassicStopped(wxCommandEvent& event)
{
    event.Skip();
    const int stops = m_classic.stops + 1;
    m_classic = {};
    m_classic.stopped = true;
    m_classic.stops = stops;
}

void AgentTools::OnClassicContinued(wxCommandEvent& event)
{
    event.Skip();
    const int stops = m_classic.stops;
    m_classic = {};
    m_classic.stops = stops;
}

void AgentTools::OnClassicAnswer(clCommandEvent& event)
{
    event.Skip();
    const auto* data = dynamic_cast<DebuggerEventData*>(event.GetClientObject());
    if (data == nullptr || !m_classic.stopped || !m_manager->IsOn()) {
        return;
    }
    wxString text;
    if (event.GetEventType() == wxEVT_DEBUGGER_QUERY_LOCALS) {
        if (data->m_userReason != DBG_USERR_LOCALS_INLINE) {
            return; // of the Locals view: without the values of the bigger variables
        }
        for (const LocalVariable& variable : data->m_locals) {
            text << variable.name << " = " << variable.value.Left(1000);
            if (!variable.type.empty()) {
                text << " (" << variable.type.Left(120) << ")";
            }
            text << "\n";
        }
        m_classic.answers["variables"] = text.empty() ? wxString("There are no local variables here.") : text;
    } else if (event.GetEventType() == wxEVT_DEBUGGER_LIST_FRAMES) {
        constexpr size_t kMaxFrames = 30;
        for (size_t i = 0; i < data->m_stack.size() && i < kMaxFrames; ++i) {
            const StackEntry& frame = data->m_stack[i];
            text << frame.level << " " << frame.function << GetPlace(frame.file, frame.line) << "\n";
        }
        m_classic.answers["call-stack"] = text;
    } else {
        for (const ThreadEntry& thread : data->m_threads) {
            text << thread.dbgid << (thread.active ? " (current) " : " ") << thread.function
                 << GetPlace(thread.file, thread.line) << "\n";
        }
        m_classic.answers["threads"] = text;
    }
}

std::optional<AgentTools::Reply> AgentTools::ReadDebugger(const wxString& what, int number)
{
    const DebugState state = GetDebugState();
    if (!state.running) {
        return Refuse("The debugger is not running. The user starts it with F5: codelite-tools help run-debug");
    }
    if (!state.stopped) {
        return Refuse("The program is running now. This is only known while it is stopped: set a breakpoint, or "
                      "codelite-tools do pause");
    }
    if (IDebugger* debugger = GetClassicDebugger()) {
        if (what == "call-stack" && number != wxNOT_FOUND) {
            debugger->SetFrame(number);
            m_classic.answers.erase("variables");
            return Reply{true, wxString("Selected: ") << number << ". See: codelite-tools variables"};
        }
        if (what == "variables" && number != wxNOT_FOUND) {
            return Refuse("This debugger already shows the parts of a variable in its value. Call variables without a "
                          "number.");
        }
        const auto answer = m_classic.answers.find(what);
        if (answer != m_classic.answers.end()) {
            return Reply{true, answer->second.empty() ? wxString("(empty)") : answer->second};
        }
        if (m_classic.asked.insert(what).second) {
            what == "variables"    ? debugger->QueryInlineValues()
            : what == "call-stack" ? debugger->ListFrames()
                                   : debugger->ListThreads();
        }
        return std::nullopt;
    }
    clDebugEvent event(wxEVT_DBG_INSPECT);
    if (!Inspect(event, what, number) || !event.IsAnswer()) {
        return std::nullopt;
    }
    return Reply{true, event.GetString().empty() ? wxString("(empty)") : event.GetString()};
}

std::optional<AgentTools::Reply> AgentTools::DoInspect(const Request& request)
{
    const wxString& what = request.args[0];
    long number = wxNOT_FOUND;
    // Only a number: a text for the debugger could start programs
    // The name of a variable gives them all: the number is only for the parts of one
    const bool is_name = what == "variables" && request.args.size() > 1 && !wxIsdigit(request.args[1].GetChar(0));
    if (request.args.size() > 1 && !is_name &&
        (!request.args[1].ToLong(&number) || number < 0 || number > 2000000000)) {
        return Refuse("Use: codelite-tools " + what + " [number]. The number is from an earlier answer.");
    }
    m_classic.asked.erase(what);
    m_classic.answers.erase(what);
    if (const auto reply = ReadDebugger(what, static_cast<int>(number))) {
        return reply;
    }
    Job job;
    job.kind = Job::Kind::kInspect;
    job.request = request;
    job.what = what;
    job.number = static_cast<int>(number);
    job.limit = Now() + kDebuggerMs;
    AddJob(std::move(job));
    return std::nullopt;
}

std::optional<AgentTools::Reply> AgentTools::WaitForStop(const Request& request, int stops, long long wait)
{
    Job job;
    job.kind = Job::Kind::kStep;
    job.what = GetClassicDebugger() != nullptr ? "" : kPluginDebugger;
    job.request = request;
    job.number = stops;
    job.limit = Now() + wait;
    AddJob(std::move(job));
    return std::nullopt;
}

void AgentTools::CheckDebugJob(int number)
{
    Job& job = m_jobs[number];
    if (job.kind == Job::Kind::kInspect) {
        if (const auto reply = ReadDebugger(job.what, job.number)) {
            Finish(number, *reply);
        } else if (Now() > job.limit) {
            Finish(number, Refuse("The debugger did not answer. Try it once more."));
        }
        return;
    }
    const DebugState state = GetDebugState();
    if (!state.running) {
        if (job.started || Now() - job.since > 2000) {
            wxString text = "The program ended, and the debugger too.\n";
            clDebugEvent output(wxEVT_DBG_INSPECT);
            if (job.what == kPluginDebugger && Inspect(output, "output") && output.IsAnswer()) {
                m_runOutput = output.GetString();
                text << "Its output: codelite-tools program-output\n";
            } else {
                text << "Its output is in the Debug tab, where only the user can see it.\n";
            }
            Finish(number, {true, text});
        }
        return;
    }
    job.started = true;
    if (state.stopped && state.stops != job.number) {
        // Then the answer is the place
        job.kind = Job::Kind::kInspect;
        job.what = "call-stack";
        job.number = wxNOT_FOUND;
        job.limit = Now() + kDebuggerMs;
        m_classic.asked.erase(job.what);
    } else if (Now() > job.limit) {
        Finish(number,
               {true,
                "The program is running and did not stop yet. It stops at a breakpoint, or with: codelite-tools do "
                "pause. See: codelite-tools status"});
    }
}

wxString AgentTools::GetDebugArguments(const wxArrayString& args)
{
    wxArrayString words;
    for (size_t i = 1; i < args.size(); ++i) {
        // Also as one text: debug "input.csv --all"
        if (args.size() == 2) {
            words = StringUtils::BuildArgv(args[i]);
        } else {
            words.Add(args[i]);
        }
    }
    // Also with the program in front, as for "run"
    if (!words.empty()) {
        wxString program;
        wxString unused;
        wxString folder;
        if (clFileSystemWorkspace::Get().IsOpen()) {
            clFileSystemWorkspace::Get().GetExecutable(program, unused, folder);
        }
        if (!program.empty() && wxFileName(words[0]).GetFullName() == wxFileName(program).GetFullName()) {
            words.RemoveAt(0);
        }
    }
    wxString text;
    for (const wxString& word : words) {
        text << (text.empty() ? "" : " ") << StringUtils::WrapWithDoubleQuotes(word);
    }
    return text;
}

std::optional<AgentTools::Reply> AgentTools::DoDebug(const Request& request)
{
    if (!m_manager->GetProject().run_allowed) {
        return Refuse("Not allowed: the user did not switch on that you may run this project. Do not ask for it again. "
                      "Tell the user how to start it with F5: codelite-tools help run-debug. While the user debugs, "
                      "you can step and read the variables.");
    }
    const DebugState state = GetDebugState();
    if (state.running) {
        return Refuse("The debugger is already running.");
    }
    auto& folder = clFileSystemWorkspace::Get();
    const auto config = folder.IsOpen() ? folder.GetSettings().GetSelectedConfig() : nullptr;
    const bool is_python = (config && IsPython(config->GetExecutable())) ||
                           (IsPythonProject() && config && config->GetExecutable().empty());
    if (is_python) {
        return DebugPython(request, state);
    }
    clDebugEvent event(wxEVT_DBG_UI_START);
    event.SetDebuggerName("gdb-dap");
    event.SetInLock(true);
    // Another program of the project than the one that F5 starts, for example its tests
    wxArrayString words = request.args;
    if (words.size() > 1 && words[1].StartsWith("--program=")) {
        wxString program;
        if (!m_manager->ResolveInside(words[1].AfterFirst('='), request.folder, program) ||
            !wxFileName::FileExists(program)) {
            return Refuse("There is no such program in the project. Build it first.");
        }
        event.SetExecutableName(program);
        words.RemoveAt(1);
    }
    event.SetArguments(GetDebugArguments(words));
    if (!EventNotifier::Get()->ProcessEvent(event)) {
        return Refuse("The debugger \"gdb-dap\" is not set up. The user can add it: File > Preferences > Additional > "
                      "Debug Adapter Client > Scan.");
    }
    if (!GetDebugState().running) {
        return Refuse("The debugger did not start. Is there a program? See: codelite-tools status, and build first. " +
                      event.GetString() + "\nIs it Python? " + GetPythonHelp());
    }
    return WaitForStop(request, state.stops, kDebuggerStartMs);
}

std::optional<AgentTools::Reply> AgentTools::DebugPython(const Request& request, const DebugState& state)
{
    if (!clPython::HasDebugger()) {
        return Refuse("The Python debugger is not downloaded yet. The user can get it: menu Tools, Set Up This "
                      "Computer, Python.");
    }
    const wxString folder = clFileSystemWorkspace::Get().GetDir();
    const wxString name = request.args.size() > 1 ? request.args[1] : wxString("main.py");
    wxString file;
    if (!m_manager->ResolveInside(name, request.folder, file) || !wxFileName::FileExists(file) ||
        !file.EndsWith(".py")) {
        return Refuse("Say which Python file of the project: codelite-tools debug <file.py> [test name]");
    }
    // One test of the file instead of the file
    wxString test = request.args.size() > 2 ? request.args[2] : wxString();
    if (!test.empty()) {
        wxString text;
        FileUtils::ReadFileContent(file, text);
        const auto tests = SourceScan::FindPythonTests(text.ToStdString(wxConvUTF8));
        const std::string wanted = test.ToStdString(wxConvUTF8);
        const auto where = std::ranges::find_if(tests, [&wanted](const SourceScan::Test& found) {
            return found.name == wanted || found.name.ends_with("::" + wanted);
        });
        if (where == tests.end()) {
            wxString names;
            for (const auto& found : tests) {
                names << "\n" << wxString::FromUTF8(found.name);
            }
            return Refuse(names.empty() ? wxString("This file has no tests.")
                                        : "This file has no test with that name. Its tests:" + names);
        }
        test = wxString::FromUTF8(where->name);
    }
    const wxString interpreter = clPython::FindInterpreter(wxFileName(file).GetPath());
    if (interpreter.empty()) {
        return Refuse("There is no Python on this computer yet.");
    }
    clDebugEvent event(wxEVT_QUICK_DEBUG);
    event.SetDebuggerName("debugpy");
    if (test.empty()) {
        event.SetExecutableName(file);
    } else {
        const bool has_pytest = clPython::ReadInstalled(folder).contains("pytest");
        if (!has_pytest && test.Contains("::") == false) {
            return Refuse("A test function needs the library pytest: codelite-tools add-library \"pytest\" "
                          "\"to run the tests\"");
        }
        // The debugger can only start a file, so this one starts the test module like `python -m` does
        const wxString starter = clPython::GetDebuggerFolder() + "/codelite_test.py";
        if (!FileUtils::WriteFileContent(starter,
                                         "import os, runpy, sys\n"
                                         "sys.path[0] = os.getcwd()\n"
                                         "module = sys.argv.pop(1)\n"
                                         "runpy.run_module(module, run_name='__main__', alter_sys=True)\n")) {
            return Refuse("The test could not be started.");
        }
        std::vector<wxString> words;
        if (has_pytest) {
            words = {"pytest", "-s", file + "::" + test};
        } else {
            words = {"unittest", "-v", "-k", test.AfterLast(':'), file};
        }
        event.SetExecutableName(starter);
        event.SetArguments(StringUtils::BuildCommandFromArray(words));
        event.SetBreakAtMain(false);
    }
    event.SetString(interpreter);
    event.SetWorkingDirectory(folder);
    event.SetInLock(true);
    EventNotifier::Get()->ProcessEvent(event);
    if (!GetDebugState().running) {
        return Refuse("The debugger did not start.");
    }
    return WaitForStop(request, state.stops, kDebuggerStartMs);
}

std::optional<AgentTools::Reply> AgentTools::DoBreakpoints(const Request& request)
{
    wxUnusedVar(request);
    const clDebuggerBreakpoint::Vec_t breakpoints = GetUserBreakpoints();
    wxString text;
    for (const auto& breakpoint : breakpoints) {
        wxString real;
        if (m_manager->ResolveInside(breakpoint.file, {}, real)) {
            text << real << ":" << breakpoint.lineno << (breakpoint.is_enabled ? "" : " (off)")
                 << (breakpoint.conditions.empty() ? "" : " (with a condition)") << "\n";
        }
    }
    return Reply{true, text.empty() ? wxString("There are no breakpoints.") : text};
}

// ---------------------------------------------------------------------------
// Code
// ---------------------------------------------------------------------------

int AgentTools::AddLanguageJob(const Request& request)
{
    Job job;
    job.kind = Job::Kind::kLanguage;
    job.request = request;
    job.limit = Now() + kLanguageServerMs;
    return AddJob(std::move(job));
}

std::optional<AgentTools::Reply> AgentTools::NoLanguageServer(int number)
{
    m_jobs.erase(number);
    return Refuse("No language server can do this now. It can still be starting: try it once more in a few seconds, "
                  "then search in the files yourself.");
}

wxString AgentTools::FindInProject(const wxString& name) const
{
    constexpr int kMaxLeft = 20;
    constexpr wxULongLong_t kMaxSize = 1000 * 1000;
    wxArrayString files;
    clWorkspaceManager::Get().GetWorkspace()->GetWorkspaceFiles(files);
    wxString text;
    int count = 0;
    for (const wxString& file : files) {
        wxString real;
        wxString content;
        if (count >= kMaxLeft || !m_manager->ResolveInside(file, {}, real) ||
            wxFileName::GetSize(real).GetValue() > kMaxSize || !FileUtils::ReadFileContent(real, content) ||
            FindWord(content, name) == wxString::npos) {
            continue;
        }
        const wxArrayString lines = ::wxStringTokenize(content, "\n", wxTOKEN_RET_EMPTY_ALL);
        for (size_t i = 0; i < lines.size() && count < kMaxLeft; ++i) {
            if (FindWord(lines[i], name) != wxString::npos) {
                text << real << ":" << i + 1 << ": " << wxString(lines[i]).Trim().Trim(false).Left(200) << "\n";
                ++count;
            }
        }
    }
    return text;
}

wxString AgentTools::ListPlaces(const std::vector<LSP::Location>& locations) const
{
    std::vector<std::pair<wxString, int>> places;
    for (const auto& location : locations) {
        wxString real;
        if (m_manager->ResolveInside(location.GetPath(), {}, real)) {
            places.emplace_back(real, location.GetRange().GetStart().GetLine());
        }
    }
    std::ranges::sort(places);
    places.erase(std::unique(places.begin(), places.end()), places.end());
    wxString text;
    std::map<wxString, wxArrayString> files;
    for (size_t i = 0; i < places.size() && i < kMaxPlaces; ++i) {
        const auto& [path, line] = places[i];
        if (!files.count(path)) {
            wxString content;
            FileUtils::ReadFileContent(path, content);
            files[path] = ::wxStringTokenize(content, "\n", wxTOKEN_RET_EMPTY_ALL);
        }
        wxString code = line < static_cast<int>(files[path].size()) ? files[path][line] : wxString();
        text << path << ":" << line + 1 << ": " << code.Trim().Trim(false).Left(200) << "\n";
    }
    if (places.size() > kMaxPlaces) {
        text << "(" << places.size() - kMaxPlaces << " more)\n";
    }
    return text;
}

std::optional<AgentTools::Reply> AgentTools::DoSymbol(const Request& request)
{
    if (request.args.size() != 2 || request.args[1].length() > 200) {
        return Refuse("Use: codelite-tools symbol <name or a part of it>");
    }
    const int number = AddLanguageJob(request);
    const bool sent =
        LSP::Manager::GetInstance().FindSymbols(request.args[1], [this, number](std::optional<LSPEvent> event) {
            wxString text;
            size_t count = 0;
            for (const auto& symbol : event ? event->GetSymbolsInformation() : std::vector<LSP::SymbolInformation>()) {
                wxString real;
                if (m_manager->ResolveInside(symbol.GetLocation().GetPath(), {}, real) && ++count <= kMaxPlaces) {
                    text << symbol.GetContainerName() << (symbol.GetContainerName().empty() ? "" : "::")
                         << symbol.GetName() << GetKindName(static_cast<int>(symbol.GetKind())) << " " << real << ":"
                         << symbol.GetLocation().GetRange().GetStart().GetLine() + 1 << "\n";
                }
            }
            Finish(number,
                   {true,
                    text.empty() ? wxString("Nothing found in the project. A language server knows a file only after "
                                            "it was opened, or when the project has compile_commands.json.")
                                 : text});
        });
    return sent ? std::nullopt : NoLanguageServer(number);
}

IEditor* AgentTools::OpenPlace(const Request& request, int& position, wxString& why)
{
    const wxString place = request.args.size() > 2 ? request.args[1] : wxString();
    long line = 0;
    wxString real;
    if (!place.AfterLast(':').ToLong(&line) || line < 1 ||
        !m_manager->ResolveInside(place.BeforeLast(':'), request.folder, real) || !wxFileName::FileExists(real)) {
        why = "There is no such file in the permitted folders. Use <file>:<line> <name>";
        return nullptr;
    }
    IEditor* editor = clGetManager()->FindEditor(real);
    if (editor == nullptr) {
        editor = clGetManager()->OpenFile(real);
    }
    if (editor == nullptr || line > editor->GetCtrl()->GetLineCount()) {
        why = "The file has no such line.";
        return nullptr;
    }
    // The whole word, not a part of a longer one
    const wxString& name = request.args[2];
    const wxString text = editor->GetCtrl()->GetLine(static_cast<int>(line - 1));
    if (const size_t at = FindWord(text, name); at != wxString::npos) {
        position = editor->PosFromLine(static_cast<int>(line - 1)) +
                   static_cast<int>(text.Left(at).ToStdString(wxConvUTF8).length());
        return editor;
    }
    wxString lines;
    for (int i = 0; !name.empty() && i < editor->GetCtrl()->GetLineCount() && lines.length() < 60; ++i) {
        if (FindWord(editor->GetCtrl()->GetLine(i), name) != wxString::npos) {
            lines << " " << i + 1;
        }
    }
    why = "The name \"" + name + "\" is not on line " + (wxString() << line) +
          (lines.empty() ? wxString(" and not in this file.") : ". It is on:" + lines);
    return nullptr;
}

std::optional<AgentTools::Reply> AgentTools::DoReferences(const Request& request)
{
    SameEditor same;
    int position = 0;
    wxString why;
    IEditor* editor = OpenPlace(request, position, why);
    if (editor == nullptr) {
        return Refuse(why);
    }
    const int number = AddLanguageJob(request);
    const auto server = LSP::Manager::GetInstance().GetServerForEditor(*editor);
    const bool sent =
        server && server->RequestReferences(*editor, position, [this, number](std::optional<LSPEvent> event) {
            const wxString text = event ? ListPlaces(event->GetLocations()) : wxString();
            Finish(number, {true, text.empty() ? wxString("No references were found.") : text});
        });
    return sent ? std::nullopt : NoLanguageServer(number);
}

std::optional<AgentTools::Reply> AgentTools::DoRenameSymbol(const Request& request)
{
    static const wxRegEx kName("^[[:alpha:]_][[:alnum:]_]*$");
    if (request.args.size() != 4 || !kName.Matches(request.args[3])) {
        return Refuse("Use: codelite-tools rename-symbol <file>:<line> <old name> <new name>");
    }
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    for (const IEditor* editor : editors) {
        if (editor->IsEditorModified()) {
            return Refuse("The user has unsaved changes in " + editor->GetFileName().GetFullName() +
                          ". Ask the user to save first.");
        }
    }
    SameEditor same;
    int position = 0;
    wxString why;
    IEditor* editor = OpenPlace(request, position, why);
    if (editor == nullptr) {
        return Refuse(why);
    }
    const int number = AddLanguageJob(request);
    const auto server = LSP::Manager::GetInstance().GetServerForEditor(*editor);
    m_jobs[number].what = request.args[2];
    const auto done = [this, number](std::optional<LSPEvent> event) {
        // Later: the server object called us, and the changes send new messages to it
        CallAfter([this, number, event]() { ApplyRename(number, event); });
    };
    return server && server->RequestRename(*editor, position, request.args[3], done) ? std::nullopt
                                                                                     : NoLanguageServer(number);
}

void AgentTools::ApplyRename(int number, const std::optional<LSPEvent>& event)
{
    const auto job = m_jobs.find(number);
    if (job == m_jobs.end() || job->second.done) {
        return; // too late, or stopped
    }
    if (!event || event->GetChanges().empty()) {
        Finish(number, Refuse("Not renamed. " + (event ? event->GetMessage() : wxString())));
        return;
    }
    const IEditor* asked = clGetManager()->FindEditor(event->GetFileName());
    if (asked == nullptr || asked->GetModificationCount() != event->GetModificationCount()) {
        Finish(number, Refuse("Not renamed: the file changed in the meantime. Try it once more."));
        return;
    }
    std::set<wxString> files;
    for (const auto& change : event->GetChanges()) {
        wxString real;
        if (change.kind != LSP::WorkspaceEditChange::Kind::kEdit || !m_manager->ResolveInside(change.path, {}, real)) {
            Finish(number, Refuse("Not renamed: it would change a file outside the permitted folders: " + change.path));
            return;
        }
        files.insert(real);
    }
    SameEditor same;
    wxString why;
    if (!LSP::Manager::GetInstance().ApplyEdits(event->GetChanges(), false, &why)) {
        Finish(number, Refuse("The rename did not work completely: " + why + ". Look at the files with git diff."));
        return;
    }
    wxString text = "Renamed and saved in:\n";
    for (const wxString& file : files) {
        if (IEditor* editor = clGetManager()->FindEditor(file); editor != nullptr && editor->IsEditorModified()) {
            editor->Save();
        }
        text << file << "\n";
    }
    // The language server can miss files that it does not know yet
    const wxString left = FindInProject(job->second.what);
    if (left.empty()) {
        text << "The old name is nowhere else in the project. Build to check it.\n";
    } else {
        text << "The old name is still in these places. It can be something else, a comment, or a file that the "
                "language "
                "server does not know yet. Then rename it there too, with the place where it is defined:\n"
             << left;
    }
    Finish(number, {true, text});
}

std::optional<AgentTools::Reply> AgentTools::DoProjectFile(const Request& request)
{
    if (!clCxxWorkspaceST::Get()->IsOpen()) {
        return Refuse("A folder that is open as a project needs no list of files: every file in it belongs to it.");
    }
    const wxString what = request.args.size() > 1 ? request.args[1] : wxString();
    wxString real;
    if ((what != "add" && what != "remove") || request.args.size() < 3 ||
        !m_manager->ResolveInside(request.args[2], request.folder, real) || !wxFileName::FileExists(real)) {
        return Refuse("Use: codelite-tools project-file add|remove <file> [virtual folder, for example src]. The file "
                      "has to exist in a permitted folder.");
    }
    const ProjectPtr project = clCxxWorkspaceST::Get()->GetActiveProject();
    if (!project) {
        return Refuse("There is no active project.");
    }
    wxString in_project;
    const bool known = project->IsFileExist(real, in_project);
    wxString virtual_folder = request.args.size() > 3 ? request.args[3] : wxString();
    // The one of a neighbour is the best guess
    wxString first;
    for (const auto& file : project->GetFilesAsVector()) {
        if (file->GetFilename() == real) {
            virtual_folder = file->GetVirtualFolder();
            break;
        }
        const wxString folder = file->GetVirtualFolder();
        if (virtual_folder.empty() && wxFileName(file->GetFilename()).GetPath() == wxFileName(real).GetPath()) {
            first = folder;
        }
    }
    if (virtual_folder.empty()) {
        virtual_folder = first.empty() ? wxString("src") : first;
    }
    wxString full = virtual_folder;
    if (!full.StartsWith(project->GetName() + ":")) {
        full = project->GetName() + ":" + full;
    }
    full.Replace("/", ":");
    wxString why;
    bool ok = false;
    if (what == "add") {
        if (known) {
            return Reply{true, "It is already in the project."};
        }
        clCxxWorkspaceST::Get()->CreateVirtualDirectory(full, why, true); // it can be there already
        why.clear();
        ok = clCxxWorkspaceST::Get()->AddNewFile(full, real, why);
    } else {
        ok = clCxxWorkspaceST::Get()->RemoveFile(full, real, why);
    }
    if (!ok) {
        return Refuse("It did not work: " + why);
    }
    // Without names: the Git plugin runs "git add" for them, and the AI may not change the repository
    clCommandEvent files_changed(what == "add" ? wxEVT_PROJ_FILE_ADDED : wxEVT_PROJ_FILE_REMOVED);
    files_changed.SetString(project->GetName());
    EventNotifier::Get()->AddPendingEvent(files_changed);
    // Shows the tree again. "Reload Workspace" would close the project, and that ends the agent
    clCommandEvent tree_changed(wxEVT_PROJ_ADDED);
    tree_changed.SetString(project->GetName());
    EventNotifier::Get()->AddPendingEvent(tree_changed);
    return Reply{true, (what == "add" ? "Added to " : "Removed (the file itself is still there) from ") + full};
}

// ---------------------------------------------------------------------------
// Only after a question
// ---------------------------------------------------------------------------

std::optional<AgentTools::Reply> AgentTools::DoShortcut(const Request& request)
{
    auto* keyboard = clKeyboardManager::Get();
    MenuItemDataMap_t all;
    keyboard->GetAllAccelerators(all);
    wxString name = request.args.size() > 1 ? request.args[1] : wxString();
    name.StartsWith("do ", &name); // as it is written in the reference
    const std::string short_name = name.ToStdString(wxConvUTF8);
    wxString id =
        m_commands.contains(short_name) ? wxString::FromUTF8(m_commands[short_name].get<std::string>()) : name;
    if (!all.count(id)) {
        for (const auto& [other, item] : all) {
            if (item.action.CmpNoCase(name) == 0) {
                id = other;
            }
        }
    }
    if (!all.count(id) || request.args.size() > 3) {
        return Refuse("Use: codelite-tools shortcut <command> [key, for example Ctrl-Alt-B, or none]. The names of the "
                      "commands are in your reference file (part Menus).");
    }
    MenuItemData& item = all[id];
    const wxString before = item.GetShortcutsDisplayString();
    if (request.args.size() < 3) {
        return Reply{true, item.action + ": " + (before.empty() ? wxString("no key") : before)};
    }
    wxString shown;
    clKeyboardShortcut::Vec_t keys;
    if (request.args[2] != "none") {
        wxString text = request.args[2];
        text.Replace("+", "-");
        const clKeyboardShortcut key(text);
        if (!key.IsOk() || !clCommandRunner::IsUsableShortcut(key)) {
            return Refuse("This key is not possible. Examples: Ctrl-Alt-B, F9, \"Ctrl-K Ctrl-B\"");
        }
        keys.push_back(key);
        shown = key.DisplayString();
        for (auto& [other, other_item] : all) {
            if (other != id && other_item.HasClashingShortcut(key)) {
                shown << "\n" << _("This key is taken away from: ") << other_item.action;
                other_item.RemoveClashingShortcuts(key);
            }
        }
    }
    AgentQuestion question;
    question.title = _("The AI wants to change a keyboard shortcut");
    question.text = _("Change this shortcut?");
    question.code = item.action + "\n" + _("Now:") + " " + (before.empty() ? wxString("-") : before) + "\n" +
                    _("New:") + " " + (shown.empty() ? wxString("-") : shown);
    question.yes = _("Change");
    wxString why;
    if (!Ask(request, question, why)) {
        return Refuse(why);
    }
    item.SetShortcuts(keys);
    keyboard->SetAccelerators(all);
    return Reply{true, "Changed: " + item.action + ": " + (shown.empty() ? wxString("no key") : shown)};
}

std::optional<AgentTools::Reply> AgentTools::DoKeymap(const Request& request)
{
    auto* keyboard = clKeyboardManager::Get();
    const wxString name = JoinFrom(request.args, 1);
    wxString names;
    for (const wxString& preset : clKeyboardManager::GetKeymapPresets()) {
        names << (names.empty() ? "" : ", ") << preset;
        if (name.empty() || preset.CmpNoCase(name) != 0) {
            continue;
        }
        AgentQuestion question;
        question.title = _("The AI wants to change the keyboard shortcuts");
        question.text = keyboard->HasOwnShortcuts()
                            ? _("Use the shortcuts of this program? The shortcuts that you changed yourself are lost.")
                            : _("Use the shortcuts of this program?");
        question.code = keyboard->GetActiveKeymap() + " > " + preset;
        question.yes = _("Change");
        wxString why;
        if (!Ask(request, question, why)) {
            return Refuse(why);
        }
        MenuItemDataMap_t all;
        keyboard->GetAllAccelerators(all);
        keyboard->SetAccelerators(keyboard->GetKeymapPresetAccelerators(preset, all), preset);
        return Reply{true, "The shortcuts are now those of " + preset};
    }
    return Reply{name.empty(), "now: " + keyboard->GetActiveKeymap() + ", possible: " + names};
}

std::optional<AgentTools::Reply> AgentTools::DoCodeFont(const Request& request)
{
    auto& colours = ColoursAndFontsManager::Get();
    wxFont font = colours.GetGlobalFont();
    if (!font.IsOk()) {
        font = FontUtils::GetDefaultMonospacedFont();
    }
    constexpr long kMinSize = 6;
    constexpr long kMaxSize = 40;
    long size = 0;
    const bool has_size = request.args.size() > 1 && request.args[1].ToLong(&size);
    if (has_size && (size < kMinSize || size > kMaxSize)) {
        return Refuse("The size must be from 6 to 40.");
    }
    const wxString name = JoinFrom(request.args, has_size ? 2 : 1);
    if (!name.empty()) {
        const wxArrayString names = wxFontEnumerator::GetFacenames(wxFONTENCODING_SYSTEM, true);
        const int where = names.Index(name, false);
        if (where == wxNOT_FOUND) {
            return Refuse("There is no such font with a fixed width. Possible: " + wxJoin(names, ',', 0));
        }
        font.SetFaceName(names[where]);
    }
    if (has_size) {
        font.SetPointSize(size);
    }
    const bool changed = has_size || !name.empty();
    if (changed) {
        colours.SetGlobalFont(font);
        colours.Save();
    }
    return Reply{true, wxString(changed ? "Now: " : "") << font.GetFaceName() << " " << font.GetPointSize()};
}

std::optional<AgentTools::Reply> AgentTools::DoPlugin(const Request& request)
{
    auto* access = clSettingsAccess::Get();
    const auto plugins = access != nullptr ? access->ListPlugins() : std::vector<clSettingsAccess::Plugin>();
    if (request.args.size() < 2) {
        wxString text;
        for (const auto& plugin : plugins) {
            text << plugin.name << ": " << (plugin.enabled ? "on" : "off") << "  " << plugin.description << "\n";
        }
        return Reply{true, text};
    }
    // Names can have spaces
    const wxString value = request.args.Last();
    const wxString name = JoinFrom(request.args, 1).BeforeLast(' ');
    const auto plugin = std::ranges::find(plugins, name, &clSettingsAccess::Plugin::name);
    if (plugin == plugins.end() || (value != "on" && value != "off")) {
        return Refuse("Use: codelite-tools plugin <name> on|off. The names: codelite-tools plugin");
    }
    if (name == "AgentHost") {
        return Refuse("Only the user can switch the plugin of the AI on or off: Tools > Manage Plugins.");
    }
    if (plugin->enabled == (value == "on")) {
        return Reply{true, "It is already " + value + "."};
    }
    AgentQuestion question;
    question.title = _("The AI wants to change a plugin");
    question.text = value == "on" ? _("Switch this plugin on? It takes effect after a restart of CodeLite.")
                                  : _("Switch this plugin off? It takes effect after a restart of CodeLite.");
    question.code = name + "\n" + plugin->description;
    question.yes = value == "on" ? _("Switch On") : _("Switch Off");
    wxString why;
    if (!Ask(request, question, why)) {
        return Refuse(why);
    }
    access->EnablePlugin(name, value == "on");
    return Reply{true, "Saved. It takes effect after a restart of CodeLite. The user does that."};
}
