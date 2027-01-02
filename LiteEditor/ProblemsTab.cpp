#include "ProblemsTab.hpp"

#include "AsyncProcess/asyncprocess.h"
#include "BuildTab.hpp"
#include "Keyboard/clKeyboardManager.h"
#include "LSP/LSPManager.hpp"
#include "Platform/Platform.hpp"
#include "Problems/ErrorText.hpp"
#include "Problems/RunErrors.hpp"
#include "RunDebugManager.h"
#include "Rust/clCargoProject.hpp"
#include "StringUtils.h"
#include "Theme/clTheme.hpp"
#include "aui/clAuiToolBarArt.h"
#include "bitmap_loader.h"
#include "clStatusBar.h"
#include "clStrings.h"
#include "clSystemPackages.hpp"
#include "clThemedListCtrl.h"
#include "clWorkspaceManager.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "fileextmanager.h"
#include "fileutils.h"
#include "frame.h"
#include "globals.h"
#include "imanager.h"
#include "manager.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <wx/app.h>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/regex.h>
#include <wx/sizer.h>
#include <wx/srchctrl.h>
#include <wx/tokenzr.h>
#include <wx/wupdlock.h>
#include <wx/xrc/xmlres.h>

namespace
{
/// More rows make the list slow, and nobody reads them
constexpr size_t kMaxRows = 1000;

enum BitmapIndex { ERROR_BITMAP, WARNING_BITMAP, HINT_BITMAP };

struct KindInfo {
    wxString label;
    int bitmap;
};

KindInfo GetKindInfo(Problem::Kind kind)
{
    switch (kind) {
    case Problem::Kind::ERROR_KIND:
        return {_("Error"), ERROR_BITMAP};
    case Problem::Kind::WARNING:
        return {_("Warning"), WARNING_BITMAP};
    default:
        return {_("Hint"), HINT_BITMAP};
    }
}

wxString GetActiveFile()
{
    IEditor* editor = clGetManager()->GetActiveEditor();
    return editor ? editor->GetRemotePathOrLocal() : wxString();
}

LSP::Range MakeRange(int line, int column)
{
    const LSP::Position position{line, std::max(column, 0)};
    return LSP::Range{position, position};
}
} // namespace

ProblemsTab::ProblemsTab(wxWindow* parent, BuildTab* build_tab)
    : wxPanel(parent)
    , m_buildTab(build_tab)
{
    SetSizer(new wxBoxSizer(wxVERTICAL));
    LoadBitmaps();
    CreateToolBar();

    m_filter = new wxSearchCtrl(this, wxID_ANY);
    m_filter->SetHint(_("Filter by text or by file"));
    m_filter->ShowCancelButton(true);
    m_filter->Bind(wxEVT_TEXT, [this](wxCommandEvent& event) {
        event.Skip();
        ScheduleUpdate();
    });

    auto top_sizer = new wxBoxSizer(wxHORIZONTAL);
    top_sizer->Add(m_toolbar, 0, wxALIGN_CENTER_VERTICAL);
    top_sizer->Add(m_filter, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, FromDIP(5));
    GetSizer()->Add(top_sizer, 0, wxEXPAND);

    m_list = new clThemedListCtrl(this);
    m_list->SetBitmaps(&m_bitmaps);
    m_list->AppendIconTextColumn(_("Type"));
    // The place comes first and is highlighted: it is what the eye looks for
    m_list->AppendTextColumn(_("Place"));
    m_list->AppendTextColumn(_("Message"));
    m_list->AppendTextColumn(_("From"));
    m_list->SetShowHeader(true);
    GetSizer()->Add(m_list, 1, wxEXPAND);

    m_list->Bind(wxEVT_LEFT_UP, &ProblemsTab::OnLeftUp, this);
    m_list->Bind(wxEVT_DATAVIEW_ITEM_ACTIVATED, [this](wxDataViewEvent&) { OpenSelectedProblem(); });
    m_list->Bind(wxEVT_DATAVIEW_ITEM_CONTEXT_MENU, [this](wxDataViewEvent&) { ShowItemMenu(); });

    auto notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_LSP_SET_DIAGNOSTICS, &ProblemsTab::OnSetDiagnostics, this);
    notifier->Bind(wxEVT_LSP_CLEAR_DIAGNOSTICS, &ProblemsTab::OnClearDiagnostics, this);
    notifier->Bind(wxEVT_FILE_CLOSED, &ProblemsTab::OnFileClosed, this);
    notifier->Bind(wxEVT_BUILD_STARTED, &ProblemsTab::OnBuildStarted, this);
    notifier->Bind(wxEVT_BUILD_ENDED, &ProblemsTab::OnBuildEnded, this);
    notifier->Bind(wxEVT_RUN_OUTPUT_CHANGED, &ProblemsTab::OnRunOutputChanged, this);
    notifier->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &ProblemsTab::OnActiveEditorChanged, this);
    notifier->Bind(wxEVT_WORKSPACE_CLOSED, &ProblemsTab::OnWorkspaceClosed, this);
    notifier->Bind(wxEVT_SYS_COLOURS_CHANGED, &ProblemsTab::OnThemeChanged, this);
    wxTheApp->Bind(wxEVT_MENU, &ProblemsTab::OnShowProblems, this, XRCID("problems_pane"));
    wxTheApp->Bind(wxEVT_MENU, &ProblemsTab::OnCheckMyCode, this, XRCID("check_my_code"));
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &ProblemsTab::OnCheckOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_STDERR, &ProblemsTab::OnCheckOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &ProblemsTab::OnCheckEnded, this);
    clKeyboardManager::Get()->AddAccelerator(_("Code"), {{"check_my_code", _("Check My Code")}});
    UpdateList();
}

ProblemsTab::~ProblemsTab()
{
    auto notifier = EventNotifier::Get();
    notifier->Unbind(wxEVT_LSP_SET_DIAGNOSTICS, &ProblemsTab::OnSetDiagnostics, this);
    notifier->Unbind(wxEVT_LSP_CLEAR_DIAGNOSTICS, &ProblemsTab::OnClearDiagnostics, this);
    notifier->Unbind(wxEVT_FILE_CLOSED, &ProblemsTab::OnFileClosed, this);
    notifier->Unbind(wxEVT_BUILD_STARTED, &ProblemsTab::OnBuildStarted, this);
    notifier->Unbind(wxEVT_BUILD_ENDED, &ProblemsTab::OnBuildEnded, this);
    notifier->Unbind(wxEVT_RUN_OUTPUT_CHANGED, &ProblemsTab::OnRunOutputChanged, this);
    notifier->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &ProblemsTab::OnActiveEditorChanged, this);
    notifier->Unbind(wxEVT_WORKSPACE_CLOSED, &ProblemsTab::OnWorkspaceClosed, this);
    notifier->Unbind(wxEVT_SYS_COLOURS_CHANGED, &ProblemsTab::OnThemeChanged, this);
    wxTheApp->Unbind(wxEVT_MENU, &ProblemsTab::OnShowProblems, this, XRCID("problems_pane"));
    wxTheApp->Unbind(wxEVT_MENU, &ProblemsTab::OnCheckMyCode, this, XRCID("check_my_code"));
    if (m_checkProcess) {
        m_checkProcess->Detach();
        wxDELETE(m_checkProcess);
    }
}

void ProblemsTab::LoadBitmaps()
{
    auto images = clGetManager()->GetStdIcons();
    m_bitmaps = {images->LoadBitmap("error"), images->LoadBitmap("warning"), images->LoadBitmap("info")};
}

void ProblemsTab::CreateToolBar()
{
    m_toolbar = new wxAuiToolBar(this,
                                 wxID_ANY,
                                 wxDefaultPosition,
                                 wxDefaultSize,
                                 wxAUI_TB_HORZ_TEXT | wxAUI_TB_PLAIN_BACKGROUND | wxAUI_TB_NO_AUTORESIZE);
    m_toolbar->SetArtProvider(new clAuiToolBarArt());

    auto add_toggle =
        [this](const char* id, const wxString& label, const wxBitmap& bitmap, const wxString& help, bool* value) {
            clAuiToolBarArt::AddTool(m_toolbar, XRCID(id), label, bitmap, help, wxITEM_CHECK);
            m_toolbar->ToggleTool(XRCID(id), *value);
            m_toolbar->Bind(
                wxEVT_TOOL,
                [this, value](wxCommandEvent& event) {
                    *value = event.IsChecked();
                    ScheduleUpdate();
                },
                XRCID(id));
        };
    add_toggle("problems_errors", _("Errors"), m_bitmaps[ERROR_BITMAP], _("Show the errors"), &m_showErrors);
    add_toggle("problems_warnings", _("Warnings"), m_bitmaps[WARNING_BITMAP], _("Show the warnings"), &m_showWarnings);
    add_toggle("problems_hints", _("Hints"), m_bitmaps[HINT_BITMAP], _("Show the hints"), &m_showHints);
    add_toggle("problems_current_file",
               _("This file only"),
               clGetManager()->GetStdIcons()->LoadBitmap("filter"),
               _("Show only the problems of the current file"),
               &m_onlyCurrentFile);
    m_toolbar->Realize();
}

void ProblemsTab::OnSetDiagnostics(LSPEvent& event)
{
    event.Skip();
    if (!event.GetServerName().empty()) {
        // One of the servers was stopped: its problems are not fixed
        m_model.ForgetLive(event.GetFileName());
    }
    m_model.SetLive(event.GetFileName(), event.GetDiagnostics());
    ScheduleUpdate();
}

void ProblemsTab::OnClearDiagnostics(LSPEvent& event)
{
    event.Skip();
    if (event.GetFileName().empty()) {
        m_model.ForgetLive();
    } else if (!event.GetServerName().empty() || !clGetManager()->FindEditor(event.GetFileName())) {
        // The server was stopped or the file was closed, its errors are still there
        m_model.ForgetLive(event.GetFileName());
    } else {
        m_model.ClearLive(event.GetFileName());
    }
    ScheduleUpdate();
}

void ProblemsTab::OnFileClosed(clCommandEvent& event)
{
    event.Skip();
    // Do not wait for the server: it may be down
    m_model.ForgetLive(event.GetFileName());
    ScheduleUpdate();
}

void ProblemsTab::OnBuildStarted(clBuildEvent& event)
{
    event.Skip();
    m_model.SetBuild({});
    m_model.SetRun({});
    LSP::Manager::GetInstance().SetBuildProblems({});
    ScheduleUpdate();
}

void ProblemsTab::OnBuildEnded(clBuildEvent& event)
{
    event.Skip();
    // All the lines of the log: the lines around an error say more about it
    std::vector<std::string> lines;
    for (const wxString& line : ::wxStringTokenize(m_buildTab->GetBuildOutput(), "\n", wxTOKEN_RET_EMPTY_ALL)) {
        wxString text;
        StringUtils::StripTerminalColouring(line, text);
        text.Trim();
        lines.push_back(text.ToStdString(wxConvUTF8));
    }

    const auto full_path = [](const wxString& path, const wxString& build_dir) {
        wxFileName filename(path);
        if (!build_dir.empty() && filename.IsRelative()) {
            filename.MakeAbsolute(build_dir);
        }
        // The same path as the live problems: links are followed. A remote file does not exist here
        return filename.FileExists() ? FileUtils::RealPath(filename.GetFullPath()) : path;
    };

    std::map<size_t, Problem> by_line;
    std::map<wxString, std::vector<LSP::Manager::BuildProblem>> underlines;
    const auto underline = [&underlines](const Problem& problem, const ErrorText::BuildExplanation& explained) {
        wxString content;
        if (problem.GetLine() < 0 || !wxFileName::FileExists(problem.path) ||
            wxFileName::GetSize(problem.path) > 1024 * 1024 || !FileUtils::ReadFileContent(problem.path, content)) {
            return;
        }
        const wxArrayString file_lines = ::wxStringTokenize(content, "\n", wxTOKEN_RET_EMPTY_ALL);
        if (problem.GetLine() >= static_cast<int>(file_lines.size())) {
            return;
        }
        LSP::Manager::BuildProblem build_problem;
        build_problem.line_text = file_lines[problem.GetLine()];
        build_problem.line_text.Trim().Trim(false);
        ProblemCard& card = build_problem.card;
        card.is_error = problem.kind == Problem::Kind::ERROR_KIND;
        card.place.path = problem.path;
        card.place.line = problem.GetLine() + 1;
        card.place.column = problem.no_column ? 0 : problem.range.GetStart().GetCharacter() + 1;
        card.message = problem.message;
        card.hint = problem.hint;
        card.full = wxString::FromUTF8(explained.full);
        for (const auto& step : explained.steps) {
            ProblemPlace place;
            place.path = wxString::FromUTF8(step.file);
            place.line = step.line;
            place.column = step.column;
            place.text = wxString::FromUTF8(ErrorText::ShortTypeNames(step.text));
            // The place of the card is not said twice
            if (place.line != card.place.line ||
                wxFileName(place.path).GetFullName() != wxFileName(card.place.path).GetFullName()) {
                card.steps.push_back(std::move(place));
            }
        }
        underlines[problem.path].push_back(std::move(build_problem));
    };

    for (const auto& [index, info] : m_buildTab->GetLineInfo()) {
        const auto& match = info->match_pattern;
        if (match.sev != Compiler::kSevError && match.sev != Compiler::kSevWarning) {
            continue;
        }
        wxString text;
        StringUtils::StripTerminalColouring(info->message, text);
        if (ProblemsModel::IsBuildNote(text)) {
            continue;
        }

        Problem problem;
        problem.kind = match.sev == Compiler::kSevError ? Problem::Kind::ERROR_KIND : Problem::Kind::WARNING;
        problem.origin = Problem::Origin::BUILD;
        problem.path = full_path(match.file_path, info->root_dir);
        // The compilers count from 1
        problem.range = MakeRange(match.line_number > 0 ? match.line_number - 1 : -1, match.column - 1);
        problem.no_column = match.column <= 0;
        const std::string message = ProblemsModel::GetBuildMessage(text).ToStdString(wxConvUTF8);
        problem.message = wxString::FromUTF8(ErrorText::CleanMessage(message));
        problem.hint = wxString::FromUTF8(ErrorText::PlainHint({}, message, {}));
        problem.source = _("Build log");
        problem.build_dir = info->root_dir;
        problem.project = info->project_name;

        const auto explained = ErrorText::ExplainBuildError(lines, index);
        if (explained.place.line > 0) {
            // The error is in a file of a library: show the line of the user that leads to it
            problem.path = full_path(wxString::FromUTF8(explained.place.file), info->root_dir);
            problem.range = MakeRange(explained.place.line - 1, explained.place.column - 1);
            problem.no_column = explained.place.column <= 0;
            problem.message = wxString::FromUTF8(explained.message);
            problem.hint = wxString::FromUTF8(explained.hint);
            underline(problem, explained);
        }
        by_line[index] = std::move(problem);
    }

    // The linker does not use the patterns of the compiler
    for (size_t index = 0; index < lines.size(); ++index) {
        const auto explained = ErrorText::ExplainLinkerError(lines, index);
        if (explained.message.empty()) {
            continue;
        }
        const auto known = by_line.find(index);
        Problem problem = known != by_line.end() ? known->second : Problem{};
        problem.kind = Problem::Kind::ERROR_KIND;
        problem.origin = Problem::Origin::BUILD;
        problem.source = _("Linker");
        problem.message = wxString::FromUTF8(explained.message);
        problem.hint.clear();
        problem.symbol = wxString::FromUTF8(explained.symbol);
        problem.class_name = wxString::FromUTF8(explained.class_name);
        problem.library = wxString::FromUTF8(explained.library);
        if (known == by_line.end()) {
            problem.path.clear();
            problem.range = MakeRange(-1, 0);
        }
        if (explained.place.line > 0) {
            problem.path = full_path(wxString::FromUTF8(explained.place.file), problem.build_dir);
            problem.range = MakeRange(explained.place.line - 1, 0);
        } else if (known == by_line.end()) {
            FindPlace(problem);
        }
        problem.no_column = true;
        underline(problem, explained);
        by_line[index] = std::move(problem);
    }

    std::vector<Problem> problems;
    problems.reserve(by_line.size());
    for (auto& [_, problem] : by_line) {
        problems.push_back(std::move(problem));
    }
    m_model.SetBuild(std::move(problems));
    LSP::Manager::GetInstance().SetBuildProblems(std::move(underlines));
    ScheduleUpdate();
}

void ProblemsTab::FindPlace(Problem& problem) const
{
    if (problem.class_name.empty()) {
        return;
    }
    // The files of the project, or of the folder of the current file
    wxArrayString files;
    if (auto workspace = clWorkspaceManager::Get().GetWorkspace()) {
        workspace->GetWorkspaceFiles(files);
    } else if (IEditor* editor = clGetManager()->GetActiveEditor()) {
        wxDir::GetAllFiles(editor->GetFileName().GetPath(), &files, wxEmptyString, wxDIR_FILES);
    }

    wxString name = problem.class_name;
    name = name.AfterLast(':');
    if (name.empty()) {
        name = problem.class_name;
    }
    const bool is_template = problem.symbol.Contains("<");
    const bool is_class = problem.symbol.StartsWith("vtable for ") || problem.symbol.StartsWith("typeinfo for ");
    wxRegEx definition;
    const wxString word = "([^A-Za-z0-9_]|$)";
    if (is_class) {
        definition.Compile("^[ \t]*(class|struct)[ \t]+" + name + "([ \t]*(:[^:]|\\{|final|$))", wxRE_ADVANCED);
    } else {
        definition.Compile("(^|[^A-Za-z0-9_.>])" + name + "[ \t]*\\(", wxRE_ADVANCED);
    }
    if (!definition.IsValid()) {
        return;
    }

    constexpr size_t kMaxFiles = 500;
    size_t count = 0;
    for (const wxString& file : files) {
        const auto type = FileExtManager::GetType(file);
        const bool is_source = type == FileExtManager::TypeSourceC || type == FileExtManager::TypeSourceCpp;
        if (!is_source && type != FileExtManager::TypeHeader) {
            continue;
        }
        // The body of a template is in a source file, a class and a declaration are mostly in a header
        if (is_template && !is_source) {
            continue;
        }
        wxString content;
        if (++count > kMaxFiles || wxFileName::GetSize(file) > 512 * 1024 ||
            !FileUtils::ReadFileContent(file, content)) {
            continue;
        }
        const wxArrayString file_lines = ::wxStringTokenize(content, "\n", wxTOKEN_RET_EMPTY_ALL);
        for (size_t i = 0; i < file_lines.size(); ++i) {
            if (definition.Matches(file_lines[i])) {
                problem.path = FileUtils::RealPath(file);
                problem.range = MakeRange(static_cast<int>(i), 0);
                return;
            }
        }
    }
}

void ProblemsTab::OnCheckMyCode(wxCommandEvent& event)
{
    wxUnusedVar(event);
    IEditor* editor = clGetManager()->GetActiveEditor();
    const auto type = editor ? FileExtManager::GetType(editor->GetFileName().GetFullName()) : FileExtManager::TypeOther;
    if (!editor || editor->IsRemoteFile() ||
        (type != FileExtManager::TypeSourceC && type != FileExtManager::TypeSourceCpp &&
         type != FileExtManager::TypeHeader)) {
        clGetManager()->SetStatusMessage(_("Check My Code works with C and C++ files"), 5);
        return;
    }
    if (m_checkProcess) {
        clGetManager()->SetStatusMessage(_("The check is still running"), 5);
        return;
    }
    wxArrayString names;
    names.Add("clang-tidy");
    for (int version = 22; version >= 14; --version) {
        names.Add(wxString::Format("clang-tidy-%d", version));
    }
    const wxString program = ThePlatform->AnyWhich(names).value_or(wxString());
    if (program.empty()) {
        ::wxMessageBox(_("Check My Code needs the program clang-tidy, and it is not installed.") + "\n\n" +
                           clSystemPackages::GetInstallHint({"clang-tidy"}),
                       "CodeLite",
                       wxICON_INFORMATION | wxOK,
                       clMainFrame::Get());
        return;
    }
    if (!editor->Save()) {
        return;
    }

    m_checkFile = editor->GetFileName().GetFullPath();
    wxArrayString command;
    command.Add(program);
    command.Add("--quiet");
    command.Add("--checks=-*,clang-analyzer-*,bugprone-*,-bugprone-easily-swappable-parameters,"
                "-bugprone-narrowing-conversions,-bugprone-reserved-identifier,misc-redundant-expression");
    // With the flags of the project when it has them, else as a single file
    wxString database;
    wxFileName folder = wxFileName::DirName(editor->GetFileName().GetPath());
    while (database.empty() && folder.GetDirCount() > 0) {
        for (const char* sub : {"", "/build", "/.build"}) {
            if (wxFileName::FileExists(folder.GetPath() + sub + "/compile_commands.json")) {
                database = folder.GetPath() + sub;
                break;
            }
        }
        folder.RemoveLastDir();
    }
    if (!database.empty()) {
        command.Add("-p");
        command.Add(database);
        command.Add(m_checkFile);
    } else {
        command.Add(m_checkFile);
        command.Add("--");
        if (type == FileExtManager::TypeSourceC) {
            command.Add("-std=c17");
        } else {
            command.Add("-xc++");
            command.Add("-std=c++20");
        }
    }

    m_checkOutput.clear();
    m_checkProcess = ::CreateAsyncProcess(this, command, IProcessCreateDefault, wxFileName(m_checkFile).GetPath());
    if (!m_checkProcess) {
        clGetManager()->SetStatusMessage(_("Could not start clang-tidy"), 5);
        return;
    }
    clGetManager()->SetStatusMessage(_("Checking your code. This can take a minute..."), 3);
    ManagerST::Get()->ShowOutputPane(PROBLEMS_TAB, true, false);
}

void ProblemsTab::OnCheckOutput(clProcessEvent& event) { m_checkOutput << event.GetOutput(); }

void ProblemsTab::OnCheckEnded(clProcessEvent& event)
{
    wxUnusedVar(event);
    wxDELETE(m_checkProcess);

    wxString output;
    StringUtils::StripTerminalColouring(m_checkOutput, output);
    // "/path/a.cpp:3:7: warning: 'a' used after it was moved [bugprone-use-after-move]"
    static const wxRegEx re("^(.+):([0-9]+):([0-9]+): (warning|error): (.*) \\[([^]]+)\\]$", wxRE_ADVANCED);
    std::vector<Problem> problems;
    for (wxString line : ::wxStringTokenize(output, "\n", wxTOKEN_STRTOK)) {
        line.Trim();
        if (!re.Matches(line)) {
            continue;
        }
        long line_number = 0;
        long column = 0;
        re.GetMatch(line, 2).ToCLong(&line_number);
        re.GetMatch(line, 3).ToCLong(&column);
        Problem problem;
        problem.kind = re.GetMatch(line, 4) == "error" ? Problem::Kind::ERROR_KIND : Problem::Kind::WARNING;
        problem.origin = Problem::Origin::CHECK;
        problem.path = FileUtils::RealPath(re.GetMatch(line, 1));
        problem.range = MakeRange(line_number - 1, column - 1);
        problem.message = wxString::FromUTF8(ErrorText::CleanMessage(re.GetMatch(line, 5).ToStdString(wxConvUTF8)));
        problem.source = _("Check My Code");
        problems.push_back(std::move(problem));
    }
    const size_t count = problems.size();
    m_model.SetCheck(std::move(problems));
    ScheduleUpdate();
    if (count > 0) {
        clGetManager()->SetStatusMessage(wxString::Format(_("Check My Code found %zu problems"), count), 10);
    } else if (output.Contains("error:")) {
        clGetManager()->SetStatusMessage(_("Check My Code could not read the file"), 10);
    } else {
        clGetManager()->SetStatusMessage(_("Check My Code found nothing"), 10);
    }
}

void ProblemsTab::OnAddLibrary(const wxString& header)
{
    wxCommandEvent event{wxEVT_MENU, XRCID("add_library")};
    event.SetString(header);
    EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
}

void ProblemsTab::OnRunOutputChanged(clCommandEvent& event)
{
    event.Skip();
    std::vector<Problem> problems;
    for (const auto& error : RunErrors::Parse(event.GetString().ToStdString(wxConvUTF8))) {
        Problem problem;
        problem.origin = Problem::Origin::RUN;
        problem.path = wxString::FromUTF8(error.file);
        const auto& cargo = clCargoProject::Get().GetInfo();
        if (cargo && !wxIsAbsolutePath(problem.path)) {
            // Rust programs know their files from the folder of the project
            const wxString path = cargo->workspace_root + "/" + problem.path;
            if (wxFileName::FileExists(path)) {
                problem.path = FileUtils::RealPath(path);
            }
        }
        problem.range = MakeRange(error.line > 0 ? error.line - 1 : -1, error.column - 1);
        problem.message = wxString::FromUTF8(ErrorText::CleanMessage(error.message));
        problem.source = _("Last run");
        problems.push_back(std::move(problem));
    }
    m_model.SetRun(std::move(problems));
    ScheduleUpdate();
}

void ProblemsTab::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    if (m_onlyCurrentFile) {
        ScheduleUpdate();
    }
}

void ProblemsTab::OnWorkspaceClosed(clWorkspaceEvent& event)
{
    event.Skip();
    m_model.SetBuild({});
    m_model.SetRun({});
    m_model.SetCheck({});
    LSP::Manager::GetInstance().SetBuildProblems({});
    ScheduleUpdate();
}

void ProblemsTab::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    LoadBitmaps();
    m_toolbar->SetToolBitmap(XRCID("problems_errors"), m_bitmaps[ERROR_BITMAP]);
    m_toolbar->SetToolBitmap(XRCID("problems_warnings"), m_bitmaps[WARNING_BITMAP]);
    m_toolbar->SetToolBitmap(XRCID("problems_hints"), m_bitmaps[HINT_BITMAP]);
    m_toolbar->SetToolBitmap(XRCID("problems_current_file"), clGetManager()->GetStdIcons()->LoadBitmap("filter"));
    m_toolbar->Refresh();
}

void ProblemsTab::OnShowProblems(wxCommandEvent& event)
{
    wxUnusedVar(event);
    ManagerST::Get()->ShowOutputPane(PROBLEMS_TAB, true, false);
    m_list->CallAfter(&clThemedListCtrl::SetFocus);
}

void ProblemsTab::ScheduleUpdate()
{
    if (!m_updateScheduled) {
        m_updateScheduled = true;
        CallAfter(&ProblemsTab::UpdateList);
    }
}

bool ProblemsTab::IsVisible(const Problem& problem) const
{
    const bool show_kind = problem.kind == Problem::Kind::ERROR_KIND ? m_showErrors
                           : problem.kind == Problem::Kind::WARNING  ? m_showWarnings
                                                                     : m_showHints;
    if (!show_kind || (m_onlyCurrentFile && problem.path != GetActiveFile())) {
        return false;
    }
    const wxString filter = m_filter->GetValue().Lower();
    return filter.empty() || problem.message.Lower().Contains(filter) || problem.path.Lower().Contains(filter);
}

void ProblemsTab::UpdateCounts(const std::vector<Problem>& problems)
{
    int counts[] = {0, 0, 0};
    for (const Problem& problem : problems) {
        ++counts[GetKindInfo(problem.kind).bitmap];
    }
    // The number of errors, on the tab
    if (auto* book = dynamic_cast<Notebook*>(GetParent())) {
        clTabState state = book->GetTabState(this);
        if (state.count != counts[ERROR_BITMAP]) {
            state.count = counts[ERROR_BITMAP];
            book->SetTabState(this, state);
        }
    }
    // The main window creates this tab before its status bar
    if (auto* status_bar = clMainFrame::Get()->GetStatusBar()) {
        status_bar->SetProblems(counts[ERROR_BITMAP], counts[WARNING_BITMAP]);
    }

    const std::pair<const char*, wxString> labels[] = {
        {"problems_errors", _("Errors")}, {"problems_warnings", _("Warnings")}, {"problems_hints", _("Hints")}};
    bool changed = false;
    for (size_t i = 0; i < std::size(labels); ++i) {
        const wxString label = wxString() << labels[i].second << " (" << counts[i] << ")";
        if (m_toolbar->GetToolLabel(XRCID(labels[i].first)) != label) {
            m_toolbar->SetToolLabel(XRCID(labels[i].first), label);
            changed = true;
        }
    }
    if (changed) {
        m_toolbar->Realize();
        Layout();
        m_toolbar->Refresh();
    }
}

void ProblemsTab::UpdateList()
{
    m_updateScheduled = false;
    const std::vector<Problem> problems = m_model.GetProblems();
    UpdateCounts(problems);

    std::vector<Problem> rows;
    std::copy_if(problems.begin(), problems.end(), std::back_inserter(rows), [this](const Problem& problem) {
        return IsVisible(problem);
    });
    const bool is_truncated = rows.size() > kMaxRows;
    if (is_truncated) {
        rows.resize(kMaxRows);
    }
    if (rows == m_rows && !rows.empty()) {
        return;
    }

    // Two files with the same name are shown with their folder
    std::map<wxString, std::set<wxString>> paths_by_name;
    for (const Problem& problem : rows) {
        paths_by_name[wxFileName(problem.path).GetFullName()].insert(problem.path);
    }

    wxWindowUpdateLocker locker{m_list};
    const Problem* selected = GetSelectedProblem();
    const std::optional<Problem> old_selection = selected ? std::optional<Problem>(*selected) : std::nullopt;
    const wxTreeItemId first_item = m_list->GetFirstVisibleItem();
    const int first_row = first_item.IsOk() ? m_list->ItemToRow(wxDataViewItem(first_item.GetID())) : wxNOT_FOUND;
    std::optional<size_t> new_selection;
    m_rows = std::move(rows);
    m_list->DeleteAllItems();
    for (const Problem& problem : m_rows) {
        const KindInfo kind = GetKindInfo(problem.kind);
        wxString name = wxFileName(problem.path).GetFullName();
        if (paths_by_name[name].size() > 1) {
            const wxArrayString folders = wxFileName(problem.path).GetDirs();
            name = (folders.empty() ? wxString() : folders.Last()) + "/" + name;
        }
        wxVector<wxVariant> cols;
        cols.push_back(::MakeBitmapIndexText(kind.label, kind.bitmap));
        if (problem.GetLine() >= 0) {
            name << "   "
                 << wxString::FromUTF8(ErrorText::LineAndColumn(
                        problem.GetLine() + 1,
                        problem.no_column ||
                                (problem.origin == Problem::Origin::RUN && problem.range.GetStart().GetCharacter() == 0)
                            ? 0
                            : problem.range.GetStart().GetCharacter() + 1));
        }
        cols.push_back(name);
        wxString message = problem.message.BeforeFirst('\n');
        if (!problem.note.empty()) {
            message = problem.note + ":  " + message;
        }
        if (!problem.hint.empty()) {
            message << "     " << _("Try this: ") << problem.hint;
        }
        cols.push_back(message);
        cols.push_back(problem.source);
        const wxDataViewItem item = m_list->AppendItem(cols);
        if (problem.GetLine() >= 0) {
            m_list->SetItemTextColour(
                item, clTheme::Readable(clTheme::Get(clThemeColour::kLink), clTheme::Get(clThemeColour::kPanelBg)), 1);
            m_list->SetItemBold(item, true, 1);
        }
        // The line changes while the user types above the problem: use the nearest one with the same text
        if (old_selection && old_selection->path == problem.path && old_selection->message == problem.message &&
            old_selection->origin == problem.origin) {
            const auto distance = [&](size_t row) {
                return std::abs(m_rows[row].GetLine() - old_selection->GetLine());
            };
            const size_t row = m_list->GetItemCount() - 1;
            if (!new_selection || distance(row) < distance(*new_selection)) {
                new_selection = row;
            }
        }
    }
    if (new_selection) {
        m_list->SelectRow(*new_selection);
    }
    if (first_row > 0 && !m_rows.empty()) {
        // Stay at the same place of the list
        m_list->SetFirstVisibleRow(std::min<size_t>(first_row, m_rows.size() - 1));
    }

    wxString note;
    if (problems.empty()) {
        note = _("No problems were found");
    } else if (m_rows.empty()) {
        note = _("The filters hide all the problems");
    } else if (is_truncated) {
        note = wxString::Format(_("Only the first %d problems are shown"), static_cast<int>(kMaxRows));
    }
    if (!note.empty()) {
        wxVector<wxVariant> cols;
        cols.push_back(::MakeBitmapIndexText(wxEmptyString, wxNOT_FOUND));
        cols.push_back(wxString());
        cols.push_back(note);
        cols.push_back(wxString());
        m_list->AppendItem(cols);
    }
}

const Problem* ProblemsTab::GetSelectedProblem() const
{
    const int row = m_list->GetSelectedRow();
    return row >= 0 && row < static_cast<int>(m_rows.size()) ? &m_rows[row] : nullptr;
}

void ProblemsTab::OnLeftUp(wxMouseEvent& event)
{
    event.Skip();
    // The mouse button selected the row when it went down. A click below the last row must not open anything
    int flags = 0;
    int column = wxNOT_FOUND;
    const wxTreeItemId item = m_list->HitTest(event.GetPosition(), flags, column);
    if (item.IsOk() && m_list->ItemToRow(wxDataViewItem(item.GetID())) == m_list->GetSelectedRow()) {
        CallAfter(&ProblemsTab::OpenSelectedProblem);
    }
}

void ProblemsTab::OpenSelectedProblem()
{
    const Problem* selected = GetSelectedProblem();
    if (!selected) {
        return;
    }
    const Problem problem = *selected;
    if (!problem.library.empty() && problem.path.empty()) {
        OnAddLibrary(problem.library);
        return;
    }
    if (problem.path.empty() || problem.GetLine() < 0) {
        // For example an error of the linker
        if (problem.origin == Problem::Origin::BUILD) {
            ManagerST::Get()->ShowOutputPane(BUILD_WIN, true, false);
        }
        return;
    }

    if (problem.origin == Problem::Origin::BUILD) {
        // The plugins know the paths of some builds (remote builds, docker...)
        clBuildEvent click_event(wxEVT_BUILD_OUTPUT_HOTSPOT_CLICKED);
        click_event.SetBuildDir(problem.build_dir);
        click_event.SetFileName(problem.path);
        click_event.SetLineNumber(problem.GetLine() + 1);
        click_event.SetProjectName(problem.project);
        if (EventNotifier::Get()->ProcessEvent(click_event)) {
            return;
        }
    }

    wxFileName filename(problem.path);
    if (!problem.build_dir.empty() && filename.IsRelative()) {
        filename.MakeAbsolute(problem.build_dir);
    }
    wxString path = filename.GetFullPath();
    if (!filename.FileExists()) {
        // Maybe a remote file
        clCommandEvent open_event{wxEVT_OPEN_FILE};
        open_event.SetFileName(problem.path);
        if (!EventNotifier::Get()->ProcessEvent(open_event)) {
            clGetManager()->SetStatusMessage(_("Failed to open file: ") + problem.path, 5);
            return;
        }
        path = open_event.GetFileName();
    }
    clGetManager()->OpenFileAndAsyncExecute(path, [range = problem.range](IEditor* editor) {
        editor->GetCtrl()->ClearSelections();
        editor->SelectRangeAfter(range);
        editor->SetActive();
    });
}

wxString ProblemsTab::FormatProblem(const Problem& problem) const
{
    wxString text = problem.path;
    if (problem.GetLine() >= 0) {
        text << ":" << (problem.GetLine() + 1);
        if (!problem.no_column) {
            text << ":" << (problem.range.GetStart().GetCharacter() + 1);
        }
    }
    text << ": " << GetKindInfo(problem.kind).label.Lower() << ": " << problem.message;
    if (!problem.hint.empty()) {
        text << " (" << _("Try this: ") << problem.hint << ")";
    }
    return text;
}

void ProblemsTab::ShowItemMenu()
{
    if (!GetSelectedProblem()) {
        return;
    }
    wxMenu menu;
    menu.Append(XRCID("problems_open"), _("Go to Code"));
    const wxString library = GetSelectedProblem()->library;
    if (!library.empty()) {
        menu.Append(XRCID("problems_add_library"), _("Add Library..."));
    }
    menu.AppendSeparator();
    menu.Append(XRCID("problems_copy"), _("Copy"));
    menu.Append(XRCID("problems_copy_all"), _("Copy All"));
    const int selection = m_list->GetPopupMenuSelectionFromUser(menu);
    if (selection == XRCID("problems_open")) {
        OpenSelectedProblem();
    } else if (selection == XRCID("problems_add_library")) {
        OnAddLibrary(library);
    } else if (selection == XRCID("problems_copy")) {
        // The list can change while the menu is open
        if (const Problem* problem = GetSelectedProblem()) {
            ::CopyToClipboard(FormatProblem(*problem));
        }
    } else if (selection == XRCID("problems_copy_all")) {
        wxString text;
        for (const Problem& problem : m_rows) {
            text << FormatProblem(problem) << "\n";
        }
        ::CopyToClipboard(text);
    }
}
