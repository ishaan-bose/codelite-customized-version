#include "BuildTabView.hpp"

#include "ColoursAndFontsManager.h"
#include "StringUtils.h"
#include "clAnsiEscapeCodeColourBuilder.hpp"
#include "clColours.h"
#include "clSTCHelper.hpp"
#include "clWorkspaceManager.h"
#include "codelite_events.h"
#include "dirsaver.h"
#include "drawingutils.h"
#include "event_notifier.h"
#include "fileutils.h"
#include "globals.h"
#include "macros.h"
#include "workspace.h"

#include <wx/app.h>
#include <wx/tokenzr.h>
#include <wx/xrc/xmlres.h>

namespace
{
wxString WrapLineInColour(const wxString& line, int colour, bool fold_font, bool is_dark_theme)
{
    wxString text;
    clAnsiEscapeCodeColourBuilder text_builder(&text);

    text_builder.SetTheme(is_dark_theme ? eColourTheme::DARK : eColourTheme::LIGHT).Add(line, colour, fold_font);
    return text;
}

wxString ProcessBuildingProjectLine(const wxString& line)
{
    // extract the project name from the line
    // an example line:
    // ----------Building project:[ CodeLiteIDE - Win_x64_Release ] (Single File Build)----------
    wxString s = line.AfterFirst('[');
    s = s.BeforeLast(']');
    s = s.BeforeLast('-');
    s.Trim().Trim(false);
    return s;
}

/// given range, [start, end), return the string in this range without any ANSI escape codes
wxString GetSelectedRange(wxStyledTextCtrl* ctrl, int start_pos, int end_pos)
{
    if (start_pos >= end_pos) {
        return wxEmptyString;
    }

    // Make sure we only pick visible chars (embedded ANSI colour can break the selected word)
    wxString res;
    res.reserve(end_pos - start_pos + 1);
    for (; start_pos < end_pos; start_pos++) {
        if (ctrl->StyleGetVisible(ctrl->GetStyleAt(start_pos))) {
            res << (wxChar)ctrl->GetCharAt(start_pos);
        }
    }
    return res;
}

constexpr int LINE_MARKER = 7;
constexpr int NUMBER_MARGIN_ID = 1;
constexpr int SYMBOLS_MARGIN_SEP_ID = 4;
constexpr int INDICATOR_PLACE = 8; // the "file:line:column" of an error or a warning

/// Provide a helper that strips ANSI codes from the text
class MyEventsHandler : public clEditEventsHandler
{
public:
    MyEventsHandler(wxStyledTextCtrl* ctrl)
        : clEditEventsHandler(ctrl)
    {
    }

    void OnCopy(wxCommandEvent& event) override
    {
        if (!m_stc->CanCopy()) {
            return;
        }

        auto text = ::clGetVisibleSelection(*m_stc);
        if (text.empty()) {
            return;
        }
        ::CopyToClipboard(text);
    }
};

/// Where the "file:12:5" or "file(12,5)" of a line is, in bytes: {start, length}. {0, 0} when it has none
std::pair<int, int> FindPlaceInLine(std::string_view line, int line_number)
{
    if (line_number <= 0) {
        return {0, 0};
    }
    const std::string number = std::to_string(line_number);
    size_t at = std::string_view::npos;
    for (const char separator : {':', '('}) {
        at = std::min(at, line.find(separator + number));
    }
    if (at == std::string_view::npos) {
        return {0, 0};
    }

    // The column after the line
    size_t end = at + 1 + number.size();
    if (end + 1 < line.size() && (line[end] == ':' || line[end] == ',') && isdigit((unsigned char)line[end + 1])) {
        ++end;
        while (end < line.size() && isdigit((unsigned char)line[end])) {
            ++end;
        }
    }
    if (line[at] == '(' && end < line.size() && line[end] == ')') {
        ++end;
    }

    // The file name before it: up to a space or a colour code
    size_t start = at;
    while (start > 0 && line[start - 1] != ' ' && line[start - 1] != '\t') {
        --start;
    }
    for (size_t escape = line.find("\x1b[", start); escape < at; escape = line.find("\x1b[", start)) {
        size_t last = escape + 2;
        while (last < at && !isalpha((unsigned char)line[last])) {
            ++last;
        }
        start = last + 1;
    }
    return {static_cast<int>(start), static_cast<int>(end - start)};
}

} // namespace

BuildTabView::BuildTabView(wxWindow* parent)
    : wxStyledTextCtrl(parent)
{
    InitialiseView();
    m_editEvents.reset(new MyEventsHandler(this));

    Bind(wxEVT_LEFT_DOWN, &BuildTabView::OnLeftDown, this);
    Bind(wxEVT_LEFT_UP, &BuildTabView::OnLeftUp, this);
    Bind(wxEVT_LEFT_DCLICK, &BuildTabView::OnLeftDClick, this);
    Bind(wxEVT_CONTEXT_MENU, &BuildTabView::OnContextMenu, this);

    wxTheApp->Bind(wxEVT_MENU, &BuildTabView::OnNextBuildError, this, XRCID("next_build_error"));
    wxTheApp->Bind(wxEVT_UPDATE_UI, &BuildTabView::OnNextBuildErrorUI, this, XRCID("next_build_error"));
    wxTheApp->Bind(wxEVT_MENU, &BuildTabView::OnPreviousBuildError, this, XRCID("previous_build_error"));
    wxTheApp->Bind(wxEVT_UPDATE_UI, &BuildTabView::OnNextBuildErrorUI, this, XRCID("previous_build_error"));
    EventNotifier::Get()->Bind(wxEVT_CL_THEME_CHANGED, &BuildTabView::OnThemeChanged, this);

    Bind(wxEVT_SET_FOCUS, [](wxFocusEvent& e) {
        e.Skip();
        clCommandEvent focus_gained{wxEVT_STC_GOT_FOCUS};
        EventNotifier::Get()->AddPendingEvent(focus_gained);
    });
}

BuildTabView::~BuildTabView()
{
    Unbind(wxEVT_LEFT_DOWN, &BuildTabView::OnLeftDown, this);
    Unbind(wxEVT_LEFT_UP, &BuildTabView::OnLeftUp, this);
    Unbind(wxEVT_CONTEXT_MENU, &BuildTabView::OnContextMenu, this);

    wxTheApp->Unbind(wxEVT_MENU, &BuildTabView::OnNextBuildError, this, XRCID("next_build_error"));
    wxTheApp->Unbind(wxEVT_UPDATE_UI, &BuildTabView::OnNextBuildErrorUI, this, XRCID("next_build_error"));
    wxTheApp->Unbind(wxEVT_MENU, &BuildTabView::OnPreviousBuildError, this, XRCID("previous_build_error"));
    wxTheApp->Unbind(wxEVT_UPDATE_UI, &BuildTabView::OnNextBuildErrorUI, this, XRCID("previous_build_error"));
    EventNotifier::Get()->Unbind(wxEVT_CL_THEME_CHANGED, &BuildTabView::OnThemeChanged, this);
}

void BuildTabView::InitialiseView()
{
    SetSTCCursor(8);
    auto lexer = ColoursAndFontsManager::Get().GetLexer("terminal");
    if (lexer) {
        lexer->Apply(this);
        // Determine the text colour
        if (lexer->IsDark()) {
            StyleSetForeground(0, wxColour("WHITE").ChangeLightness(85));
        } else {
            StyleSetForeground(0, wxColour("BLACK").ChangeLightness(115));
        }

        IndicatorSetStyle(INDICATOR_HYPERLINK, wxSTC_INDIC_COMPOSITIONTHICK);
        IndicatorSetForeground(INDICATOR_HYPERLINK, clColours::Blue(lexer->IsDark()));
        // The place of a problem: where the eye finds it at once
        IndicatorSetStyle(INDICATOR_PLACE, wxSTC_INDIC_ROUNDBOX);
        IndicatorSetForeground(INDICATOR_PLACE, clColours::Blue(lexer->IsDark()));
        IndicatorSetAlpha(INDICATOR_PLACE, 90);
        IndicatorSetOutlineAlpha(INDICATOR_PLACE, 200);
        IndicatorSetUnder(INDICATOR_PLACE, true);

        // Mark current line
        MarkerDefine(LINE_MARKER, wxSTC_MARK_BACKGROUND);
        MarkerSetBackground(LINE_MARKER, lexer->IsDark() ? *wxWHITE : wxColour("GRAY"));
        MarkerSetForeground(LINE_MARKER, lexer->IsDark() ? *wxWHITE : wxColour("GRAY"));
        MarkerSetAlpha(LINE_MARKER, 40);
    }

    SetScrollWidthTracking(true);
    SetWordChars(R"#(\:~abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_$/.-+@)#");
    SetEditable(false);
    UsePopUp(0);
}

#define PROCESSBUFFER_FMT_LINES_MAX 8192
#define PROCESSBUFFER_FLUSH_TIME 200 // ms

wxString BuildTabView::Add(const wxString& output, bool process_last_line)
{
    SetEditable(true);
    auto lines = ::wxStringTokenize(output, "\n", wxTOKEN_RET_DELIMS);
    wxString remainder;
    const size_t line_count = lines.Count();
    bool is_dark_theme = DrawingUtils::IsDark(StyleGetBackground(0));
    size_t cur_line_number = GetLineCount() - 1;

    wxString textToAppend;
    const size_t first_new_line = cur_line_number;
    for (size_t i = 0; i < line_count; i++, cur_line_number++) {
        auto& line = lines[i];
        if (!process_last_line && !line.EndsWith("\n")) {
            // not a complete line
            remainder.swap(line);
            break;
        }
        line.Trim();
        // A "\r" inside a line is a new line for the view: the line numbers of the errors below would not match the
        // view any more, and a double click would open nothing. A terminal shows the text after it
        if (line.Find('\r') != wxNOT_FOUND) {
            line = line.AfterLast('\r');
        }

        // Remove unwanted ANSI OSC escape sequences
        line = StringUtils::StripTerminalOSC(line);

        // easy path: check for common makefile messages
        wxString lcLine = line.Lower();
        if (lcLine.Contains("entering directory") || lcLine.Contains("leaving directory")) {
            StringUtils::StripTerminalColouring(line, line);

            wxString directory_name = line.AfterFirst('\'');
            directory_name = directory_name.BeforeLast('\'');

            // this functions as a stack, so we "push_front"
            if (lcLine.Contains("entering directory")) {
                m_workingDirectories.push_front(directory_name);

            } else { // "Leaving directory"
                if (!m_workingDirectories.empty()) {
                    m_workingDirectories.pop_front();
                } else {
                    clWARNING() << "Leaving directory found, but no matching 'Entering directory'?" << endl;
                }
            }

            line = WrapLineInColour(line, AnsiColours::Gray(), false, is_dark_theme);
            textToAppend << line << "\n";

        } else if (lcLine.Contains(CLEAN_PROJECT_PREFIX)) {
            StringUtils::StripTerminalColouring(line, line);
            line = WrapLineInColour(line, AnsiColours::Gray(), false, is_dark_theme);
            textToAppend << line << "\n";

        } else if (lcLine.Contains(BUILD_END_MSG) || lcLine.Contains("=== build completed") ||
                   lcLine.Contains("=== build ended")) {
            StringUtils::StripTerminalColouring(line, line);
            if (m_errorCount > 0) {
                // build ended with error
                line = WrapLineInColour(line, AnsiColours::Red(), false, is_dark_theme);
            } else if (m_warnCount > 0) {
                // build ended with warnings only
                line = WrapLineInColour(line, AnsiColours::Yellow(), false, is_dark_theme);
            } else {
                // clean build
                line = WrapLineInColour(line, AnsiColours::Green(), false, is_dark_theme);
            }
            textToAppend << line << "\n";

        } else if (lcLine.Contains(BUILD_PROJECT_PREFIX)) {
            m_currentProject = ProcessBuildingProjectLine(line);
            line = WrapLineInColour(line, AnsiColours::Gray(), false, is_dark_theme);
            textToAppend << line << "\n";

        } else if (line_count > PROCESSBUFFER_FMT_LINES_MAX) {
            // Do not heavy process big lines count, no one will read results.
            textToAppend << line;

        } else {
            std::shared_ptr<LineClientData> line_data(new LineClientData);
            line_data->message = line;
            line_data->root_dir = wxEmptyString; // maybe empty string

            // remove the terminal ANSI colouring escape code
            wxString modified_line;
            StringUtils::StripTerminalColouring(line, modified_line);
            bool lineHasColours = (line.length() != modified_line.length());

            if (!m_activeCompiler) {
                clWARNING() << "(Build Tab View) No active compiler" << endl;
            }

            // Xmake puts "error: " in front of the compiler's first line. It must not become part of the file name
            wxString compiler_line = modified_line;
            if (wxString rest;
                modified_line.StartsWith("error: ", &rest) || modified_line.StartsWith("warning: ", &rest)) {
                compiler_line = rest;
            }

            // Pass the "clean" line to the regex processor
            if (m_rust) {
                line_data = ParseRustLine(modified_line, cur_line_number);
            } else if (!m_activeCompiler || !m_activeCompiler->Matches(compiler_line, &line_data->match_pattern)) {
                line_data.reset();
            }
            if (line_data) {
                switch (line_data->match_pattern.sev) {
                case Compiler::kSevError:
                    m_errorCount++;
                    break;
                case Compiler::kSevWarning:
                    m_warnCount++;
                    break;
                default:
                    break;
                }
            }

            // if this line matches a pattern (error or warning) AND
            // this colour has no colour associated with it (using ANSI escape)
            // add some
            if (!lineHasColours && line_data != nullptr) {
                line = WrapLineInColour(
                    line,
                    line_data->match_pattern.sev == Compiler::kSevError ? AnsiColours::Red() : AnsiColours::Yellow(),
                    false,
                    is_dark_theme);
            }
            // Associate the match info with the line in the view
            // this will be used later when selecting lines
            // Note: its OK to pass null here
            if (line_data) {
                // set the line project name
                line_data->toolchain = m_activeCompiler ? m_activeCompiler->GetName() : wxString();
                line_data->project_name = m_currentProject;
                line_data->match_pattern.file_path = MakeAbsolute(line_data->match_pattern.file_path);

                clDEBUG() << "(Build Tab View) Storing line info for line:" << cur_line_number << endl;
                m_lineInfo.insert({cur_line_number, line_data});
            }
            textToAppend << line << "\n";
        }
    }

    if (!textToAppend.empty()) {
        AppendText(textToAppend);
        HighlightPlaces(first_new_line);
    }

    SetEditable(false);
    return remainder;
}

void BuildTabView::HighlightPlaces(size_t from_line)
{
    SetIndicatorCurrent(INDICATOR_PLACE);
    for (const auto* lines : {&m_lineInfo, &m_places}) {
        for (auto iter = lines->lower_bound(from_line); iter != lines->end(); ++iter) {
            const wxCharBuffer raw = GetLineRaw(static_cast<int>(iter->first));
            const auto [start, length] =
                FindPlaceInLine({raw.data(), raw.length()}, iter->second->match_pattern.line_number);
            if (length > 0) {
                IndicatorFillRange(PositionFromLine(static_cast<int>(iter->first)) + start, length);
            }
        }
    }
}

void BuildTabView::Clear()
{
    SetEditable(true);
    ClearAll();
    SetEditable(false);
    m_lineInfo.clear();
    m_places.clear();
    m_rust.reset();
    m_rustMessage.reset();
    m_errorCount = 0;
    m_warnCount = 0;
    m_currentProject = wxEmptyString;
    m_activeCompiler = nullptr;
    m_workingDirectories.clear();
    m_isRemoteBuild = false;
    m_buildingProject.clear();
    ClearLineMarker();
}

void BuildTabView::OnLeftDown(wxMouseEvent& e)
{
    e.Skip();

    int pos = PositionFromPoint(e.GetPosition());
    SetLineMarker(LineFromPosition(pos), false);

    int start_pos = WordStartPosition(pos, true);
    int end_pos = WordEndPosition(pos, true);
    if (start_pos >= end_pos) {
        return;
    }

    if (m_indicatorStartPos != wxNOT_FOUND && m_indicatorEndPos != wxNOT_FOUND) {
        SetIndicatorCurrent(INDICATOR_HYPERLINK);
        IndicatorClearRange(m_indicatorStartPos, m_indicatorEndPos - m_indicatorStartPos);
    }

    // set new indicator
    SetIndicatorCurrent(INDICATOR_HYPERLINK);
    IndicatorFillRange(start_pos, end_pos - start_pos);
    m_indicatorStartPos = start_pos;
    m_indicatorEndPos = end_pos;
}

void BuildTabView::OnLeftUp(wxMouseEvent& e)
{
    e.Skip();
    if (m_indicatorStartPos != wxNOT_FOUND && m_indicatorEndPos != wxNOT_FOUND) {
        // Open the highlighted text
        auto pattern = GetSelectedRange(this, m_indicatorStartPos, m_indicatorEndPos);
        CallAfter(&BuildTabView::DoPatternClicked, pattern, LineFromPosition(m_indicatorStartPos));

        SetIndicatorCurrent(INDICATOR_HYPERLINK);
        IndicatorClearRange(m_indicatorStartPos, m_indicatorEndPos - m_indicatorStartPos);
        m_indicatorStartPos = m_indicatorEndPos = wxNOT_FOUND;
    }
}

void BuildTabView::OnLeftDClick(wxMouseEvent& e)
{
    // A double click anywhere on an error (or warning) line opens its location, also on the empty area after the text
    const int line = LineFromPosition(PositionFromPoint(e.GetPosition()));
    auto iter = m_lineInfo.find(line);
    if (iter == m_lineInfo.end()) {
        iter = m_places.find(line);
        if (iter == m_places.end()) {
            e.Skip();
            return;
        }
    }
    SetLineMarker(line, false);
    const auto line_info = iter->second;
    CallAfter([this, line_info]() { OpenEditor(line_info); });
}

void BuildTabView::DoPatternClicked(const wxString& pattern, int pattern_line)
{
    clDEBUG() << "(Build Tab View) Searching for line info for view line:" << pattern_line << endl;
    if (m_lineInfo.count(pattern_line)) {
        clDEBUG() << "Using parsed data for view line:" << pattern_line << endl;
        const auto& line_info = m_lineInfo[pattern_line];
        OpenEditor(line_info);
    } else if (m_places.contains(pattern_line)) {
        OpenEditor(m_places[pattern_line]);
    } else {
        clDEBUG() << "(Build Tab View) No line info for view line:" << pattern_line << endl;
        // if the pattern matches a URL, open it
        if (pattern.StartsWith("https://") || pattern.StartsWith("http://")) {
            ::wxLaunchDefaultBrowser(pattern);
            return;
        }

        wxString file;
        long line = wxNOT_FOUND;
        long col = wxNOT_FOUND;
        auto parts = ::wxStringTokenize(pattern, ":", wxTOKEN_STRTOK);
        if (parts.size() > 1) {
            if (parts[0].length() == 1) {
                // single char -> volume
                // assume windows full path
                file = parts[0] + ":" + parts[1];
                parts.RemoveAt(0, 2);
            } else {
                file = parts[0];
                parts.RemoveAt(0, 1);
            }
            if (!parts.empty()) {
                // line number
                parts[0].ToCLong(&line);
                parts.RemoveAt(0, 1);
            }
            if (!parts.empty()) {
                // column
                parts[0].ToCLong(&col);
                parts.RemoveAt(0, 1);
            }
        } else {
            file = pattern;
        }

        clDEBUG() << "(Build Tab View) firing hotspot event for:" << endl;
        clDEBUG() << "(Build Tab View) file:" << file << endl;
        clDEBUG() << "(Build Tab View) line:" << line << endl;
        clDEBUG() << "(Build Tab View) column:" << col << endl;

        clBuildEvent event_clicked(wxEVT_BUILD_OUTPUT_HOTSPOT_CLICKED);
        event_clicked.SetBuildDir(wxEmptyString); // can be empty
        event_clicked.SetFileName(file);
        if (line != wxNOT_FOUND) {
            event_clicked.SetLineNumber(line);
        }
        event_clicked.SetProjectName(wxEmptyString);
        if (EventNotifier::Get()->ProcessEvent(event_clicked)) {
            return;
        }

        if (FileUtils::IsBinaryExecutable(file)) {
            return;
        }

        // Default handling for opening files
        // change dir to the active workspace directory
        DirSaver ds;
        clDEBUG() << "(Build Tab View) using default open file handler" << endl;
        auto workspace = clWorkspaceManager::Get().GetWorkspace();
        if (workspace && !workspace->IsRemote()) {
            ::wxSetWorkingDirectory(wxFileName(workspace->GetFileName()).GetPath());
        }

        OpenEditor(file, line, col);
    }
}

void BuildTabView::OnNextBuildError(wxCommandEvent& event)
{
    event.Skip();
    // get the next line to select
    int mask = (1 << LINE_MARKER);
    size_t from = MarkerNext(GetFirstVisibleLine(), mask);
    if (from == wxString::npos) {
        from = 0;
    } else {
        ++from;
    }
    clDEBUG() << "(Build Tab View) searching error from line:" << from << endl;
    SelectFirstErrorOrWarning(from, m_onlyErrors, true);
}

void BuildTabView::OnPreviousBuildError(wxCommandEvent& event)
{
    event.Skip();
    // Go back from the marked line. If there is none, start from the end
    const int marked_line = MarkerNext(0, 1 << LINE_MARKER);
    auto iter = marked_line == wxNOT_FOUND ? m_lineInfo.end() : m_lineInfo.lower_bound(marked_line);
    while (iter != m_lineInfo.begin()) {
        --iter;
        if (m_onlyErrors && iter->second->match_pattern.sev != Compiler::kSevError) {
            continue;
        }
        SetLineMarker(iter->first, true);
        OpenEditor(iter->second);
        return;
    }
}

void BuildTabView::OnNextBuildErrorUI(wxUpdateUIEvent& event) { event.Enable(m_warnCount || m_errorCount); }

void BuildTabView::SelectFirstErrorOrWarning(size_t from, bool errors_only, bool center_line)
{
    auto line_info = GetNextLineWithErrorOrWarning(from, errors_only);
    if (line_info.has_value()) {
        SetLineMarker(line_info.value().first, center_line);
        OpenEditor(line_info.value().second);
    }
}

std::optional<std::pair<int, std::shared_ptr<LineClientData>>>
BuildTabView::GetNextLineWithErrorOrWarning(size_t from, bool errors_only) const
{
    if (m_errorCount == 0 && (m_warnCount == 0 || errors_only)) {
        return {};
    }

    size_t line_count = GetLineCount();
    if (from >= static_cast<size_t>(GetLineCount())) {
        return {};
    }

    if (m_lineInfo.empty()) {
        clDEBUG() << "(Build Tab View) no errors collected" << endl;
        return {};
    }

    auto iter = m_lineInfo.lower_bound(from);
    while (iter != m_lineInfo.end()) {
        switch (iter->second->match_pattern.sev) {
        case Compiler::kSevWarning:
        case Compiler::kSevNote:
            if (errors_only) {
                // items are sorted, move forward to the next match
                ++iter;
                continue;
            }
            // fall through
        case Compiler::kSevError:
            clDEBUG() << "(Build Tab View) Found:" << iter->second->message << endl;
            return *iter;
        }
    }
    return {};
}

void BuildTabView::ClearLineMarker() { MarkerDeleteAll(LINE_MARKER); }
void BuildTabView::SetLineMarker(size_t line, bool center_line)
{
    ClearSelections();
    MarkerDeleteAll(LINE_MARKER);
    MarkerAdd(line, LINE_MARKER);

    if (center_line) {
        // Bring the error line into the view
        clSTCHelper::CenterLine(this, line);
    }
}

void BuildTabView::OpenEditor(const wxString& filename, int line, int col, const wxString& wd)
{
    wxFileName fn(filename);
    if (!wd.empty() && fn.IsRelative()) {
        fn.MakeAbsolute(wd);
    }

    if (!fn.FileExists()) {
        return;
    }

    auto cb = [=](IEditor* editor) {
        editor->GetCtrl()->ClearSelections();
        // compilers report line numbers starting from `1`
        // our editor sees line numbers starting from `0`
        editor->CenterLine(line - 1, col - 1);
        editor->SetActive();
    };
    clGetManager()->OpenFileAndAsyncExecute(fn.GetFullPath(), std::move(cb));
}

void BuildTabView::OpenEditor(std::shared_ptr<LineClientData> line_info)
{
    clBuildEvent eventErrorClicked(wxEVT_BUILD_OUTPUT_HOTSPOT_CLICKED);
    eventErrorClicked.SetBuildDir(line_info->root_dir); // can be empty
    eventErrorClicked.SetFileName(line_info->match_pattern.file_path);
    eventErrorClicked.SetLineNumber(line_info->match_pattern.line_number);
    eventErrorClicked.SetProjectName(line_info->project_name);
    clDEBUG() << "(Build Tab View) Sending 'wxEVT_BUILD_OUTPUT_HOTSPOT_CLICKED' event for file:"
              << line_info->match_pattern.file_path << ":" << line_info->match_pattern.line_number << "to plugins"
              << endl;
    if (EventNotifier::Get()->ProcessEvent(eventErrorClicked)) {
        clDEBUG() << "(Build Tab View) event was handled by plugin" << endl;
        return;
    }

    clDEBUG() << "(Build Tab View) Opening editor for file:" << line_info->match_pattern.file_path << ":"
              << line_info->match_pattern.line_number << endl;

    OpenEditor(line_info->match_pattern.file_path,
               line_info->match_pattern.line_number,
               line_info->match_pattern.column,
               line_info->root_dir);
}

void BuildTabView::OnThemeChanged(wxCommandEvent& e)
{
    e.Skip();
    InitialiseView();
}

void BuildTabView::OnContextMenu(wxContextMenuEvent& e)
{
    e.Skip();
    wxMenu menu;

    menu.Append(XRCID("buildtabview_copy"), _("Copy"));
    menu.Append(XRCID("buildtabview_select_all"), _("Select All"));
    menu.AppendSeparator();
    menu.Append(XRCID("buildtabview_clear_all"), _("Clear"));

    menu.Bind(
        wxEVT_MENU,
        [this](wxCommandEvent& e) {
            wxUnusedVar(e);
            auto text = ::clGetVisibleSelection(*this);
            ::CopyToClipboard(text);
        },
        XRCID("buildtabview_copy"));
    menu.Bind(wxEVT_UPDATE_UI, [this](wxUpdateUIEvent& e) { e.Enable(HasSelection()); }, XRCID("buildtabview_copy"));

    menu.Bind(
        wxEVT_MENU,
        [this](wxCommandEvent& e) {
            wxUnusedVar(e);
            SelectAll();
        },
        XRCID("buildtabview_select_all"));
    menu.Bind(
        wxEVT_UPDATE_UI, [this](wxUpdateUIEvent& e) { e.Enable(GetLength() > 0); }, XRCID("buildtabview_select_all"));

    menu.Bind(
        wxEVT_MENU,
        [this](wxCommandEvent& e) {
            wxUnusedVar(e);
            SetEditable(true);
            ClearAll();
            SetEditable(false);
        },
        XRCID("buildtabview_clear_all"));
    menu.Bind(
        wxEVT_UPDATE_UI, [this](wxUpdateUIEvent& e) { e.Enable(GetLength() > 0); }, XRCID("buildtabview_clear_all"));
    PopupMenu(&menu);
}

void BuildTabView::Initialise(CompilerPtr compiler, bool only_errors, const wxString& project)
{
    Clear();
    m_activeCompiler = compiler; // maybe null
    m_onlyErrors = only_errors;
    m_isRemoteBuild = false;
    m_buildingProject = project;

    auto workspace = clWorkspaceManager::Get().GetWorkspace();
    if (workspace) {
        m_isRemoteBuild = workspace->IsRemote();
        wxString workspace_file = workspace->GetFileName();
        workspace_file.Replace("\\", "/");
        wxString workspace_dir = workspace_file.BeforeLast('/');

        if (clCxxWorkspaceST::Get() && clCxxWorkspaceST::Get()->IsOpen()) {
            auto project = clCxxWorkspaceST::Get()->GetProject(m_buildingProject);
            if (project) {
                auto build_conf = project->GetBuildConfiguration(wxEmptyString);
                if (build_conf && build_conf->IsCustomBuild() && !build_conf->GetCustomBuildWorkingDir().empty()) {
                    // use the custom build's working directory
                    wxFileName custom_wd(build_conf->GetCustomBuildWorkingDir(), wxEmptyString);
                    if (custom_wd.IsRelative()) {
                        custom_wd.MakeAbsolute(project->GetProjectPath());
                    }
                    m_workingDirectories.push_front(custom_wd.GetPath());
                } else {
                    // use the project path
                    m_workingDirectories.push_front(project->GetProjectPath());
                }
            } else {
                clWARNING() << "Could not locate project:" << m_buildingProject << endl;
            }
        } else {
            m_workingDirectories.push_front(workspace_dir);
        }
    }
}

void BuildTabView::SetRustOutput(const wxArrayString& folders)
{
    m_rust.emplace();
    for (const wxString& folder : folders) {
        m_workingDirectories.push_front(folder);
    }
}

std::shared_ptr<LineClientData> BuildTabView::ParseRustLine(const wxString& clean_line, size_t line_number)
{
    using Kind = clRustOutput::Kind;
    const auto parsed = m_rust->Add(clean_line);
    if (parsed.kind == Kind::kOther) {
        return nullptr;
    }
    auto data = std::make_shared<LineClientData>();
    data->message = clean_line;
    data->match_pattern.sev = parsed.kind == Kind::kError     ? Compiler::kSevError
                              : parsed.kind == Kind::kWarning ? Compiler::kSevWarning
                                                              : Compiler::kSevNote;
    if (!parsed.file.empty()) {
        data->match_pattern.file_path = MakeAbsolute(parsed.file);
        data->match_pattern.line_number = parsed.line;
        data->match_pattern.column = parsed.column;
    }
    if (parsed.kind == Kind::kError || parsed.kind == Kind::kWarning) {
        m_rustMessage = data;
        return data;
    }
    if (parsed.kind == Kind::kPlace && m_rustMessage) {
        m_rustMessage->match_pattern.file_path = data->match_pattern.file_path;
        m_rustMessage->match_pattern.line_number = parsed.line;
        m_rustMessage->match_pattern.column = parsed.column;
    }
    m_places[line_number] = data;
    return nullptr;
}

wxString BuildTabView::MakeAbsolute(const wxString& filepath)
{
    // The path of a remote file is only changed when it is clearly a relative one: it can not be checked here
    if (wxFileName(filepath).IsAbsolute() || (m_isRemoteBuild && !filepath.StartsWith(".."))) {
        clDEBUG() << "(Build Tab View) file:" << filepath << "is already in absolute path" << endl;
        return filepath; // already absolute path
    }

    if (m_isRemoteBuild) {
        if (!m_workingDirectories.empty()) {
            wxFileName fn(filepath, wxPATH_UNIX);
            if (fn.MakeAbsolute(m_workingDirectories.front(), wxPATH_UNIX)) {
                clDEBUG() << "(Build Tab View) File path modified from:" << filepath << "->"
                          << fn.GetFullPath(wxPATH_UNIX) << endl;
                return fn.GetFullPath(wxPATH_UNIX);
            }
        }
    } else {
        for (const auto& path : m_workingDirectories) {
            wxFileName fn(filepath);
            clDEBUG() << "(Build Tab View) Trying to convert file:" << filepath << "into abs path using wd:" << path
                      << endl;
            if (fn.MakeAbsolute(path) && fn.FileExists()) {
                clDEBUG() << "(Build Tab View) File path modified from:" << filepath << "->" << fn.GetFullPath()
                          << endl;
                return fn.GetFullPath();
            }
        }
    }

    // default: do not modify the path
    return filepath;
}
