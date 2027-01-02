//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : cl_editor.cpp
//
// -------------------------------------------------------------------------
// A
//              _____           _      _     _ _
//             /  __ \         | |    | |   (_) |
//             | /  \/ ___   __| | ___| |    _| |_ ___
//             | |    / _ \ / _  |/ _ \ |   | | __/ _ )
//             | \__/\ (_) | (_| |  __/ |___| | ||  __/
//              \____/\___/ \__,_|\___\_____/_|\__\___|
//
//                                                  F i l e
//
//    This program is free software; you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation; either version 2 of the License, or
//    (at your option) any later version.
//
//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////

#include "cl_editor.h"

#include "BlockTimer.hpp"
#include "Debugger/clBreakpointEvents.hpp"
#include "EditorView/clOccurrences.hpp"

// Disable BlockTimer for this file
#undef __PERF_IF_ENABLED
#define __PERF_IF_ENABLED __PERF_DISABLE

#include "BreakpointsView.hpp"
#include "ClangFormatFile.hpp"
#include "ColoursAndFontsManager.h"
#include "CompletionHelper.hpp"
#include "Debugger/debuggersettings.h"
#include "EditorView/InlayHintsView.hpp"
#include "EditorView/clChangeMarkers.hpp"
#include "FindBar.h"
#include "Keyboard/clKeyboardManager.h"
#include "LSP/LSPManager.hpp"
#include "RunDebugManager.h"
#include "StringUtils.h"
#include "TextFile.hpp"
#include "Theme/clTheme.hpp"
#include "attribute_style.h"
#include "bookmark_manager.h"
#include "buildtabsettingsdata.h"
#include "cc_box_tip_window.h"
#include "clEditorFromPage.hpp"
#include "clEditorStateLocker.h"
#include "clFileSystemWatcher.h"
#include "clIdleEventThrottler.hpp"
#include "clPrintout.h"
#include "Problems/ProblemTipWindow.hpp"
#include "clResizableTooltip.h"
#include "clSFTPManager.hpp"
#include "clSTCHelper.hpp"
#include "clSTCLineKeeper.h"
#include "clSnippetManager.hpp"
#include "clSystemSettings.h"
#include "clWorkspaceManager.h"
#include "cl_command_event.h"
#include "cl_editor_tip_window.h"
#include "codelite_events.h"
#include "context_manager.h"
#include "ctags_manager.h"
#include "debuggerconfigtool.h"
#include "debuggerpane.h"
#include "drawingutils.h"
#include "editor_config.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "findresultstab.h"
#include "frame.h"
#include "globals.h"
#include "imanager.h"
#include "lexer_configuration.h"
#include "localworkspace.h"
#include "manager.h"
#include "menumanager.h"
#include "new_quick_watch_dlg.h"
#include "pluginmanager.h"
#include "quickdebuginfo.h"
#include "simpletable.h"
#include "stringhighlighterjob.h"
#include "stringsearcher.h"
#include "tags_options_data.h"
#include "wxCodeCompletionBoxManager.h"

#include <algorithm>
#include <functional>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <wx/dataobj.h>
#include <wx/display.h>
#include <wx/ffile.h>
#include <wx/filedlg.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/fontmap.h>
#include <wx/log.h>
#include <wx/msgdlg.h>
#include <wx/printdlg.h>
#include <wx/regex.h>
#include <wx/richtooltip.h> // wxRichToolTip
#include <wx/stc/stc.h>
#include <wx/textdlg.h>
#include <wx/wupdlock.h>
#include <wx/wxcrt.h>

// #include "clFileOrFolderDropTarget.h"

#if wxUSE_PRINTING_ARCHITECTURE
#include <wx/paper.h>
#endif // wxUSE_PRINTING_ARCHITECTURE

#if defined(USE_UCHARDET)
#include "uchardet/uchardet.h"
#endif

#define CL_LINE_MODIFIED_STYLE 200
#define CL_LINE_SAVED_STYLE 201

// debugger line marker xpms
extern const char* arrow_right_green_xpm[];

wxDEFINE_EVENT(wxCMD_EVENT_REMOVE_MATCH_INDICATOR, wxCommandEvent);
wxDEFINE_EVENT(wxCMD_EVENT_ENABLE_WORD_HIGHLIGHT, wxCommandEvent);

// Instantiate statics
std::map<wxString, int> clEditor::ms_bookmarkShapes;
bool clEditor::m_ccShowPrivateMembers = true;
bool clEditor::m_ccShowItemsComments = true;
bool clEditor::m_ccInitialized = false;

namespace
{
/// The last zoom level that the user set. All the editors use it, also the editors that open later.
/// It is read from the configuration on first use: clConfig is not ready when the statics are initialised
std::optional<int> ms_zoomFactor{std::nullopt};

int GetGlobalZoomFactor()
{
    if (!ms_zoomFactor.has_value()) {
        ms_zoomFactor = clConfig::Get().Read(kConfigEditorZoom, 0);
    }
    return ms_zoomFactor.value();
}

void SetGlobalZoomFactor(int zoom_factor)
{
    if (GetGlobalZoomFactor() == zoom_factor) {
        return;
    }
    ms_zoomFactor = zoom_factor;
    clConfig::Get().Write(kConfigEditorZoom, zoom_factor);
}
} // namespace

// This is needed for wxWidgets < 3.1
#ifndef wxSTC_MARK_BOOKMARK
#define wxSTC_MARK_BOOKMARK wxSTC_MARK_LEFTRECT
#endif

wxPrintData* g_printData = nullptr;
wxPageSetupDialogData* g_pageSetupData = nullptr;

//---------------------------------------------------------------------------------------
//---------------------------------------------------------------------------------------
namespace
{

int ID_OPEN_URL = wxNOT_FOUND;

// Margins. The orders here matters
constexpr int FOLD_MARGIN_ID = 0;
constexpr int NUMBER_MARGIN_ID = 1;
constexpr int CHANGES_MARGIN_ID = 2; // added, modified and deleted lines (git)
constexpr int SYMBOLS_MARGIN_ID = 3;
constexpr int RUN_MARGIN_ID = 4;  // the "run" icon next to main()
constexpr int BULB_MARGIN_ID = 5; // the light bulb of the code actions, always right beside the code
constexpr int SYMBOLS_MARGIN_SEP_ID = 6;
constexpr int LAST_MARGIN_ID = 6;
constexpr int MARGIN_WIDTH = 16;
constexpr int FOLD_MARGIN_WIDTH = 20;
constexpr int CHANGES_MARGIN_WIDTH = 5;
constexpr int CHANGES_MARGIN_WIDTH_HOVER = 9;
constexpr int CHANGES_MARGIN_TOLERANCE = 3;
// The strip grows into this margin: keep space for a full icon
constexpr int SYMBOLS_MARGIN_WIDTH = MARGIN_WIDTH + CHANGES_MARGIN_WIDTH_HOVER - CHANGES_MARGIN_WIDTH;
// Of Scintilla, wxSTC has no method for it
constexpr int SCI_INDICSETSTROKEWIDTH = 2751;
constexpr int CALLTIP_TIMER_INTERVAL_MS = 50;
constexpr int CALLTIP_CLOSE_DELAY_TICKS = 6; // 300 ms

/// A click in these margins adds or removes a breakpoint
bool IsBreakpointsMargin(int margin)
{
    return margin == SYMBOLS_MARGIN_ID || margin == BULB_MARGIN_ID || margin == RUN_MARGIN_ID;
}

/// Is there an icon in this margin that does something else? `markers`: the ones of the line
bool IsMarginButton(int margin, int markers)
{
    return (margin == RUN_MARGIN_ID && (markers & mmt_run_main)) ||
           (margin == BULB_MARGIN_ID && (markers & mmt_all_light_bulbs));
}

/// The bulb of the Lucide icons (see svgs/line)
wxBitmap DrawBulb(bool is_filled, const wxColour& colour, int size)
{
    const wxString svg = wxString::Format(
        R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="%s" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path fill="%s" d="M15 14c.2-1 .7-1.7 1.5-2.5 1-.9 1.5-2.2 1.5-3.5A6 6 0 0 0 6 8c0 1 .2 2.2 1.5 3.5.7.7 1.3 1.5 1.5 2.5"/><path d="M9 18h6"/><path d="M10 22h4"/></svg>)",
        colour.GetAsString(wxC2S_HTML_SYNTAX),
        is_filled ? colour.GetAsString(wxC2S_HTML_SYNTAX) : wxString("none"));
    const wxSize bitmap_size{size, size};
    return wxBitmapBundle::FromSVG(svg.utf8_str().data(), bitmap_size).GetBitmap(bitmap_size);
}

/// A helper class that sets the cursor of the current control to
/// left pointing arrow and restores it once its destroyed
struct CursorChanger {
    wxWindow* win = nullptr;
    wxCursor old_cursor;
    CursorChanger(wxWindow* w)
        : win(w)
    {
        CHECK_PTR_RET(win);
        old_cursor = win->GetCursor();
        win->SetCursor(wxCURSOR_ARROW);
    }

    ~CursorChanger()
    {
        CHECK_PTR_RET(win);
        win->SetCursor(old_cursor);
    }
};

class clEditorDropTarget : public wxDropTarget
{
    wxStyledTextCtrl* m_stc;

public:
    clEditorDropTarget(wxStyledTextCtrl* stc)
        : m_stc(stc)
    {
        wxDataObjectComposite* dataobj = new wxDataObjectComposite();
        dataobj->Add(new wxTextDataObject(), true);
        dataobj->Add(new wxFileDataObject());
        SetDataObject(dataobj);
    }

    /**
     * @brief do the actual drop action
     * we support both text and file names
     */
    wxDragResult OnData(wxCoord x, wxCoord y, wxDragResult defaultDragResult) override
    {
        if (!GetData()) {
            return wxDragError;
        }
        wxDataObjectComposite* dataobjComp = static_cast<wxDataObjectComposite*>(GetDataObject());
        if (!dataobjComp)
            return wxDragError;

        wxDataFormat format = dataobjComp->GetReceivedFormat();
        wxDataObject* dataobj = dataobjComp->GetObject(format);
        switch (format.GetType()) {
        case wxDF_FILENAME: {
            wxFileDataObject* fileNameObj = static_cast<wxFileDataObject*>(dataobj);
            DoFilesDrop(fileNameObj->GetFilenames());
        } break;
        case wxDF_UNICODETEXT: {
            wxTextDataObject* textObj = static_cast<wxTextDataObject*>(dataobj);
            wxString text = textObj->GetText();
#ifdef __WXOSX__
            // On OSX, textObj->GetText() returns some garbeled text
            // so use the editor to get the text that we want to copy/move
            text = m_stc->GetSelectedText();
#endif
            if (!DoTextDrop(text, x, y, (defaultDragResult == wxDragMove))) {
                return wxDragCancel;
            }
        } break;
        default:
            break;
        }
        return defaultDragResult;
    }

    /**
     * @brief open files as tabs, and folders in the Explorer
     */
    bool DoTextDrop(const wxString& text, wxCoord x, wxCoord y, bool moving)
    {
        // insert the text
        int pos = m_stc->PositionFromPoint(wxPoint(x, y));
        if (pos == wxNOT_FOUND)
            return false;

        // Don't allow dropping tabs on the editor
        static wxRegEx re("\\{Class:Notebook,TabIndex:([0-9]+)\\}\\{.*?\\}", wxRE_ADVANCED);
        if (re.Matches(text))
            return false;

        int selStart = m_stc->GetSelectionStart();
        int selEnd = m_stc->GetSelectionEnd();

        // No text dnd if the drop is on the selection
        if ((pos >= selStart) && (pos <= selEnd))
            return false;
        int length = (selEnd - selStart);

        m_stc->BeginUndoAction();
        if (moving) {
            // Clear the selection

            bool movingForward = (pos > selEnd);
            m_stc->InsertText(pos, text);
            if (movingForward) {
                m_stc->Replace(selStart, selEnd, "");
                pos -= length;
            } else {
                m_stc->Replace(selStart + length, selEnd + length, "");
            }
            m_stc->SetSelectionStart(pos);
            m_stc->SetSelectionEnd(pos);
            m_stc->SetCurrentPos(pos);
        } else {
            m_stc->SelectNone();
            m_stc->SetSelectionStart(pos);
            m_stc->SetSelectionEnd(pos);
            m_stc->InsertText(pos, text);
            m_stc->SetCurrentPos(pos);
        }
        m_stc->EndUndoAction();
#ifndef __WXOSX__
        m_stc->CallAfter(&wxStyledTextCtrl::SetSelection, pos, pos + length);
#endif
        return true;
    }

    /**
     * @brief open files as tabs, and folders in the Explorer
     */
    void DoFilesDrop(const wxArrayString& filenames) { clMainFrame::Get()->OpenPaths(filenames); }

    bool OnDrop(wxCoord x, wxCoord y) override { return true; }
    wxDragResult OnDragOver(wxCoord x, wxCoord y, wxDragResult defResult) override
    {
        return m_stc->DoDragOver(x, y, defResult);
    }
};

bool IsWordChar(const wxChar& ch)
{
    static wxStringSet_t wordsChar;
    if (wordsChar.empty()) {
        wxString chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_.>";
        for (const auto& c : chars) {
            wordsChar.insert(c);
        }
    }
    return (wordsChar.count(ch) != 0);
}

void scroll_range(wxStyledTextCtrl* ctrl, int selection_start, int selection_end)
{
    // ensure the selection is visible
    if (selection_end != selection_start) {
        ctrl->ScrollRange(selection_start, selection_end);
    }
    ctrl->EnsureCaretVisible(); // incase we are inside a folded area
}

#if defined(__WXMSW__)
bool MSWRemoveROFileAttribute(const wxFileName& fileName)
{
    DWORD dwAttrs = GetFileAttributes(fileName.GetFullPath().c_str());
    if (dwAttrs != INVALID_FILE_ATTRIBUTES) {
        if (dwAttrs & FILE_ATTRIBUTE_READONLY) {
            if (clMessageBox(wxString::Format(wxT("'%s' \n%s\n%s"),
                                              fileName.GetFullPath(),
                                              _("has the read-only attribute set"),
                                              _("Would you like CodeLite to try and remove it?")),
                             wxT("CodeLite"),
                             wxYES_NO | wxICON_QUESTION | wxCENTER) == wxYES) {
                // try to clear the read-only flag from the file
                if (SetFileAttributes(fileName.GetFullPath().c_str(), dwAttrs & ~(FILE_ATTRIBUTE_READONLY)) == FALSE) {
                    clMessageBox(wxString::Format(wxT("%s '%s' %s"),
                                                  _("Failed to open file"),
                                                  fileName.GetFullPath().c_str(),
                                                  _("for write")),
                                 wxT("CodeLite"),
                                 wxOK | wxCENTER | wxICON_WARNING);
                    return false;
                }
            } else {
                return false;
            }
        }
    }
    return true;
}
#endif

constexpr int STYLE_CURRENT_LINE = (wxSTC_STYLE_MAX - 1);
constexpr int STYLE_NORMAL_LINE = (wxSTC_STYLE_MAX - 2);
constexpr int STYLE_MODIFIED_LINE = (wxSTC_STYLE_MAX - 3);
constexpr int STYLE_SAVED_LINE = (wxSTC_STYLE_MAX - 4);
constexpr int STYLE_CURRENT_LINE_MODIFIED = (wxSTC_STYLE_MAX - 5);
constexpr int STYLE_CURRENT_LINE_SAVED = (wxSTC_STYLE_MAX - 6);

wxColour GetContrastColour(const wxColour& c)
{
    if (DrawingUtils::IsDark(c)) {
        return c.ChangeLightness(180);
    } else {
        return c.ChangeLightness(20);
    }
}

/// return the default FG colour for `ctrl`
wxColour GetDefaultFgColour(wxStyledTextCtrl* ctrl) { return ctrl->StyleGetBackground(0); }

/// return true if the default FG colour for `ctrl` is dark
bool IsDefaultFgColourDark(wxStyledTextCtrl* ctrl) { return DrawingUtils::IsDark(GetDefaultFgColour(ctrl)); }

void SetCurrentLineMarginStyle(wxStyledTextCtrl* ctrl)
{
    // Use a distinct style to highlight the current line number
    wxColour default_bg_colour = ctrl->StyleGetBackground(wxSTC_STYLE_LINENUMBER);
    wxColour default_fg_colour = DrawingUtils::IsDark(default_bg_colour) ? default_bg_colour.ChangeLightness(120)
                                                                         : default_bg_colour.ChangeLightness(80);
    wxColour current_line_bg_colour = ctrl->StyleGetBackground(0);

    wxColour RED("RED");
    wxColour ORANGE("GOLD");
    wxColour GREEN("FOREST GREEN");

    bool is_dark = DrawingUtils::IsDark(current_line_bg_colour);
    if (is_dark) {
        current_line_bg_colour = current_line_bg_colour.ChangeLightness(110);
    } else {
        current_line_bg_colour = current_line_bg_colour.ChangeLightness(95);
    }
    wxColour MODIFIED_COLOUR = is_dark ? ORANGE : RED;

    ctrl->StyleSetForeground(STYLE_CURRENT_LINE, GetContrastColour(current_line_bg_colour));
    ctrl->StyleSetBackground(STYLE_CURRENT_LINE, current_line_bg_colour);

    // Only the number gets the colour of the change: a whole block of it is too loud in a dark scheme
    ctrl->StyleSetForeground(STYLE_CURRENT_LINE_MODIFIED, MODIFIED_COLOUR);
    ctrl->StyleSetBackground(STYLE_CURRENT_LINE_MODIFIED, current_line_bg_colour);

    ctrl->StyleSetForeground(STYLE_CURRENT_LINE_SAVED, GREEN);
    ctrl->StyleSetBackground(STYLE_CURRENT_LINE_SAVED, current_line_bg_colour);

    ctrl->StyleSetForeground(STYLE_NORMAL_LINE, default_fg_colour);
    ctrl->StyleSetBackground(STYLE_NORMAL_LINE, default_bg_colour);

    ctrl->StyleSetForeground(STYLE_MODIFIED_LINE, is_dark ? ORANGE : RED);
    ctrl->StyleSetBackground(STYLE_MODIFIED_LINE, default_bg_colour);

    ctrl->StyleSetForeground(STYLE_SAVED_LINE, GREEN);
    ctrl->StyleSetBackground(STYLE_SAVED_LINE, default_bg_colour);
}

void GetLineMarginColours(wxStyledTextCtrl* ctrl, wxColour* bg_colour, wxColour* fg_colour)
{
    // Use a distinct style to highlight the current line number
    *bg_colour = ctrl->StyleGetBackground(0);
    *fg_colour = *bg_colour;
    if (DrawingUtils::IsDark(*bg_colour)) {
        *fg_colour = bg_colour->ChangeLightness(125);
    } else {
        *fg_colour = bg_colour->ChangeLightness(70);
    }
}

/// Check to see if we have a .clang-format file in the workspace folder. If we do, read the
/// IndentWidth property

int GetWorkspaceIndentWidth()
{
    if (!clWorkspaceManager::Get().IsWorkspaceOpened()) {
        return wxNOT_FOUND;
    }
    return clWorkspaceManager::Get().GetWorkspace()->GetIndentWidth();
}

/// The indentation of the `.clang-format` file that is used for a C or C++ file, so typing gives the same result as the
/// formatter
std::optional<ClangFormatFile::Indentation> GetClangFormatIndentation(const wxFileName& filename)
{
    if (!FileExtManager::IsCxxFile(filename)) {
        return std::nullopt;
    }
    const std::filesystem::path path = ClangFormatFile::Find(std::filesystem::path{filename.GetPath().ToStdWstring()});
    wxString content;
    if (path.empty() || !FileUtils::ReadFileContent(wxFileName{path.wstring()}, content)) {
        return std::nullopt;
    }
    return ClangFormatFile::GetIndentation(content.ToStdString(wxConvUTF8));
}
} // namespace

//=====================================================================
clEditor::clEditor(wxWindow* parent)
    : m_popupIsOn(false)
    , m_isDragging(false)
    , m_modifyTime(0)
    , m_modificationCount(0)
    , m_isVisible(true)
    , m_hyperLinkIndicatroStart(wxNOT_FOUND)
    , m_hyperLinkIndicatroEnd(wxNOT_FOUND)
    , m_hightlightMatchedBraces(true)
    , m_autoAddMatchedCurlyBrace(false)
    , m_autoAddNormalBraces(false)
    , m_reloadingFile(false)
    , m_functionTip(nullptr)
    , m_calltip(nullptr)
    , m_lastCharEntered(0)
    , m_lastCharEnteredPos(0)
    , m_isFocused(true)
    , m_findBookmarksActive(false)
    , m_mgr(PluginManager::Get())
    , m_richTooltip(nullptr)
    , m_lastEndLine(0)
    , m_lastLineCount(0)
{
#if !CL_USE_NATIVEBOOK
    Hide();
#endif

    wxStyledTextCtrl::Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxNO_BORDER);

#ifdef __WXMSW__
    MSWSetWindowDarkTheme(this);
#endif

    Bind(wxEVT_IDLE, &clEditor::OnIdle, this);
    Bind(wxEVT_STC_CHARADDED, &clEditor::OnCharAdded, this);
    Bind(wxEVT_STC_MARGINCLICK, &clEditor::OnMarginClick, this);
    Bind(wxEVT_STC_CALLTIP_CLICK, &clEditor::OnCallTipClick, this);
    Bind(wxEVT_PROBLEM_TIP_FIX, &clEditor::OnProblemTipFix, this);
    Bind(wxEVT_PROBLEM_TIP_GOTO, &clEditor::OnProblemTipGoTo, this);
    Bind(wxEVT_STC_DWELLEND, &clEditor::OnDwellEnd, this);
    Bind(wxEVT_STC_START_DRAG, &clEditor::OnDragStart, this);
    Bind(wxEVT_STC_DO_DROP, &clEditor::OnDragEnd, this);
    Bind(wxEVT_STC_UPDATEUI, &clEditor::OnSciUpdateUI, this);
    Bind(wxEVT_STC_SAVEPOINTREACHED, &clEditor::OnSavePoint, this);
    Bind(wxEVT_STC_SAVEPOINTLEFT, &clEditor::OnSavePoint, this);
    Bind(wxEVT_STC_MODIFIED, &clEditor::OnChange, this);
    Bind(wxEVT_CONTEXT_MENU, &clEditor::OnContextMenu, this);
    Bind(wxEVT_KEY_DOWN, &clEditor::OnKeyDown, this);
    Bind(wxEVT_KEY_UP, &clEditor::OnKeyUp, this);
    Bind(wxEVT_LEFT_DOWN, &clEditor::OnLeftDown, this);
    Bind(wxEVT_MOTION, &clEditor::OnMotion, this);
    Bind(wxEVT_MOUSE_CAPTURE_LOST, &clEditor::OnCaptureLost, this);
    m_calltipTimer.SetOwner(this);
    Bind(wxEVT_TIMER, &clEditor::OnCalltipTimer, this, m_calltipTimer.GetId());
    Bind(wxEVT_MOUSEWHEEL, &clEditor::OnMouseWheel, this);
    Bind(wxEVT_LEFT_UP, &clEditor::OnLeftUp, this);
    Bind(wxEVT_LEAVE_WINDOW, &clEditor::OnLeaveWindow, this);
    Bind(wxEVT_KILL_FOCUS, &clEditor::OnFocusLost, this);
    Bind(wxEVT_SET_FOCUS, &clEditor::OnFocus, this);
    Bind(wxEVT_STC_DOUBLECLICK, &clEditor::OnLeftDClick, this);
    Bind(wxCMD_EVENT_REMOVE_MATCH_INDICATOR, &clEditor::OnRemoveMatchIndicator, this);
    Bind(wxEVT_FILE_MODIFIED, &clEditor::OnFileModifiedExternally, this);
    Bind(wxEVT_FILE_DELETED, &clEditor::OnFileDeleted, this);
    Bind(wxEVT_FILE_NOT_FOUND, &clEditor::OnFileNotFound, this);
    m_missingFileTimer.SetOwner(this);
    Bind(wxEVT_TIMER, &clEditor::OnMissingFileTimer, this, m_missingFileTimer.GetId());
    Bind(wxEVT_STC_ZOOM, &clEditor::OnZoom, this);
    m_bracketColouriser = std::make_unique<clBracketColouriser>(this);
    m_stickyScroll = new clStickyScroll(clMainFrame::Get()->GetMainBook(), this);
    UpdateOptions();
    PreferencesChanged();
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &clEditor::OnEditorConfigChanged, this);
    m_commandsProcessor.SetParent(this);

    SetDropTarget(new clEditorDropTarget(this));

    // User timer to check if we need to highlight markers
    m_timerHighlightMarkers = new wxTimer(this);
    m_timerHighlightMarkers->Start(100, true);

    Connect(m_timerHighlightMarkers->GetId(), wxEVT_TIMER, wxTimerEventHandler(clEditor::OnTimer), nullptr, this);

    ms_bookmarkShapes[wxT("Small Rectangle")] = wxSTC_MARK_SMALLRECT;
    ms_bookmarkShapes[wxT("Rounded Rectangle")] = wxSTC_MARK_ROUNDRECT;
    ms_bookmarkShapes[wxT("Small Arrow")] = wxSTC_MARK_ARROW;
    ms_bookmarkShapes[wxT("Circle")] = wxSTC_MARK_CIRCLE;
    ms_bookmarkShapes[wxT("Bookmark")] = wxSTC_MARK_BOOKMARK;

    SetSyntaxHighlight();
    CmdKeyClear(wxT('D'), wxSTC_KEYMOD_CTRL); // clear Ctrl+D because we use it for something else
    Connect(wxEVT_STC_DWELLSTART, wxStyledTextEventHandler(clEditor::OnDwellStart), nullptr, this);

    // Initialise the breakpt-marker array
    FillBPtoMarkerArray();

    // set EOL mode for the newly created file
    int eol = GetEOLByOS();
    int alternate_eol = GetEOLByContent();
    if (alternate_eol != wxNOT_FOUND) {
        eol = alternate_eol;
    }
    SetEOLMode(eol);

    // Create the various tip windows
    m_functionTip = new clEditorTipWindow(this);
    m_disableSmartIndent = GetOptions()->GetDisableSmartIndent();

    m_deltas = new EditorDeltasHolder;
    EventNotifier::Get()->Connect(
        wxCMD_EVENT_ENABLE_WORD_HIGHLIGHT, wxCommandEventHandler(clEditor::OnHighlightWordChecked), nullptr, this);
    EventNotifier::Get()->Bind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clEditor::OnColoursAndFontsUpdated, this);
    EventNotifier::Get()->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &clEditor::OnActiveEditorChanged, this);
    Bind(wxEVT_COMMAND_MENU_SELECTED,
         wxCommandEventHandler(clEditor::OnChangeActiveBookmarkType),
         this,
         XRCID("BookmarkTypes[start]"),
         XRCID("BookmarkTypes[end]"));

    // Use the same zoom level as the other editors
    SetZoomFactor(GetGlobalZoomFactor());

    // Notify that this instance is being instantiated
    clCommandEvent initEvent(wxEVT_EDITOR_INITIALIZING);
    initEvent.SetEventObject(this);
    EventNotifier::Get()->ProcessEvent(initEvent);
}

clEditor::~clEditor()
{
    // Report file-close event
    NotifyFileClosed(GetRemotePathOrLocal());
    wxDELETE(m_richTooltip);
    EventNotifier::Get()->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &clEditor::OnActiveEditorChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &clEditor::OnEditorConfigChanged, this);

    EventNotifier::Get()->Disconnect(
        wxCMD_EVENT_ENABLE_WORD_HIGHLIGHT, wxCommandEventHandler(clEditor::OnHighlightWordChecked), nullptr, this);
    EventNotifier::Get()->Unbind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clEditor::OnColoursAndFontsUpdated, this);
    Unbind(wxEVT_COMMAND_MENU_SELECTED,
           wxCommandEventHandler(clEditor::OnChangeActiveBookmarkType),
           this,
           XRCID("BookmarkTypes[start]"),
           XRCID("BookmarkTypes[end]"));

    // free the timer
    Disconnect(m_timerHighlightMarkers->GetId(), wxEVT_TIMER, wxTimerEventHandler(clEditor::OnTimer), nullptr, this);
    m_timerHighlightMarkers->Stop();
    wxDELETE(m_timerHighlightMarkers);

    // find deltas
    wxDELETE(m_deltas);

    if (this->HasCapture()) {
        this->ReleaseMouse();
    }
}

time_t clEditor::GetFileLastModifiedTime() const { return FileUtils::GetFileModificationTime(m_fileName); }

void clEditor::SetSyntaxHighlight(const wxString& lexerName)
{
    ClearDocumentStyle();
    m_context = ContextManager::Get()->NewContext(this, lexerName);

    // Apply the lexer fonts and colours before we call
    // "SetProperties". (SetProperties function needs the correct font for
    // some of its settings)
    LexerConf::Ptr_t lexer = ColoursAndFontsManager::Get().GetLexer(lexerName);
    if (lexer) {
        lexer->Apply(this, true);
    }
    CallAfter(&clEditor::SetProperties);

    SetEOL();
    m_context->SetActive();
    m_context->ApplySettings();

    SetCurrentLineMarginStyle(GetCtrl());
    CallAfter(&clEditor::UpdateColours);
}

void clEditor::SetSyntaxHighlight(bool bUpdateColors)
{
    ClearDocumentStyle();
    m_context = ContextManager::Get()->NewContextByFileName(this, m_fileName);

    CallAfter(&clEditor::SetProperties);

    m_context->SetActive();
    m_context->ApplySettings();
    if (bUpdateColors) {
        UpdateColours();
    }
    SetCurrentLineMarginStyle(GetCtrl());
}

// Fills the struct array that marries breakpoint type to marker and mask
void clEditor::FillBPtoMarkerArray()
{
    BPtoMarker bpm;
    bpm.bp_type = BP_type_break;
    bpm.marker = smt_breakpoint;
    bpm.mask = mmt_breakpoint;
    bpm.marker_disabled = smt_bp_disabled;
    bpm.mask_disabled = mmt_bp_disabled;
    m_BPstoMarkers.push_back(bpm);

    BPtoMarker bpcmdm;
    bpcmdm.bp_type = BP_type_cmdlistbreak;
    bpcmdm.marker = smt_bp_cmdlist;
    bpcmdm.mask = mmt_bp_cmdlist;
    bpcmdm.marker_disabled = smt_bp_cmdlist_disabled;
    bpcmdm.mask_disabled = mmt_bp_cmdlist_disabled;
    m_BPstoMarkers.push_back(bpcmdm);

    BPtoMarker bpcondm;
    bpcondm.bp_type = BP_type_condbreak;
    bpcondm.marker = smt_cond_bp;
    bpcondm.mask = mmt_cond_bp;
    bpcondm.marker_disabled = smt_cond_bp_disabled;
    bpcondm.mask_disabled = mmt_cond_bp_disabled;
    m_BPstoMarkers.push_back(bpcondm);

    BPtoMarker bpignm;
    bpignm.bp_type = BP_type_ignoredbreak;
    bpignm.marker = bpignm.marker_disabled = smt_bp_ignored;
    bpignm.mask = bpignm.mask_disabled = mmt_bp_ignored; // Enabled/disabled are the same
    m_BPstoMarkers.push_back(bpignm);

    BPtoMarker logpoint;
    logpoint.bp_type = BP_type_logpoint;
    logpoint.marker = smt_logpoint;
    logpoint.mask = mmt_logpoint;
    logpoint.marker_disabled = smt_logpoint_disabled;
    logpoint.mask_disabled = mmt_logpoint_disabled;
    m_BPstoMarkers.push_back(logpoint);

    bpm.bp_type = BP_type_tempbreak;
    m_BPstoMarkers.push_back(bpm); // Temp is the same as non-temp
}

// Looks for a struct for this breakpoint-type
BPtoMarker clEditor::GetMarkerForBreakpt(enum BreakpointType bp_type)
{
    std::vector<BPtoMarker>::iterator iter = m_BPstoMarkers.begin();
    for (; iter != m_BPstoMarkers.end(); ++iter) {
        if ((*iter).bp_type == bp_type) {
            return *iter;
        }
    }
    clLogMessage(wxT("Breakpoint type not in vector!?"));
    return *iter;
}

void clEditor::SetCaretAt(long pos) { clSTCHelper::SetCaretAt(this, pos); }

/// Setup some scintilla properties
void clEditor::SetProperties()
{
#ifndef __WXMSW__
    UsePopUp(false);
#else
    UsePopUp(0);
#endif

    m_lastEndLine = wxNOT_FOUND;
    m_editorState = {};
    m_lastLineCount = 0;

    SetRectangularSelectionModifier(wxSTC_KEYMOD_CTRL);
    SetAdditionalSelectionTyping(true);
    OptionsConfigPtr options = GetOptions();
    CallTipUseStyle(1);
    int lineSpacing = clConfig::Get().Read("extra_line_spacing", 0);
    SetExtraAscent(lineSpacing);
    SetExtraDescent(lineSpacing);
    CallTipSetBackground(clSystemSettings::GetColour(wxSYS_COLOUR_INFOBK));
    CallTipSetForeground(clSystemSettings::GetColour(wxSYS_COLOUR_INFOTEXT));
    MarkerEnableHighlight(options->IsHighlightFoldWhenActive());

    m_hightlightMatchedBraces = options->GetHighlightMatchedBraces();
    m_autoAddMatchedCurlyBrace = options->GetAutoAddMatchedCurlyBraces();
    m_autoAddNormalBraces = options->GetAutoAddMatchedNormalBraces();
    m_smartParen = options->IsSmartParen();
    m_disableSmartIndent = options->GetDisableSmartIndent();
    m_disableSemicolonShift = options->GetDisableSemicolonShift();
    SetMultipleSelection(true);
    SetMultiPaste(1);

    if (!m_hightlightMatchedBraces) {
        wxStyledTextCtrl::BraceHighlight(wxSTC_INVALID_POSITION, wxSTC_INVALID_POSITION);
        SetHighlightGuide(0);
    }

    SetVirtualSpaceOptions(options->HasOption(OptionsConfig::Opt_AllowCaretAfterEndOfLine) ? 2 : 1);
    SetCaretStyle(options->HasOption(OptionsConfig::Opt_UseBlockCaret) ? wxSTC_CARETSTYLE_BLOCK
                                                                       : wxSTC_CARETSTYLE_LINE);
    SetWrapMode(options->GetWordWrap() ? wxSTC_WRAP_WORD : wxSTC_WRAP_NONE);
    // The horizontal scroll bar is as wide as the longest line that was shown. Without this it stops after 2000
    // pixels, and only the keyboard reaches the end of a longer line
    SetScrollWidth(1);
    SetScrollWidthTracking(true);
    SetViewWhiteSpace(options->GetShowWhitespaces());
    SetMouseDwellTime(500);
    SetProperty(wxT("fold"), wxT("1"));
    SetProperty(wxT("fold.html"), wxT("1"));
    SetProperty(wxT("fold.comment"), wxT("1"));

    SetProperty(wxT("fold.at.else"), options->GetFoldAtElse() ? wxT("1") : wxT("0"));
    SetProperty(wxT("fold.preprocessor"), options->GetFoldPreprocessor() ? wxT("1") : wxT("0"));
    SetProperty(wxT("fold.compact"), options->GetFoldCompact() ? wxT("1") : wxT("0"));

    // Fold and comments as well
    SetProperty(wxT("fold.comment"), wxT("1"));
    SetProperty("fold.hypertext.comment", "1");
    SetModEventMask(wxSTC_MOD_DELETETEXT | wxSTC_MOD_INSERTTEXT | wxSTC_PERFORMED_UNDO | wxSTC_PERFORMED_REDO |
                    wxSTC_MOD_BEFOREDELETE | wxSTC_MOD_CHANGESTYLE);

    int caretSlop = 1;
    int caretZone = 20;
    int caretStrict = 0;
    int caretEven = 0;
    int caretJumps = 0;

    SetXCaretPolicy(caretStrict | caretSlop | caretEven | caretJumps, caretZone);

    caretSlop = 1;
    caretZone = 1;
    caretStrict = 4;
    caretEven = 8;
    caretJumps = 0;
    SetYCaretPolicy(caretStrict | caretSlop | caretEven | caretJumps, caretZone);

    // Set the caret width
    SetCaretWidth(options->GetCaretWidth());
    SetCaretPeriod(options->GetCaretBlinkPeriod());
    SetMarginLeft(1);

    // Mark current line
    SetCaretLineVisible(options->GetHighlightCaretLine());
#if wxCHECK_VERSION(3, 3, 0)
    if (options->IsHighlightCaretLineWithColour()) {
        SetCaretLineBackground(options->GetCaretLineColour());
        SetCaretLineBackAlpha(options->GetCaretLineAlpha());
        SetCaretLineFrame(0);

    } else {
        bool is_dark = IsDefaultFgColourDark(this);
        SetCaretLineBackground(is_dark ? wxColour("GRAY") : wxColour("LIGHT GRAY"));
        SetCaretLineBackAlpha(wxSTC_ALPHA_NOALPHA);
        SetCaretLineFrame(1);
    }
#else
    SetCaretLineBackground(options->GetCaretLineColour());
    SetCaretLineBackAlpha(options->GetCaretLineAlpha());
#endif

    SetFoldFlags(options->GetUnderlineFoldLine()
                     ? wxSTC_FOLDFLAG_LINEAFTER_CONTRACTED | wxSTC_FOLDFLAG_LINEBEFORE_CONTRACTED
                     : 0);
    SetEndAtLastLine(!options->GetScrollBeyondLastLine());

    //------------------------------------------
    // Margin settings
    //------------------------------------------

    SetMarginCount(LAST_MARGIN_ID + 1);

    // symbol margin
    SetMarginType(SYMBOLS_MARGIN_ID, wxSTC_MARGIN_SYMBOL);
    SetMarginCursor(SYMBOLS_MARGIN_ID, 8);

    // Line numbers
    if (options->IsLineNumberHighlightCurrent()) {
        SetMarginType(NUMBER_MARGIN_ID, wxSTC_MARGIN_RTEXT);
    } else {
        SetMarginType(NUMBER_MARGIN_ID, wxSTC_MARGIN_NUMBER);
    }

    // line number margin displays every thing but folding, bookmarks and breakpoint
    SetMarginMask(NUMBER_MARGIN_ID,
                  ~(mmt_folds | mmt_all_bookmarks | mmt_indicator | mmt_compiler | mmt_all_breakpoints |
                    mmt_line_marker | mmt_all_git | mmt_hover_breakpoint | mmt_all_light_bulbs));

    // The changes since the last commit. The git plugin adds the markers
    SetupChangesMargin();

    m_trackChanges = GetOptions()->IsTrackChanges();
    if (!m_trackChanges) {
        m_modifiedLines.clear();
    }

    // Separators
    SetMarginType(SYMBOLS_MARGIN_SEP_ID, wxSTC_MARGIN_COLOUR);
    SetMarginMask(SYMBOLS_MARGIN_SEP_ID, 0);
    SetMarginWidth(SYMBOLS_MARGIN_SEP_ID, FromDIP(1));

    wxColour bgColour = StyleGetBackground(0);
    SetMarginBackground(SYMBOLS_MARGIN_SEP_ID,
                        DrawingUtils::IsDark(bgColour) ? bgColour.ChangeLightness(120) : bgColour.ChangeLightness(60));

    // Set margins' width
    SetMarginWidth(SYMBOLS_MARGIN_ID,
                   options->GetDisplayBookmarkMargin() ? FromDIP(SYMBOLS_MARGIN_WIDTH) : 0); // Symbol margin

    // allow everything except for the folding symbols, the git changes and the run icon: they have their own margins
    SetMarginMask(SYMBOLS_MARGIN_ID, ~(mmt_folds | mmt_all_git | mmt_run_main | mmt_all_light_bulbs));

    // the light bulbs
    SetMarginType(BULB_MARGIN_ID, wxSTC_MARGIN_SYMBOL);
    SetMarginMask(BULB_MARGIN_ID, mmt_all_light_bulbs);
    SetMarginSensitive(BULB_MARGIN_ID, true);
    SetMarginCursor(BULB_MARGIN_ID, 8);
    UpdateBulbMargin();

    // the run icon
    SetMarginType(RUN_MARGIN_ID, wxSTC_MARGIN_SYMBOL);
    SetMarginMask(RUN_MARGIN_ID, mmt_run_main);
    SetMarginSensitive(RUN_MARGIN_ID, true);
    SetMarginCursor(RUN_MARGIN_ID, 8);
    UpdateRunMargin();

    // Show number margin according to settings.
    UpdateLineNumberMarginWidth();

    // Mark fold margin & symbols margins as sensitive
    SetMarginSensitive(SYMBOLS_MARGIN_ID, true);

    // Right margin
    SetEdgeMode(options->IsShowRightMarginIndicator() ? wxSTC_EDGE_LINE : wxSTC_EDGE_NONE);
    SetEdgeColumn(options->GetRightMarginColumn());
    wxColour bg_colour = StyleGetBackground(0);
    SetEdgeColour(DrawingUtils::IsDark(bg_colour) ? bg_colour.ChangeLightness(110) : bg_colour.ChangeLightness(80));

    //---------------------------------------------------
    // Fold settings
    //---------------------------------------------------
    SetMarginCursor(FOLD_MARGIN_ID, 8);
    StyleSetBackground(wxSTC_STYLE_FOLDDISPLAYTEXT, StyleGetBackground(wxSTC_STYLE_DEFAULT));
    StyleSetForeground(wxSTC_STYLE_FOLDDISPLAYTEXT, DrawingUtils::IsDark(bg_colour) ? "YELLOW" : "ORANGE");

    // Determine the folding symbols colours
    wxColour foldFgColour = wxColor(0xff, 0xff, 0xff);
    wxColour foldBgColour = wxColor(0x80, 0x80, 0x80);
    LexerConf::Ptr_t lexer = ColoursAndFontsManager::Get().GetLexer(GetContext()->GetName());
    if (lexer) {
        const StyleProperty& sp = lexer->GetProperty(SEL_TEXT_ATTR_ID);
        m_selTextBgColour = sp.GetBgColour();
        m_selTextColour = sp.GetFgColour();
    } else {
        m_selTextBgColour = StyleGetBackground(0);
        m_selTextColour = StyleGetForeground(0);
    }
    MarkerDefine(smt_line_marker, wxSTC_MARK_LEFTRECT, StyleGetForeground(0));

    if (lexer && lexer->IsDark()) {
        const StyleProperty& defaultProperty = lexer->GetProperty(0);
        if (!defaultProperty.IsNull()) {
            foldFgColour = wxColour(defaultProperty.GetBgColour()).ChangeLightness(130);
            foldBgColour = wxColour(defaultProperty.GetBgColour());
        }
    } else if (lexer) {
        const StyleProperty& defaultProperty = lexer->GetProperty(0);
        if (!defaultProperty.IsNull()) {
            foldFgColour = wxColour(defaultProperty.GetBgColour()).ChangeLightness(70);
            foldBgColour = wxColour(defaultProperty.GetBgColour());
        }
    }

    // ===------------------------------------------------------------
    // Folding setup
    // ===------------------------------------------------------------
    SetMarginMask(FOLD_MARGIN_ID, wxSTC_MASK_FOLDERS);
    SetMarginType(FOLD_MARGIN_ID, wxSTC_MARGIN_SYMBOL);
    SetMarginSensitive(FOLD_MARGIN_ID, true);
    SetMarginWidth(FOLD_MARGIN_ID, options->GetDisplayFoldMargin() ? FromDIP(FOLD_MARGIN_WIDTH) : 0);
    StyleSetBackground(FOLD_MARGIN_ID, StyleGetBackground(wxSTC_STYLE_DEFAULT));

    bool fold_arrows = false;
    if (options->GetFoldStyle() == wxT("Flatten Tree Square Headers")) {
        DefineMarker(wxSTC_MARKNUM_FOLDEROPEN, wxSTC_MARK_BOXMINUS, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDER, wxSTC_MARK_BOXPLUS, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERSUB, wxSTC_MARK_VLINE, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERTAIL, wxSTC_MARK_LCORNER, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDEREND, wxSTC_MARK_BOXPLUSCONNECTED, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDEROPENMID, wxSTC_MARK_BOXMINUSCONNECTED, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERMIDTAIL, wxSTC_MARK_TCORNER, foldFgColour, foldBgColour);

    } else if (options->GetFoldStyle() == wxT("Flatten Tree Circular Headers")) {
        DefineMarker(wxSTC_MARKNUM_FOLDEROPEN, wxSTC_MARK_CIRCLEMINUS, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDER, wxSTC_MARK_CIRCLEPLUS, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERSUB, wxSTC_MARK_VLINE, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERTAIL, wxSTC_MARK_LCORNERCURVE, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDEREND, wxSTC_MARK_CIRCLEPLUSCONNECTED, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDEROPENMID, wxSTC_MARK_CIRCLEMINUSCONNECTED, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERMIDTAIL, wxSTC_MARK_TCORNER, foldFgColour, foldBgColour);

    } else if (options->GetFoldStyle() == wxT("Simple")) {
        DefineMarker(wxSTC_MARKNUM_FOLDEROPEN, wxSTC_MARK_MINUS, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDER, wxSTC_MARK_PLUS, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERSUB, wxSTC_MARK_BACKGROUND, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERTAIL, wxSTC_MARK_BACKGROUND, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDEREND, wxSTC_MARK_PLUS, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDEROPENMID, wxSTC_MARK_MINUS, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERMIDTAIL, wxSTC_MARK_BACKGROUND, foldFgColour, foldBgColour);

    } else { // use wxT("Arrows") as the default
        DefineMarker(wxSTC_MARKNUM_FOLDEROPEN, wxSTC_MARK_ARROWDOWN, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDER, wxSTC_MARK_ARROW, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERSUB, wxSTC_MARK_BACKGROUND, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERTAIL, wxSTC_MARK_BACKGROUND, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDEREND, wxSTC_MARK_ARROW, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDEROPENMID, wxSTC_MARK_ARROWDOWN, foldFgColour, foldBgColour);
        DefineMarker(wxSTC_MARKNUM_FOLDERMIDTAIL, wxSTC_MARK_BACKGROUND, foldFgColour, foldBgColour);
        fold_arrows = true;
    }

    // The arrows of open blocks are visible only while the mouse is over the margins
    m_foldArrowsOnHover = fold_arrows;
    m_foldArrowsShown = true;
    ShowFoldArrows(false);

    // Set the highlight colour for the folding
    const wxColour& foldHighlightColour =
        lexer->IsDark() ? options->GetFoldHighlightColourDark() : options->GetFoldHighlightColourLight();
    for (int i = wxSTC_MARKNUM_FOLDEREND; i <= wxSTC_MARKNUM_FOLDEROPEN; ++i) {
        MarkerSetBackgroundSelected(i, foldHighlightColour);
    }

    // Bookmark
    int marker = wxSTC_MARK_BOOKMARK;
    auto iter = ms_bookmarkShapes.find(options->GetBookmarkShape());
    if (iter != ms_bookmarkShapes.end()) {
        marker = iter->second;
    }

    for (size_t bmt = smt_FIRST_BMK_TYPE; bmt <= smt_LAST_BMK_TYPE; ++bmt) {
        MarkerDefine(bmt, marker);
        MarkerSetBackground(bmt, options->GetBookmarkBgColour(bmt - smt_FIRST_BMK_TYPE));
        MarkerSetForeground(bmt, options->GetBookmarkFgColour(bmt - smt_FIRST_BMK_TYPE));
    }

    // all bookmarks
    for (size_t bmt = smt_FIRST_BMK_TYPE; bmt <= smt_line_marker; ++bmt) {
        MarkerSetAlpha(bmt, 30);
    }

    // Breakpoints
    for (size_t bmt = smt_FIRST_BP_TYPE; bmt <= smt_LAST_BP_TYPE; ++bmt) {
        MarkerSetBackground(smt_breakpoint, "RED");
        MarkerSetAlpha(smt_breakpoint, 30);
    }

    wxColour breakpointColour = wxColour("#FF5733");
    wxColour disabledColour = breakpointColour.ChangeLightness(165);
    wxColour defaultBgColour = StyleGetBackground(0); // Default style background colour

    MarkerDefine(smt_breakpoint, wxSTC_MARK_CIRCLE);
    this->MarkerSetBackground(smt_breakpoint, breakpointColour);
    this->MarkerSetForeground(smt_breakpoint, breakpointColour);

    MarkerDefine(smt_bp_disabled, wxSTC_MARK_CIRCLE);
    this->MarkerSetBackground(smt_bp_disabled, disabledColour);
    this->MarkerSetForeground(smt_bp_disabled, disabledColour);

    // A breakpoint that does not always stop (condition, hit count) or that has commands: a circle with a plus. A
    // letter from wxSTC_MARK_CHARACTER is drawn so small that nobody can see it
    MarkerDefine(smt_bp_cmdlist, wxSTC_MARK_CIRCLEPLUS, breakpointColour, defaultBgColour);
    MarkerDefine(smt_bp_cmdlist_disabled, wxSTC_MARK_CIRCLEPLUS, disabledColour, defaultBgColour);
    MarkerDefine(smt_bp_ignored, wxSTC_MARK_CIRCLEPLUS, breakpointColour, defaultBgColour);
    MarkerDefine(smt_cond_bp, wxSTC_MARK_CIRCLEPLUS, breakpointColour, defaultBgColour);
    MarkerDefine(smt_cond_bp_disabled, wxSTC_MARK_CIRCLEPLUS, disabledColour, defaultBgColour);

    MarkerDefine(smt_logpoint, wxSTC_MARK_ROUNDRECT, breakpointColour, breakpointColour);
    MarkerDefine(smt_logpoint_disabled, wxSTC_MARK_ROUNDRECT, disabledColour, disabledColour);

    // A faint breakpoint
    MarkerDefine(smt_hover_breakpoint, wxSTC_MARK_CIRCLE);
    const wxColour faintColour(wxColour::AlphaBlend(breakpointColour.Red(), defaultBgColour.Red(), 0.45),
                               wxColour::AlphaBlend(breakpointColour.Green(), defaultBgColour.Green(), 0.45),
                               wxColour::AlphaBlend(breakpointColour.Blue(), defaultBgColour.Blue(), 0.45));
    MarkerSetBackground(smt_hover_breakpoint, faintColour);
    MarkerSetForeground(smt_hover_breakpoint, faintColour);

    // The "run" icon next to main(). Without the symbols margin, the marker would colour the whole line
    const wxColour runColour("#2EA043");
    const int runMarker = options->GetDisplayBookmarkMargin() ? wxSTC_MARK_ARROW : wxSTC_MARK_EMPTY;
    MarkerDefine(smt_run_main, runMarker, runColour, runColour);
    SetMarginMask(NUMBER_MARGIN_ID, GetMarginMask(NUMBER_MARGIN_ID) & ~mmt_run_main);

    if (options->HasOption(OptionsConfig::Opt_Mark_Debugger_Line)) {
        MarkerDefine(smt_indicator, wxSTC_MARK_BACKGROUND, wxNullColour, options->GetDebuggerMarkerLine());
        MarkerSetAlpha(smt_indicator, 50);

    } else {
        MarkerDefine(smt_indicator, wxSTC_MARK_SHORTARROW);
        wxColour debuggerMarkerColour(136, 170, 0);
        MarkerSetBackground(smt_indicator, debuggerMarkerColour);
        MarkerSetForeground(smt_indicator, debuggerMarkerColour.ChangeLightness(50));
    }

    // warning and error markers
    MarkerDefine(smt_warning, wxSTC_MARK_SHORTARROW);
    MarkerSetForeground(smt_error, wxColor(128, 128, 0));
    MarkerSetBackground(smt_warning, wxColor(255, 215, 0));
    MarkerDefine(smt_error, wxSTC_MARK_SHORTARROW);
    MarkerSetForeground(smt_error, wxColor(128, 0, 0));
    MarkerSetBackground(smt_error, wxColor(255, 0, 0));

    CallTipSetBackground(clSystemSettings::GetColour(wxSYS_COLOUR_INFOBK));
    CallTipSetForeground(clSystemSettings::GetColour(wxSYS_COLOUR_INFOTEXT));

    SetTwoPhaseDraw(true);

#ifdef __WXMSW__
    SetBufferedDraw(true);
#endif

#if defined(__WXMAC__)
    // turning off these two greatly improves performance
    // on Mac
    SetLayoutCache(wxSTC_CACHE_DOCUMENT);
#else
    SetLayoutCache(wxSTC_CACHE_PAGE);
#endif

    // indentation settings
    SetTabIndents(true);
    SetBackSpaceUnIndents(true);

    // Should we use spaces or tabs for indenting?
    // Usually we will ask the configuration, however
    // when using Makefile we _must_ use the TABS
    SetUseTabs(FileExtManager::GetType(GetFileName().GetFullName()) == FileExtManager::TypeMakefile
                   ? true
                   : options->GetIndentUsesTabs());

    size_t tabWidth = options->GetTabWidth();
    SetTabWidth(tabWidth);

    size_t indentWidth = options->GetIndentWidth();
    SetIndent(indentWidth);

    if (clConfig::Get().Read(kConfigUseClangFormatFile, true)) {
        int workspace_indent_width = GetWorkspaceIndentWidth();
        if (workspace_indent_width != wxNOT_FOUND) {
            SetTabWidth(workspace_indent_width);
            SetIndent(workspace_indent_width);
        }
        const auto indentation = IsRemoteFile() ? std::nullopt : GetClangFormatIndentation(GetFileName());
        if (indentation.has_value()) {
            SetUseTabs(indentation->use_tabs);
            SetTabWidth(indentation->width);
            SetIndent(indentation->width);
        }
    }

    SetIndentationGuides(options->GetShowIndentationGuidelines() ? 3 : 0);
    // Many themes draw the guides with the background colour, so they can not be seen. Use a colour that is close to
    // it, and a stronger one for the guide of the matching braces (it is drawn with the "brace light" style)
    {
        const wxColour text_bg_colour = StyleGetBackground(wxSTC_STYLE_DEFAULT);
        const bool is_dark = DrawingUtils::IsDark(text_bg_colour);
        StyleSetForeground(wxSTC_STYLE_INDENTGUIDE, text_bg_colour.ChangeLightness(is_dark ? 130 : 80));
        StyleSetBackground(wxSTC_STYLE_INDENTGUIDE, text_bg_colour);
    }

    m_bracketColouriser->SetEnabled(clConfig::Get().Read(kConfigBracketPairColours, true));
    m_bracketColouriser->UpdateStyles();
    if (m_stickyScroll) {
        m_stickyScroll->SetEnabled(clConfig::Get().Read(kConfigStickyScroll, true));
        m_stickyScroll->UpdateStyles();
    }
    if (InlayHintsView::IsEnabled()) {
        InlayHintsView::Redraw(this);
        m_inlayHints = {}; // they may have been enabled now
    } else {
        InlayHintsView::Clear(this);
    }

    size_t frame_flags = clMainFrame::Get()->GetFrameGeneralInfo().GetFlags();
    SetViewEOL(frame_flags & CL_SHOW_EOL ? true : false);

    IndicatorSetUnder(1, true);
    IndicatorSetUnder(INDICATOR_HYPERLINK, true);
    IndicatorSetUnder(INDICATOR_MATCH, false);
    IndicatorSetUnder(INDICATOR_DEBUGGER, true);

    bool isDarkTheme = (lexer && lexer->IsDark());
    auto indicator_style = isDarkTheme ? wxSTC_INDIC_BOX : wxSTC_INDIC_ROUNDBOX;
    SetUserIndicatorStyleAndColour(
        isDarkTheme ? wxSTC_INDIC_COMPOSITIONTHICK : wxSTC_INDIC_ROUNDBOX, isDarkTheme ? "PINK" : "RED");

    wxColour highlight_colour{*wxGREEN};
    wxString val2 = EditorConfigST::Get()->GetString(wxT("WordHighlightColour"));
    if (!val2.empty()) {
        highlight_colour = wxColour(val2);
    }

    wxColour hover_highlight_colour = highlight_colour.ChangeLightness(150);

    int ALPHA = 100;
    if (isDarkTheme) {
        ALPHA = wxSTC_ALPHA_OPAQUE;
    }

    // The uses of the symbol at the caret: a box behind the text, stronger where the symbol gets a new value
    IndicatorSetUnder(INDICATOR_SYMBOL_HIGHLIGHT, true);
    IndicatorSetStyle(INDICATOR_SYMBOL_HIGHLIGHT, wxSTC_INDIC_STRAIGHTBOX);
    IndicatorSetForeground(INDICATOR_SYMBOL_HIGHLIGHT, isDarkTheme ? wxColour(140, 140, 140) : wxColour(110, 110, 110));
    IndicatorSetAlpha(INDICATOR_SYMBOL_HIGHLIGHT, 60);
    IndicatorSetOutlineAlpha(INDICATOR_SYMBOL_HIGHLIGHT, 60);
    IndicatorSetUnder(INDICATOR_SYMBOL_WRITE_HIGHLIGHT, true);
    IndicatorSetStyle(INDICATOR_SYMBOL_WRITE_HIGHLIGHT, wxSTC_INDIC_STRAIGHTBOX);
    IndicatorSetForeground(
        INDICATOR_SYMBOL_WRITE_HIGHLIGHT, isDarkTheme ? wxColour(80, 150, 220) : wxColour(0, 100, 200));
    IndicatorSetAlpha(INDICATOR_SYMBOL_WRITE_HIGHLIGHT, 60);
    IndicatorSetOutlineAlpha(INDICATOR_SYMBOL_WRITE_HIGHLIGHT, 90);

    // Unused names: the text is between black or white and the background
    const wxColour default_bg = StyleGetBackground(wxSTC_STYLE_DEFAULT);
    const wxColour default_text = DrawingUtils::IsDark(default_bg) ? *wxWHITE : *wxBLACK;
    constexpr double kUnusedCodeOpacity = 0.45;
    IndicatorSetStyle(INDICATOR_UNUSED_CODE, wxSTC_INDIC_TEXTFORE);
    IndicatorSetForeground(INDICATOR_UNUSED_CODE,
                           wxColour(wxColour::AlphaBlend(default_text.Red(), default_bg.Red(), kUnusedCodeOpacity),
                                    wxColour::AlphaBlend(default_text.Green(), default_bg.Green(), kUnusedCodeOpacity),
                                    wxColour::AlphaBlend(default_text.Blue(), default_bg.Blue(), kUnusedCodeOpacity)));

    // The problems that the language server found
    // Red: an error to fix by hand. Magenta: an error with a fix that can be trusted. Yellow: a warning
    const wxColour fixable_colour = DrawingUtils::IsDark(default_bg) ? wxColour("#E879F9") : wxColour("#C026D3");
    const std::tuple<int, wxColour, int> underlines[] = {
        {INDICATOR_PROBLEM_WARNING, clTheme::Get(clThemeColour::kWarning), 110},
        {INDICATOR_PROBLEM_ERROR, clTheme::Get(clThemeColour::kError), 160},
        {INDICATOR_PROBLEM_FIXABLE, fixable_colour, 160}};
    for (const auto& [indicator, colour, width] : underlines) {
        IndicatorSetStyle(indicator, wxSTC_INDIC_SQUIGGLE);
        IndicatorSetForeground(indicator, colour);
        IndicatorSetUnder(indicator, true);
        // Scintilla: the width of the line in 1/100 of a pixel
        SendMsg(SCI_INDICSETSTROKEWIDTH, indicator, FromDIP(width));
    }

    IndicatorSetForeground(1, options->GetBookmarkBgColour(smt_find_bookmark - smt_FIRST_BMK_TYPE));
    IndicatorSetForeground(INDICATOR_WORD_HIGHLIGHT, highlight_colour);
    IndicatorSetStyle(INDICATOR_WORD_HIGHLIGHT, indicator_style);
    IndicatorSetAlpha(INDICATOR_WORD_HIGHLIGHT, ALPHA);

    // The same orange as in other editors. It is behind the text, so the text stays easy to read
    IndicatorSetUnder(INDICATOR_FIND_BAR_WORD_HIGHLIGHT, true);
    IndicatorSetStyle(INDICATOR_FIND_BAR_WORD_HIGHLIGHT, wxSTC_INDIC_STRAIGHTBOX);
    IndicatorSetForeground(INDICATOR_FIND_BAR_WORD_HIGHLIGHT, wxColour(234, 92, 0));
    IndicatorSetAlpha(INDICATOR_FIND_BAR_WORD_HIGHLIGHT, 85);
    IndicatorSetOutlineAlpha(INDICATOR_FIND_BAR_WORD_HIGHLIGHT, 130);

    IndicatorSetUnder(INDICATOR_CONTEXT_WORD_HIGHLIGHT, !isDarkTheme);
    IndicatorSetStyle(INDICATOR_CONTEXT_WORD_HIGHLIGHT, indicator_style);
    IndicatorSetForeground(INDICATOR_CONTEXT_WORD_HIGHLIGHT, isDarkTheme ? "WHITE" : "BLACK");
    IndicatorSetAlpha(INDICATOR_CONTEXT_WORD_HIGHLIGHT, ALPHA);

    IndicatorSetStyle(INDICATOR_HYPERLINK, wxSTC_INDIC_PLAIN);
    IndicatorSetStyle(INDICATOR_MATCH, indicator_style);
    IndicatorSetForeground(INDICATOR_MATCH, wxT("GREY"));

    IndicatorSetStyle(INDICATOR_DEBUGGER, indicator_style);
    IndicatorSetForeground(INDICATOR_DEBUGGER, wxT("GREY"));

    CmdKeyClear(wxT('L'), wxSTC_KEYMOD_CTRL); // clear Ctrl+D because we use it for something else

    // Set CamelCase caret movement
    if (options->GetCaretUseCamelCase()) {
        // selection
        CmdKeyAssign(wxSTC_KEY_LEFT, wxSTC_KEYMOD_CTRL | wxSTC_KEYMOD_SHIFT, wxSTC_CMD_WORDPARTLEFTEXTEND);
        CmdKeyAssign(wxSTC_KEY_RIGHT, wxSTC_KEYMOD_CTRL | wxSTC_KEYMOD_SHIFT, wxSTC_CMD_WORDPARTRIGHTEXTEND);

        // movement
        CmdKeyAssign(wxSTC_KEY_LEFT, wxSTC_KEYMOD_CTRL, wxSTC_CMD_WORDPARTLEFT);
        CmdKeyAssign(wxSTC_KEY_RIGHT, wxSTC_KEYMOD_CTRL, wxSTC_CMD_WORDPARTRIGHT);
    } else {
        // selection
        CmdKeyAssign(wxSTC_KEY_LEFT, wxSTC_KEYMOD_CTRL | wxSTC_KEYMOD_SHIFT, wxSTC_CMD_WORDLEFTEXTEND);
        CmdKeyAssign(wxSTC_KEY_RIGHT, wxSTC_KEYMOD_CTRL | wxSTC_KEYMOD_SHIFT, wxSTC_CMD_WORDRIGHTEXTEND);

        // movement
        CmdKeyAssign(wxSTC_KEY_LEFT, wxSTC_KEYMOD_CTRL, wxSTC_CMD_WORDLEFT);
        CmdKeyAssign(wxSTC_KEY_RIGHT, wxSTC_KEYMOD_CTRL, wxSTC_CMD_WORDRIGHT);
    }

#ifdef __WXOSX__
    CmdKeyAssign(wxSTC_KEY_DOWN, wxSTC_KEYMOD_CTRL, wxSTC_CMD_DOCUMENTEND);
    CmdKeyAssign(wxSTC_KEY_UP, wxSTC_KEYMOD_CTRL, wxSTC_CMD_DOCUMENTSTART);

    // OSX: wxSTC_KEYMOD_CTRL => CMD key
    CmdKeyAssign(wxSTC_KEY_RIGHT, wxSTC_KEYMOD_CTRL, wxSTC_CMD_LINEEND);
    CmdKeyAssign(wxSTC_KEY_LEFT, wxSTC_KEYMOD_CTRL, wxSTC_CMD_HOME);

    // OSX: wxSTC_KEYMOD_META => CONTROL key
    CmdKeyAssign(wxSTC_KEY_LEFT, wxSTC_KEYMOD_META, wxSTC_CMD_WORDPARTLEFT);
    CmdKeyAssign(wxSTC_KEY_RIGHT, wxSTC_KEYMOD_META, wxSTC_CMD_WORDPARTRIGHT);
#endif
    SetCurrentLineMarginStyle(GetCtrl());
}

void clEditor::OnSavePoint(wxStyledTextEvent& event)
{
    if (!GetIsVisible())
        return;

    wxString title;
    for (auto& [_line_number, status] : m_modifiedLines) {
        // mark all modified lines as "saved"
        if (status == LINE_MODIFIED) {
            status = LINE_SAVED;
        }
    }

    if (!GetModify() && m_trackChanges) {
        if (m_clearModifiedLines) {
            m_modifiedLines.clear();
            m_clearModifiedLines = false;
        }
        DoUpdateLineNumbers(GetOptions()->GetRelativeLineNumbers(), false);
    }

    // This event is sent while the text is being inserted. A new title paints the window at once, and at this moment
    // the positions of the bracket colours do not match the text yet: the paint could loop forever. So do it later
    CallAfter([this]() {
        clMainFrame::Get()->GetMainBook()->SetPageTitle(this, GetFileName(), GetModify());
        // A tab in the background can change too, for example from the peek view. The window title is for the active
        // one
        if (IsDetached() || clMainFrame::Get()->GetMainBook()->GetActiveEditor() == this) {
            DoUpdateTLWTitle(false);
        }
    });
}

void clEditor::OnCharAdded(wxStyledTextEvent& event)
{
    __PERF_IF_ENABLED(BlockTimer timer{"OnCharAdded"};)

    bool hasSingleCaret = (GetSelections() == 1);
    OptionsConfigPtr options = GetOptions();
    if (m_prevSelectionInfo.IsOk()) {
        if (event.GetKey() == '"' && options->IsWrapSelectionWithQuotes()) {
            DoWrapPrevSelectionWithChars('"', '"');
            return;
        } else if (event.GetKey() == '[' && options->IsWrapSelectionBrackets()) {
            DoWrapPrevSelectionWithChars('[', ']');
            return;
        } else if (event.GetKey() == '\'' && options->IsWrapSelectionWithQuotes()) {
            DoWrapPrevSelectionWithChars('\'', '\'');
            return;
        } else if (event.GetKey() == '(' && options->IsWrapSelectionBrackets()) {
            DoWrapPrevSelectionWithChars('(', ')');
            return;
        } else if (event.GetKey() == '{' && options->IsWrapSelectionBrackets()) {
            DoWrapPrevSelectionWithChars('{', '}');
            return;
        }
    }

    // reset the flag

    m_prevSelectionInfo.Clear();
    bool addClosingBrace = m_autoAddNormalBraces && hasSingleCaret;
    bool addClosingDoubleQuotes = options->GetAutoCompleteDoubleQuotes() && hasSingleCaret;
    int pos = GetCurrentPos();
    bool canShowCompletionBox(true);
    // make sure line is visible
    int curLine = LineFromPosition(pos);
    if (!GetFoldExpanded(curLine)) {
        DoToggleFold(curLine, "...");
    }

    bool bJustAddedIndicator = false;
    int nextChar = SafeGetChar(pos), prevChar = SafeGetChar(pos - 2);

    //-------------------------------------
    // Smart quotes management
    //-------------------------------------
    if (addClosingDoubleQuotes) {
        if ((event.GetKey() == '"' || event.GetKey() == '\'') && event.GetKey() == GetCharAt(pos)) {
            CharRight();
            DeleteBack();
        } else if (!wxIsalnum(nextChar) && !wxIsalnum(prevChar)) {
            // add complete quotes; but don't if the next char is alnum,
            // which is annoying if you're trying to retrofit quotes around a string!
            // Also not if the previous char is alnum: it's more likely (especially in non-code
            // editors) that someone is trying to type _don't_ than it's a burning desire to write
            // _don''_
            if (event.GetKey() == wxT('"') && !m_context->IsCommentOrString(pos)) {
                InsertText(pos, wxT("\""));
                SetIndicatorCurrent(INDICATOR_MATCH);
                IndicatorFillRange(pos, 1);
                bJustAddedIndicator = true;

            } else if (event.GetKey() == wxT('\'') && !m_context->IsCommentOrString(pos)) {
                InsertText(pos, wxT("'"));
                SetIndicatorCurrent(INDICATOR_MATCH);
                IndicatorFillRange(pos, 1);
                bJustAddedIndicator = true;
            }
        }
    }
    //-------------------------------------
    // Smart quotes management
    //-------------------------------------
    // Typing over a closing character moves every caret and deletes what is before it: only safe with one caret
    if (hasSingleCaret && !bJustAddedIndicator && IndicatorValueAt(INDICATOR_MATCH, pos) &&
        event.GetKey() == GetCharAt(pos)) {
        CharRight();
        DeleteBack();

    } else if (hasSingleCaret && m_smartParen && (event.GetKey() == ')' || event.GetKey() == ']') &&
               event.GetKey() == GetCharAt(pos)) {
        // disable the auto brace adding when inside comment or string
        if (!m_context->IsCommentOrString(pos)) {
            CharRight();
            DeleteBack();
        }
    }

    wxChar matchChar(0);
    // The smart indentation below works at the main caret only. With several carets, do it at every caret
    const bool indent_all_carets = !hasSingleCaret && (event.GetKey() == '\n' || event.GetKey() == '}');
    if (indent_all_carets) {
        IndentAtEveryCaret(event.GetKey());
    }
    switch (hasSingleCaret ? event.GetKey() : 0) {
    case ';':
        if (!m_disableSemicolonShift && !m_context->IsCommentOrString(pos))
            m_context->SemicolonShift();
        break;
    case '@':  // PHP / Java document style
    case '\\': // Qt Style
        if (m_context->IsAtBlockComment()) {
            m_context->BlockCommentComplete();
        }
        break;
    case '(':
        if (m_context->IsCommentOrString(GetCurrentPos()) == false) {
            // trigger a code complete for function calltip.
            wxCommandEvent event{wxEVT_MENU, XRCID("function_call_tip")};
            EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(event);
        }
        matchChar = ')';
        break;
    case '[':
        matchChar = ']';
        break;

    case '{':
        m_context->AutoIndent(event.GetKey());
        matchChar = '}';
        break;

    case ':':
        m_context->AutoIndent(event.GetKey());
        break;

    case ')':
        // Remove one tip from the queue. If the queue new size is 0
        // the tooltip is then cancelled
        GetFunctionTip()->Remove();
        break;

    case '}':
        m_context->AutoIndent(event.GetKey());
        break;
    case '\n': {
        long matchedPos(wxNOT_FOUND);
        // incase ENTER was hit immediately after we inserted '{' into the code...
        if (m_lastCharEntered == wxT('{') && // Last char entered was {
            m_autoAddMatchedCurlyBrace &&    // auto-add-match-brace option is enabled
            !m_disableSmartIndent &&         // the disable smart indent option is NOT enabled
            MatchBraceBack(wxT('}'),
                           GetCurrentPos(),
                           matchedPos) &&         // Insert it only if it match an open brace
            !m_context->IsDefaultContext() &&     // the editor's context is NOT the default one
            matchedPos == m_lastCharEnteredPos) { // and that open brace must be the one that we have inserted

            matchChar = '}';

            BeginUndoAction();
            // Check to see if there are more chars on the line
            int curline = GetCurrentLine();

            // get the line end position, but without the EOL
            int lineEndPos = LineEnd(curline) - GetEolString().length();
            wxString restOfLine = GetTextRange(pos, lineEndPos);
            wxString restOfLineTrimmed = restOfLine;
            restOfLineTrimmed.Trim().Trim(false);
            bool shiftCode = (!restOfLineTrimmed.StartsWith(")")) && (!restOfLineTrimmed.IsEmpty());

            if (shiftCode) {
                SetSelection(pos, lineEndPos);
                ReplaceSelection("");
            }
            InsertText(pos, matchChar);
            CharRight();
            m_context->AutoIndent(wxT('}'));
            InsertText(pos, GetEolString());
            CharRight();
            SetCaretAt(pos);
            if (shiftCode) {
                // restore the content that we just removed
                InsertText(pos, restOfLine);
            }

            m_context->AutoIndent(wxT('\n'));
            EndUndoAction();

        } else {

            m_context->AutoIndent(event.GetKey());

            // incase we are typing in a folded line, make sure it is visible
            EnsureVisible(curLine + 1);
        }
    }

    break;
    default:
        break;
    }

    // Check for code completion strings
    wxChar charTyped = event.GetKey();
    // get the previous char. Note that the current position is already *after* the
    // current char, so we need to go back 2 chars
    wxChar firstChar = SafeGetChar(GetCurrentPos() - 2);

    wxString strTyped, strTyped2;
    strTyped << charTyped;
    strTyped2 << firstChar << charTyped;

    CompletionHelper helper;
    if (helper.is_include_statement(GetLine(GetCurrentLine()))) {
        CallAfter(&clEditor::CompleteWord, LSP::CompletionItem::kTriggerUser, false);
    } else if ((GetContext()->IsStringTriggerCodeComplete(strTyped) ||
                GetContext()->IsStringTriggerCodeComplete(strTyped2)) &&
               !GetContext()->IsCommentOrString(GetCurrentPos())) {
        // this char should trigger a code completion
        CallAfter(&clEditor::CodeComplete);
    }

    if (matchChar && !m_disableSmartIndent && !m_context->IsCommentOrString(pos)) {
        if (matchChar == ')' && addClosingBrace) {
            // Only add a close brace if the next char is whitespace
            // or if it's an already-matched ')' (which keeps things syntactically correct)
            long matchedPos(wxNOT_FOUND);
            int nextChar = SafeGetChar(pos);
            switch (nextChar) {
            case ')':
                if (!MatchBraceBack(matchChar, PositionBeforePos(pos), matchedPos)) {
                    break;
                }
            case ' ':
            case '\t':
            case '\n':
            case '\r':
                InsertText(pos, matchChar);
                SetIndicatorCurrent(INDICATOR_MATCH);
                // use grey colour rather than black, otherwise this indicator is invisible when
                // using the black theme
                IndicatorFillRange(pos, 1);
                break;
            }
        } else if (matchChar != '}' && addClosingBrace) {
            InsertText(pos, matchChar);
            SetIndicatorCurrent(INDICATOR_MATCH);
            // use grey colour rather than black, otherwise this indicator is invisible when using
            // the black theme
            IndicatorFillRange(pos, 1);
        }
    }

    // Show the completion box if needed. canShowCompletionBox is set to false only if it was just
    // dismissed at the top of this function
    if (!IsCompletionBoxShown() && canShowCompletionBox) {
        // display the completion box only if the user typed enough chars, and it is not a number
        // && the caret is placed at the end of that word
        long startPos = WordStartPosition(pos, true);
        int min_word_len = std::max(1, TagsManagerST::Get()->GetCtagsOptions().GetMinWordLen());
        if (m_context->IsCommentOrString(pos) || !LSP::Manager::GetInstance().GetServerForEditor(*this)) {
            // These are only words from the open files: do not show them too early
            constexpr int kMinPlainWordLen = 3;
            min_word_len = std::max(min_word_len, kMinPlainWordLen);
        }
        if ((pos - startPos) >= min_word_len && !wxIsdigit(SafeGetChar(startPos))) {
            // trigger the CC on the Paint event
            m_trigger_cc_at_pos = GetCurrentPosition();
        }
    }

    if (event.GetKey() != 13) {
        // Don't store last character if it was \r
        m_lastCharEntered = event.GetKey();

        // Since we already entered the character...
        m_lastCharEnteredPos = PositionBefore(GetCurrentPos());
    }

    event.Skip();
}

void clEditor::SetEnsureCaretIsVisible(int pos, bool preserveSelection /*=true*/)
{
    DoEnsureCaretIsVisible(pos, preserveSelection);
}

void clEditor::OnScnPainted(wxStyledTextEvent& event) { event.Skip(); }

void clEditor::DoEnsureCaretIsVisible(int pos, bool preserveSelection)
{
    int start = -1, end = -1;
    if (preserveSelection) {
        start = GetSelectionStart();
        end = GetSelectionEnd();
    }

    SetCaretAt(pos);

    // and finally restore any selection if requested
    if (preserveSelection && (start != end)) {
        this->SetSelection(start, end);
    }
}

void clEditor::OnSciUpdateUI(wxStyledTextEvent& event)
{
    __PERF_DISABLE(BlockTimer timer{"OnSciUpdateUI"};)
    event.Skip();

    // keep the last line we visited this method
    int lastLine = m_editorState.current_line;

    {
        // Update the line numbers if needed (only when using custom drawing line numbers)
        __PERF_DISABLE(BlockTimer timer_2{"UpdateLineNumbers"};)
        UpdateLineNumbers(false);
    }

    __PERF_DISABLE(BlockTimer preps{"Preps"})
    // Get current position
    long curpos = GetCurrentPos();

    // ignore << and >>
    int charAfter = SafeGetChar(PositionAfter(curpos));
    int charBefore = SafeGetChar(PositionBefore(curpos));
    int beforeBefore = SafeGetChar(PositionBefore(PositionBefore(curpos)));
    int charCurrnt = SafeGetChar(curpos);

    const int selectionStart = GetSelectionStart();
    const int selectionEnd = GetSelectionEnd();
    const int selectionSize = std::abs(selectionEnd - selectionStart);
    const int selectionLn = std::abs(LineFromPosition(selectionEnd) - LineFromPosition(selectionStart)) + 1;
    int mainSelectionPos = GetSelectionNCaret(GetMainSelection());
    int curLine = LineFromPosition(mainSelectionPos);
    __PERF_DISABLE(preps.Finish();)

    if (m_trigger_cc_at_pos > 0) {
        // trigger CC
        __PERF_DISABLE(BlockTimer cc_timer{"Calling CC"})
        m_context->CallAfter(&ContextBase::OnUserTypedXChars, m_trigger_cc_at_pos - 1);
        m_trigger_cc_at_pos = wxNOT_FOUND;
    }

    {
        __PERF_DISABLE(BlockTimer timer_2{"IndicatorClearRange"})
        SetIndicatorCurrent(INDICATOR_MATCH);
        IndicatorClearRange(0, curpos);

        int end = PositionFromLine(curLine + 1);
        if (end >= curpos && end < GetTextLength()) {
            IndicatorClearRange(end, GetTextLength() - end);
        }
    }

    // get the current position
    {
        __PERF_DISABLE(BlockTimer timer_2{"NavBar update"})
        if ((curLine != lastLine) && clMainFrame::Get()->GetMainBook()->IsNavBarShown()) {
            clCodeCompletionEvent evtUpdateNavBar(wxEVT_CC_UPDATE_NAVBAR);
            evtUpdateNavBar.SetLineNumber(curLine);
            evtUpdateNavBar.SetFileName(FileUtils::RealPath(GetFileName().GetFullPath()));
            EventNotifier::Get()->AddPendingEvent(evtUpdateNavBar);
        }
    }

    if (curpos != m_lastUpdatePosition) {
        __PERF_DISABLE(BlockTimer timer_2{"StatusBar update"})
        // update the status bar
        m_lastUpdatePosition = curpos;
        wxString message;
        int curLine = LineFromPosition(curpos);

        if (m_statusBarFields & kShowLine) {
            message << "Ln " << curLine + 1;
        }
        if (m_statusBarFields & kShowColumn) {
            message << (!message.empty() ? ", " : "") << "Col " << GetColumn(curpos) + 1;
        }
        if (m_statusBarFields & kShowLineCount) {
            message << (!message.empty() ? ", " : "") << "Lns " << GetLineCount();
        }
        if (m_statusBarFields & kShowPosition) {
            message << (!message.empty() ? ", " : "") << "Pos " << curpos;
        }
        if (m_statusBarFields & kShowLen) {
            message << (!message.empty() ? ", " : "") << "Len " << GetLength();
        }
        if ((m_statusBarFields & kShowSelectedChars) && selectionSize) {
            message << (!message.empty() ? ", " : "") << "Sel " << selectionSize;
        }
        if ((m_statusBarFields & kShowSelectedLines) && selectionSize && selectionLn) {
            message << (!message.empty() ? ", " : "") << "SelLn " << selectionLn;
        }

        // Always update the status bar with event, calling it directly causes performance
        // degradation
        m_mgr->GetStatusBar()->SetLinePosColumn(message);
#ifdef __WXGTK__
        // the status bar does not refresh on Linux automatically
        m_mgr->GetStatusBar()->Refresh();
#endif
    }

    {
        __PERF_DISABLE(BlockTimer timer_2{"Brace Matching"})
        DoBraceMatching();
    }

    {
        __PERF_DISABLE(BlockTimer timer_2{"Context UpdateUI"})
        // let the context handle this as well
        m_context->OnSciUpdateUI(event);
    }

    {
        __PERF_DISABLE(BlockTimer timer_2{"Saving Editor State"})
        // Keep the current state
        m_editorState = EditorViewState::From(this);
    }
}

void clEditor::OnMarginClick(wxStyledTextEvent& event)
{
    int nLine = LineFromPosition(event.GetPosition());
    switch (event.GetMargin()) {
    case RUN_MARGIN_ID:
    case BULB_MARGIN_ID:
        // These icons open a menu. It must not open while the button is down: the release would close it again,
        // so OnLeftUp() does the click
        if (IsMarginButton(event.GetMargin(), MarkerGet(nLine))) {
            m_pressedIconMargin = event.GetMargin();
            m_pressedIconLine = nLine;
            break;
        }
        // Not on an icon: same as the breakpoints margin next to it
        [[fallthrough]];
    case SYMBOLS_MARGIN_ID:
        // symbols / breakpoints margin
        {
            // If we have a compiler error here -> it takes precedence
            if ((MarkerGet(nLine) & mmt_compiler) && m_compilerMessagesMap.count(nLine)) {
                // user clicked on compiler error, fire an event
                clEditorEvent event_error_clicked{wxEVT_EDITOR_MARGIN_CLICKED};
                event_error_clicked.SetUserData(m_compilerMessagesMap.find(nLine)->second.userData.get());
                event_error_clicked.SetFileName(GetRemotePathOrLocal());
                event_error_clicked.SetLineNumber(nLine);
                // use process here and not AddPendingEvent or QueueEvent
                if (EventNotifier::Get()->ProcessEvent(event_error_clicked)) {
                    return;
                }
            }

            GotoPos(event.GetPosition());
            ToggleBreakpoint();
        }
        break;
    case CHANGES_MARGIN_ID: {
        clEditorEvent event_clicked{wxEVT_EDITOR_CHANGES_MARGIN_CLICKED};
        event_clicked.SetFileName(GetRemotePathOrLocal());
        event_clicked.SetLineNumber(nLine);
        EventNotifier::Get()->QueueEvent(event_clicked.Clone());
    } break;
    case FOLD_MARGIN_ID:
        // fold margin
        {
            if (m_foldArrowsOnHover && !(GetFoldLevel(nLine) & wxSTC_FOLDLEVELHEADERFLAG)) {
                // There is no arrow on this line. Do not fold the block around it by surprise
                break;
            }
            DoToggleFold(nLine, "...");

            int caret_pos = GetCurrentPos();
            if (caret_pos != wxNOT_FOUND) {
                int caret_line = LineFromPosition(caret_pos);
                if (caret_line != wxNOT_FOUND && GetLineVisible(caret_line) == false) {
                    // the caret line is hidden (i.e. stuck in a fold) so set it somewhere else
                    while (caret_line >= 0) {
                        if ((GetFoldLevel(caret_line) & wxSTC_FOLDLEVELHEADERFLAG) && GetLineVisible(caret_line)) {
                            SetCaretAt(PositionFromLine(caret_line));
                            break;
                        }
                        caret_line--;
                    }
                }
            }

            // Try to make as much as possible of the originally-displayed code stay in the same
            // screen position That's no problem if the fold-head is visible: that line and above
            // automatically stay in place However if it's off screen and the user clicks in a
            // margin to fold, no part of the function will stay on screen The following code
            // scrolls the correct amount to keep the position of the lines *below* the function
            // unchanged
            // This also brings the newly-folded function into view.
            // NB It fails if the cursor was originally inside the new fold; but at least then the
            // fold head gets shown
            int foldparent = GetFoldParent(nLine);
            int firstvisibleline = GetFirstVisibleLine();
            if (!(GetFoldLevel(nLine) & wxSTC_FOLDLEVELHEADERFLAG) // If the click was below the fold head
                && (foldparent < firstvisibleline)) {              // and the fold head is off the screen
                int linestoscroll = foldparent - GetLastChild(foldparent, -1);
                // If there are enough lines above the screen to scroll downwards, do so
                if ((firstvisibleline + linestoscroll) >= 0) { // linestoscroll will always be negative
                    LineScroll(0, linestoscroll);
                }
            }
        }
        break;
    default:
        break;
    }
}

void clEditor::DefineMarker(int marker, int markerType, wxColor fore, wxColor back)
{
    MarkerDefine(marker, markerType);
    MarkerSetForeground(marker, fore);
    MarkerSetBackground(marker, back);
}

namespace
{
std::string EncodeText(const wxString& text, wxFontEncoding encoding)
{
    std::string bytes;
    TextFile::Encode(text, encoding, bytes);
    return bytes;
}

size_t HashOf(const wxString& text) { return std::hash<std::wstring>{}(text.ToStdWstring()); }
} // namespace

bool clEditor::SaveFile()
{
    if (!this->GetModify()) {
        return true;
    }

    if (!GetFileName().FileExists()) {
        if (m_modifyTime == 0) {
            // It was never on the disk
            return SaveFileAs();
        }
        // The file was deleted: SaveToFile() creates it again

    } else if (IsChangedOnDisk()) {
        // Never overwrite the changes of another program without asking
        const wxString message = wxString::Format(_("Another program changed the file '%s' after you opened it.\nSave "
                                                    "anyway? The changes of the other program "
                                                    "will be lost."),
                                                  GetFileName().GetFullName());
        // Do not ask to reload the file at the same time
        m_askingToOverwrite = true;
        const int answer = ::clMessageBox(message,
                                          _("File Changed on Disk"),
                                          wxYES_NO | wxNO_DEFAULT | wxICON_WARNING,
                                          EventNotifier::Get()->TopFrame());
        m_askingToOverwrite = false;
        if (answer != wxYES) {
            return false;
        }
    }

    // first save the file content
    if (!SaveToFile(m_fileName))
        return false;

    // if we managed to save the file, remove the 'read only' attribute
    clMainFrame::Get()->GetMainBook()->MarkEditorReadOnly(this);

    // Take a snapshot of the current deltas. We'll need this as a 'base' for any future FindInFiles
    // call
    m_deltas->OnFileSaved();
    return true;
}

bool clEditor::SaveFileAs(const wxString& newname, const wxString& savePath)
{
    // Prompt the user for a new file name
    const wxString ALL(wxT("All Files (*)|*"));
    wxString folder = savePath.IsEmpty() ? m_fileName.GetPath() : savePath;
    if (folder.empty()) {
        folder = clMainFrame::GetUserFolder();
    }
    wxFileDialog dlg(this,
                     _("Save As"),
                     folder,
                     newname.IsEmpty() ? m_fileName.GetFullName() : newname,
                     ALL,
                     wxFD_SAVE | wxFD_OVERWRITE_PROMPT,
                     wxDefaultPosition);

    if (dlg.ShowModal() != wxID_OK) {
        return false;
    }

    // get the path
    wxFileName name(dlg.GetPath());

    // Prepare the "SaveAs" event, but don't send it just yet
    clFileSystemEvent saveAsEvent(wxEVT_FILE_SAVEAS);
    saveAsEvent.SetPath(m_fileName.Exists() ? m_fileName.GetFullPath() : wxString(""));
    saveAsEvent.SetNewpath(name.GetFullPath());

    if (!SaveToFile(name)) {
        clMessageBox(_("Failed to save file"), _("Error"), wxOK | wxICON_ERROR);
        return false;
    }

    // Replace the watcher with the new path
    m_watcher = std::make_unique<clWatchedFileLocker>(name.GetFullPath(), this);

    // Update the file's path
    const wxString old_path = GetRemotePathOrLocal();
    m_fileName = name;
    if (old_path != GetRemotePathOrLocal()) {
        NotifyFileClosed(old_path);
    }

    // update the tab title (again) since we really want to trigger an update to the file tooltip
    clMainFrame::Get()->GetMainBook()->SetPageTitle(this, m_fileName, false);
    DoUpdateTLWTitle(false);

    // update syntax highlight
    SetSyntaxHighlight();

    clMainFrame::Get()->GetMainBook()->MarkEditorReadOnly(this);

    // A file that got its name here is also a recent file, like one that was opened
    if (!IsRemoteFile()) {
        clMainFrame::Get()->GetMainBook()->GetRecentlyOpenedFilesClass().AddFileToHistory(name.GetFullPath());
        clConfig::Get().AddRecentFile(name.GetFullPath());
    }

    // Fire the "File renamed" event
    EventNotifier::Get()->AddPendingEvent(saveAsEvent);
    return true;
}

// an internal function that does the actual file writing to disk
bool clEditor::SaveToFile(const wxFileName& fileName)
{
    // Disable the watching for this file to avoid false events
    clWatchedFileDisabler watch_disabler{fileName.GetFullPath(), this};

    {
        // Notify about file being saved
        clCommandEvent beforeSaveEvent(wxEVT_BEFORE_EDITOR_SAVE);
        beforeSaveEvent.SetFileName(GetRemotePathOrLocal());
        EventNotifier::Get()->ProcessEvent(beforeSaveEvent);

        if (!beforeSaveEvent.IsAllowed()) {
            // A plugin vetoed the file save
            return false;
        }
    }

    // Do all the writing on the temporary file
    wxFileName intermediateFile(fileName);

    // Make sure that the folder does exist
    intermediateFile.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    intermediateFile.SetFullName("~" + fileName.GetFullName() + "." + ::wxGetUserId());

    {
        // Ensure that a temporary file with this name does not exist
        FileUtils::Deleter deleter(intermediateFile);
    }

    // Ensure that the temporary file that we will be creating
    // is removed when leaving the function
    FileUtils::Deleter deleter(intermediateFile);

    // save the file with the encoding that it had when we opened it, or else with the user's defined encoding
    // unless we got a BOM set
    wxFontEncoding encoding = GetFileEncoding();

    // trim lines / append LF if needed
    TrimText(GetOptions()->GetTrimLine(), GetOptions()->GetAppendLF());

    // BUG#2982452
    // try to manually convert the text to make sure that the conversion does not fail
    wxString theText = GetText();

    // If the intermediate file exists, it means that we got problems deleting it (usually
    // permissions) Notify the user and continue
    if (intermediateFile.Exists()) {
        // We failed to delete the intermediate file
        ::clMessageBox(
            wxString::Format(_("Unable to create intermediate file\n'%s'\nfor writing. File already exists!"),
                             intermediateFile.GetFullPath()),
            "CodeLite",
            wxOK | wxCENTER | wxICON_ERROR,
            EventNotifier::Get()->TopFrame());
        return false;
    }

    wxFFile file(intermediateFile.GetFullPath().GetData(), "wb");
    if (!file.IsOpened()) {
        // Nothing to be done
        clMessageBox(wxString::Format(_("Failed to open file\n'%s'\nfor write"), fileName.GetFullPath()),
                     "CodeLite",
                     wxOK | wxCENTER | wxICON_ERROR);
        return false;
    }

    // Convert the text
    std::string buf = EncodeText(theText, encoding);
    if (buf.empty() && !theText.empty() && encoding != wxFONTENCODING_UTF8 &&
        encoding != GetOptions()->GetFileFontEncoding()) {
        // The user did not choose this encoding, so offer a way out
        const wxString message =
            wxString::Format(_("The file '%s' uses the encoding %s, which does not have all the characters of your "
                               "text.\nSave the file as UTF-8?"),
                             fileName.GetFullName(),
                             wxFontMapper::GetEncodingName(encoding));
        if (::clMessageBox(
                message, "CodeLite", wxYES_NO | wxYES_DEFAULT | wxICON_WARNING, EventNotifier::Get()->TopFrame()) !=
            wxYES) {
            return false;
        }
        encoding = wxFONTENCODING_UTF8;
        buf = EncodeText(theText, encoding);
    }
    if (buf.empty() && !theText.IsEmpty()) {
        // something went wrong in the conversion process
        wxString errmsg;
        errmsg << _("File text conversion failed!\nCheck your file font encoding from\nSettings | "
                    "Preferences | "
                    "Misc | Locale");
        clMessageBox(errmsg, "CodeLite", wxOK | wxICON_ERROR | wxCENTER, wxTheApp->GetTopWindow());
        return false;
    }

    if (!m_fileBom.IsEmpty()) {
        // restore the BOM
        file.Write(m_fileBom.GetData(), m_fileBom.Len());
    }
    // The bytes can contain zeros, for example in UTF-16
    file.Write(buf.data(), buf.length());
    file.Close();

    wxFileName symlinkedFile = fileName;
    if (FileUtils::IsSymlink(fileName)) {
        symlinkedFile = FileUtils::wxReadLink(fileName);
    }

    // keep the original file permissions
    mode_t origPermissions = 0;
    if (!FileUtils::GetFilePermissions(symlinkedFile, origPermissions)) {
        clWARNING() << "Failed to read file permissions." << fileName << clEndl;
    }

    // If this file is not writable, prompt the user before we do something stupid
    if (symlinkedFile.FileExists() && !symlinkedFile.IsFileWritable()) {
        // Prompt the user
        if (::clMessageBox(
                wxString() << _("The file\n") << fileName.GetFullPath() << _("\nis a read only file, continue?"),
                "CodeLite",
                wxYES_NO | wxCANCEL | wxCANCEL_DEFAULT | wxICON_WARNING,
                EventNotifier::Get()->TopFrame()) != wxYES) {
            return false;
        }
    }

// The write was done to a temporary file, override it
#ifdef __WXMSW__
    if (!::wxRenameFile(intermediateFile.GetFullPath(), symlinkedFile.GetFullPath(), true)) {
        // Check if the file has the ReadOnly attribute and attempt to remove it
        if (MSWRemoveROFileAttribute(symlinkedFile)) {
            if (!::wxRenameFile(intermediateFile.GetFullPath(), symlinkedFile.GetFullPath(), true)) {
                clMessageBox(
                    wxString::Format(_("Failed to override read-only file")), "CodeLite", wxOK | wxICON_WARNING);
                return false;
            }
        }
    }
#else
    if (!::wxRenameFile(intermediateFile.GetFullPath(), symlinkedFile.GetFullPath(), true)) {
        // Try clearing the clang cache and try again
        clMessageBox(wxString::Format(_("Failed to override read-only file")), "CodeLite", wxOK | wxICON_WARNING);
        return false;
    }
#endif

    // Restore the orig file permissions
    if (origPermissions) {
        FileUtils::SetFilePermissions(symlinkedFile, origPermissions);
    }

    // update the modification time of the file
    m_modifyTime = FileUtils::GetFileModificationTime(symlinkedFile);
    SetDiskText(theText);
    m_fileEncoding = encoding;
    m_settingsEncoding = GetOptions()->GetFileFontEncoding();
    SetSavePoint();

    // update the tab title (remove the star from the file name)
    clMainFrame::Get()->GetMainBook()->SetPageTitle(this, fileName, false);

    // Update line numbers drawings
    UpdateLineNumberMarginWidth();
    UpdateLineNumbers(true);

    if (fileName.GetExt() != m_fileName.GetExt()) {
        // new context is required
        SetSyntaxHighlight();
    }

    // Fire a wxEVT_FILE_SAVED event
    EventNotifier::Get()->PostFileSavedEvent(GetRemotePathOrLocal());
    return true;
}

// this function is called before the debugger startup
void clEditor::UpdateBreakpoints()
{
    wxString file_path = GetRemotePathOrLocal();
    // if this is a remote file, use that path in the debugger view
    ManagerST::Get()->GetBreakpointsMgr()->DeleteAllBreakpointsByFileName(file_path);

    // iterate over the array and update the breakpoint manager with updated line numbers for each
    // breakpoint
    for (auto& d : m_breakpointsInfo) {
        int handle = d.first;
        int line = MarkerLineFromHandle(handle);
        if (line >= 0) {
            for (auto& bp : d.second) {
                bp.lineno = line + 1;
                bp.origin = BO_Editor;
                bp.file = file_path;
            }
        }

        ManagerST::Get()->GetBreakpointsMgr()->SetBreakpoints(d.second);

        // update the Breakpoints pane too
        clMainFrame::Get()->GetDebuggerPane()->GetBreakpointView()->Initialize();
    }
}

wxString clEditor::GetWordAtCaret(bool wordCharsOnly) { return GetWordAtPosition(GetCurrentPos(), wordCharsOnly); }

void clEditor::CompleteWord(LSP::CompletionItem::eTriggerKind triggerKind, bool onlyRefresh)
{
    if (AutoCompActive())
        return; // Don't clobber the boxes

    wxString fullpath = FileUtils::RealPath(GetFileName().GetFullPath());

    if (triggerKind == LSP::CompletionItem::kTriggerUser) {
        // user hit Ctrl-SPACE
        LSP::Manager::GetInstance().CodeComplete(this, triggerKind);
        return;
    } else {
        if (GetContext()->IsAtBlockComment()) {
            // Check if the current word starts with \ or @
            int wordStartPos = GetFirstNonWhitespacePos(true);
            if (wordStartPos != wxNOT_FOUND) {
                wxChar firstChar = GetCtrl()->GetCharAt(wordStartPos);
                if ((firstChar == '@') || (firstChar == '\\')) {
                    // Change the event to wxEVT_CC_BLOCK_COMMENT_WORD_COMPLETE
                    clCodeCompletionEvent evt(wxEVT_CC_BLOCK_COMMENT_WORD_COMPLETE);
                    evt.SetPosition(GetCurrentPosition());
                    evt.SetInsideCommentOrString(m_context->IsCommentOrString(PositionBefore(GetCurrentPos())));
                    evt.SetTriggerKind(triggerKind);
                    evt.SetFileName(fullpath);
                    EventNotifier::Get()->AddPendingEvent(evt);
                    return;
                }
            }
        }
    }

    // Let the plugins a chance to override the default behaviour
    // 24x7 CC (as-we-type)
    if (!GetContext()->IsAtBlockComment() && !GetContext()->IsAtLineComment()) {
        LSP::Manager::GetInstance().CodeComplete(this, triggerKind);
    }
}

//------------------------------------------------------------------
// AutoCompletion, by far the nicest feature of a modern IDE
// This function attempts to resolve the string to the left of
// the '.', '->' operator and to display a popup menu with
// list of possible matches
//------------------------------------------------------------------
void clEditor::CodeComplete()
{
    if (AutoCompActive())
        return; // Don't clobber the boxes..

    LSP::Manager::GetInstance().CodeComplete(this, LSP::CompletionItem::kTriggerKindInvoked);
}

void clEditor::GotoDefinition()
{
    // Let the plugins process this first
    LSP::Manager::GetInstance().FindSymbol(this);
}

void clEditor::OnDwellStart(wxStyledTextEvent& event)
{
    // First see if we're hovering over a breakpoint or build marker
    // Assume anywhere to the left of the fold margin qualifies
    int margin = 0;
    wxPoint pt(ScreenToClient(wxGetMousePosition()));
    wxRect clientRect = GetClientRect();

    // If the mouse is no longer over the editor, cancel the tooltip
    if (!clientRect.Contains(pt)) {
        return;
    }

    if (m_pressedBreakpointLine != wxNOT_FOUND) {
        // No tips while a breakpoint is being dragged
        return;
    }

    if (m_calltip && m_calltip->IsShown() && m_calltip->GetScreenRect().Contains(::wxGetMousePosition())) {
        // The mouse is on the tip
        return;
    }

    if (m_calltip && m_calltip->IsShown() && IsMouseOnHoveredText()) {
        // The mouse rests on the same word again: keep the tip, do not draw it a second time
        return;
    }

    // Always cancel the previous tooltip...
    DoCancelCodeCompletionBox();
    m_dwellPt = ::wxGetMousePosition();

    for (int n = 0; n < LAST_MARGIN_ID; ++n) {
        margin += GetMarginWidth(n);
    }

    if (IsContextMenuOn() || IsDragging() || !GetSTCFocus()) {
        // Don't cover the context menu or a potential drop-point with a calltip!
        // And, especially, try to avoid scintilla's party-piece: placing a permanent calltip on top
        // of some innocent app!

    } else if (event.GetX() > 0 // It seems that we can get spurious events with x == 0
               && event.GetX() < margin) {

        // We can't use event.GetPosition() here, as in the margin it returns -1
        int position = PositionFromPoint(wxPoint(event.GetX(), event.GetY()));
        int line = LineFromPosition(position);
        wxString tooltip, title;
        wxString fname = FileUtils::RealPath(GetFileName().GetFullPath());

        if (MarkerGet(line) & mmt_all_breakpoints) {
            ManagerST::Get()->GetBreakpointsMgr()->GetTooltip(fname, line + 1, tooltip, title);
        }

        else if (MarkerGet(line) & mmt_all_bookmarks) {
            GetBookmarkTooltip(line, tooltip, title);
        }

        // Compiler marker takes precedence over any other tooltip on that margin
        if ((MarkerGet(line) & mmt_compiler) && m_compilerMessagesMap.count(line)) {
            // Get the compiler tooltip
            tooltip = m_compilerMessagesMap.find(line)->second.message;
            // Disable markdown to ensure it doesn't break anything
            StringUtils::DisableMarkdownStyling(tooltip);
        }

        if (!tooltip.IsEmpty()) {
            DoShowCalltip(wxNOT_FOUND, title, tooltip, false);
        }

    } else if (ManagerST::Get()->DbgCanInteract() && clientRect.Contains(pt)) {
        m_context->OnDbgDwellStart(event);

    } else if (TagsManagerST::Get()->GetCtagsOptions().GetFlags() & CC_DISP_TYPE_INFO) {
        LSP::Manager::GetInstance().HoverTip(this);
    }
}

void clEditor::OnDwellEnd(wxStyledTextEvent& event)
{
    if (m_calltip && m_calltip->IsShown() && ::wxGetMousePosition() != m_dwellPt) {
        // The mouse was moved (and not a key, or a scroll): let the user reach the tip
        if (!m_calltipTimer.IsRunning()) {
            m_calltipDistance = INT_MAX;
            m_calltipTicks = 0;
            m_calltipFirstLine = GetFirstVisibleLine();
            m_calltipTimer.Start(CALLTIP_TIMER_INTERVAL_MS);
        }
    } else {
        DoCancelCalltip();
    }
    m_context->OnDwellEnd(event);
    m_context->OnDbgDwellEnd(event);
}

bool clEditor::IsMouseOnHoveredText()
{
    const wxPoint then = ScreenToClient(m_dwellPt);
    const wxPoint now = ScreenToClient(::wxGetMousePosition());
    if (!GetClientRect().Contains(now)) {
        return false;
    }

    int margins_width = 0;
    for (int n = 0; n < LAST_MARGIN_ID; ++n) {
        margins_width += GetMarginWidth(n);
    }
    if (then.x < margins_width) {
        // A tip of a margin icon belongs to its line
        return now.x < margins_width && GetLineAtY(now.y) == GetLineAtY(then.y);
    }

    const int pos_then = PositionFromPointClose(then.x, then.y);
    const int pos_now = PositionFromPointClose(now.x, now.y);
    return pos_then != wxNOT_FOUND && pos_now != wxNOT_FOUND &&
           WordStartPosition(pos_then, true) == WordStartPosition(pos_now, true) &&
           WordEndPosition(pos_then, true) == WordEndPosition(pos_now, true);
}

void clEditor::OnCalltipTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (!m_calltip || !m_calltip->IsShown() || GetFirstVisibleLine() != m_calltipFirstLine) {
        DoCancelCalltip();
        return;
    }

    const wxPoint pt = ::wxGetMousePosition();
    const wxRect rect = m_calltip->GetScreenRect().Inflate(FromDIP(4));
    const int dx = std::max({rect.GetLeft() - pt.x, 0, pt.x - rect.GetRight()});
    const int dy = std::max({rect.GetTop() - pt.y, 0, pt.y - rect.GetBottom()});
    const int distance = dx + dy;
    const bool keep = distance == 0 || distance < m_calltipDistance || IsMouseOnHoveredText();
    m_calltipDistance = distance;
    if (keep) {
        m_calltipTicks = 0;
    } else if (++m_calltipTicks >= CALLTIP_CLOSE_DELAY_TICKS) {
        DoCancelCalltip();
    }
}

void clEditor::OnCallTipClick(wxStyledTextEvent& event) { m_context->OnCallTipClick(event); }

void clEditor::OnMenuCommand(wxCommandEvent& event)
{
    MenuEventHandlerPtr handler = MenuManager::Get()->GetHandler(event.GetId());

    if (handler) {
        handler->ProcessCommandEvent(this, event);
    }
}

void clEditor::OnUpdateUI(wxUpdateUIEvent& event)
{
    MenuEventHandlerPtr handler = MenuManager::Get()->GetHandler(event.GetId());

    if (handler) {
        handler->ProcessUpdateUIEvent(this, event);
    }
}

//-----------------------------------------------------------------------
// Misc functions
//-----------------------------------------------------------------------

wxString clEditor::PreviousWord(int pos, int& foundPos)
{
    // Get the partial word that we have
    wxChar ch = 0;
    long curpos = PositionBefore(pos);
    if (curpos == 0) {
        foundPos = wxNOT_FOUND;
        return wxT("");
    }

    while (true) {
        ch = GetCharAt(curpos);
        if (ch == wxT('\t') || ch == wxT(' ') || ch == wxT('\r') || ch == wxT('\v') || ch == wxT('\n')) {
            long tmpPos = curpos;
            curpos = PositionBefore(curpos);
            if (curpos == 0 && tmpPos == curpos)
                break;
        } else {
            long start = WordStartPosition(curpos, true);
            long end = WordEndPosition(curpos, true);
            return GetTextRange(start, end);
        }
    }
    foundPos = wxNOT_FOUND;
    return wxT("");
}

wxChar clEditor::PreviousChar(int pos, int& foundPos, bool wantWhitespace)
{
    wxChar ch = 0;
    long curpos = PositionBefore(pos);
    if (curpos == 0) {
        foundPos = curpos;
        return ch;
    }

    while (true) {
        ch = GetCharAt(curpos);
        if (ch == wxT('\t') || ch == wxT(' ') || ch == wxT('\r') || ch == wxT('\v') || ch == wxT('\n')) {
            // if the caller is interested in whitespaces,
            // simply return it
            if (wantWhitespace) {
                foundPos = curpos;
                return ch;
            }

            long tmpPos = curpos;
            curpos = PositionBefore(curpos);
            if (curpos == 0 && tmpPos == curpos)
                break;
        } else {
            foundPos = curpos;
            return ch;
        }
    }
    foundPos = -1;
    return ch;
}

wxChar clEditor::NextChar(int pos, int& foundPos)
{
    wxChar ch = 0;
    long nextpos = pos;
    while (true) {

        if (nextpos >= GetLength())
            break;

        ch = GetCharAt(nextpos);
        if (ch == wxT('\t') || ch == wxT(' ') || ch == wxT('\r') || ch == wxT('\v') || ch == wxT('\n')) {
            nextpos = PositionAfter(nextpos);
            continue;
        } else {
            foundPos = nextpos;
            return ch;
        }
    }
    foundPos = -1;
    return ch;
}

int clEditor::FindString(const wxString& str, int flags, bool down, long pos)
{
    // initialize direction
    if (down) {
        SetTargetStart(pos);
        SetTargetEnd(GetLength());
    } else {
        SetTargetStart(pos);
        SetTargetEnd(0);
    }
    SetSearchFlags(flags);

    // search string
    int _pos = SearchInTarget(str);
    if (_pos >= 0)
        return _pos;
    else
        return -1;
}

bool clEditor::MatchBraceBack(const wxChar& chCloseBrace, const long& pos, long& matchedPos)
{
    if (pos <= 0)
        return false;

    wxChar chOpenBrace;

    switch (chCloseBrace) {
    case '}':
        chOpenBrace = '{';
        break;
    case ')':
        chOpenBrace = '(';
        break;
    case ']':
        chOpenBrace = '[';
        break;
    case '>':
        chOpenBrace = '<';
        break;
    default:
        return false;
    }

    long nPrevPos = pos;
    wxChar ch;
    int depth = 1;

    // We go backward
    while (true) {
        if (nPrevPos == 0)
            break;
        nPrevPos = PositionBefore(nPrevPos);

        // Make sure we are not in a comment
        if (m_context->IsCommentOrString(nPrevPos))
            continue;

        ch = GetCharAt(nPrevPos);
        if (ch == chOpenBrace) {
            // Dec the depth level
            depth--;
            if (depth == 0) {
                matchedPos = nPrevPos;
                return true;
            }
        } else if (ch == chCloseBrace) {
            // Inc depth level
            depth++;
        }
    }
    return false;
}

//--------------------------------------------------------
// Brace match
//--------------------------------------------------------

bool clEditor::IsCloseBrace(int position)
{
    return GetCharAt(position) == '}' || GetCharAt(position) == ']' || GetCharAt(position) == ')';
}

bool clEditor::IsOpenBrace(int position)
{
    return GetCharAt(position) == '{' || GetCharAt(position) == '[' || GetCharAt(position) == '(';
}

void clEditor::MatchBraceAndSelect(bool selRegion)
{
    // Get current position
    long pos = GetCurrentPos();

    if (IsOpenBrace(pos) && !m_context->IsCommentOrString(pos)) {
        BraceMatch(selRegion);
        return;
    }

    if (IsOpenBrace(PositionBefore(pos)) && !m_context->IsCommentOrString(PositionBefore(pos))) {
        SetCurrentPos(PositionBefore(pos));
        BraceMatch(selRegion);
        return;
    }

    if (IsCloseBrace(pos) && !m_context->IsCommentOrString(pos)) {
        BraceMatch(selRegion);
        return;
    }

    if (IsCloseBrace(PositionBefore(pos)) && !m_context->IsCommentOrString(PositionBefore(pos))) {
        SetCurrentPos(PositionBefore(pos));
        BraceMatch(selRegion);
        return;
    }
}

void clEditor::BraceMatch(long pos)
{
    // Check if we have a match
    m_hasBraceHighlight = true; // it can be good or bad highlight
    int indentCol = 0;
    long endPos = wxStyledTextCtrl::BraceMatch(pos);
    if (endPos != wxSTC_INVALID_POSITION) {
        wxStyledTextCtrl::BraceHighlight(pos, endPos);
        if (GetIndentationGuides() != 0 && GetIndent() > 0) {
            // Highlight indent guide if exist
            indentCol =
                std::min(GetLineIndentation(LineFromPosition(pos)), GetLineIndentation(LineFromPosition(endPos)));
            indentCol /= GetIndent();
            indentCol *= GetIndent(); // round down to nearest indentation guide column
            SetHighlightGuide(GetLineIndentation(LineFromPosition(pos)));
        }
    } else {
        wxStyledTextCtrl::BraceBadLight(pos);
    }
    SetHighlightGuide(indentCol);
}

void clEditor::BraceMatch(bool bSelRegion)
{
    // Check if we have a match
    long endPos = wxStyledTextCtrl::BraceMatch(GetCurrentPos());
    if (endPos != wxSTC_INVALID_POSITION) {
        // Highlight indent guide if exist
        long startPos = GetCurrentPos();
        if (bSelRegion) {
            // Select the range
            if (endPos > startPos) {
                SetSelectionEnd(PositionAfter(endPos));
                SetSelectionStart(startPos);
            } else {
                SetSelectionEnd(PositionAfter(startPos));
                SetSelectionStart(endPos);
            }
        } else {
            SetSelectionEnd(endPos);
            SetSelectionStart(endPos);
            SetCurrentPos(endPos);
        }
        EnsureCaretVisible();
    }
}

void clEditor::SetActive()
{
    // ensure that the top level window parent of this editor is 'Raised'
    bool raise(true);
#ifdef __WXGTK__
    // On Wayland and gtk+3.22, raise not only fails, it hangs the subsequent DnD call. See
    // http://trac.wxwidgets.org/ticket/17853
    raise = !clMainFrame::Get()->GetIsWaylandSession();
#endif
    DoUpdateTLWTitle(raise);

    // The editor can be inside a page that shows it in another way (the Markdown page can show the rendered document):
    // the focus goes to what is visible. Focusing a hidden editor does nothing, or it leaves the focus nowhere
    if (auto* host = clEditorHostFromPage(clMainFrame::Get()->GetMainBook()->PageOf(this))) {
        host->FocusContent();
    } else {
        SetFocus();
        SetSTCFocus(true);
    }

    m_context->SetActive();

    wxStyledTextEvent dummy;
    OnSciUpdateUI(dummy);
}

bool clEditor::FindAndSelect(const wxString& _pattern, const wxString& name)
{
    return DoFindAndSelect(_pattern, name, 0, NavMgr::Get());
}

void clEditor::FindAndSelectV(const wxString& _pattern,
                              const wxString& name,
                              int pos /*=0*/,
                              NavMgr* WXUNUSED(unused)) // Similar but returns void, so can be async
{
    // Use CallAfter() here. With wxGTK-3.1 (perhaps due to its scintilla update) if the file wasn't
    // already loaded, EnsureVisible() is called too early and fails
    wxArrayString strings; // CallAfter can only cope with 2 parameters, so combine the wxStrings
    ClearSelections();
    strings.Add(_pattern);
    strings.Add(name);
    CallAfter(&clEditor::DoFindAndSelectV, strings, pos);
}

void clEditor::DoFindAndSelectV(const wxArrayString& strings, int pos) // Called with CallAfter()
{
    wxCHECK_RET(strings.Count() == 2, "Unexpected number of wxStrings supplied");
    wxString _pattern(strings.Item(0));
    wxString name(strings.Item(1));
    DoFindAndSelect(_pattern, name, pos, NavMgr::Get());
}

//----------------------------------------------
// Folds
//----------------------------------------------
void clEditor::FoldCurrent(bool fold)
{
    int line = GetCurrentLine();
    if (!(GetFoldLevel(line) & wxSTC_FOLDLEVELHEADERFLAG) || (fold && !GetFoldExpanded(line))) {
        // Not the first line of a block, or already folded: use the parent block
        line = GetFoldParent(line);
    }
    if (line == wxNOT_FOUND || GetFoldExpanded(line) != fold) {
        return;
    }

    DoToggleFold(line, "...");
    if (!GetLineVisible(GetCurrentLine())) {
        // The caret is in the block that we just folded
        SetCaretAt(PositionFromLine(line));
    }
}

void clEditor::ToggleCurrentFold()
{
    int line = GetCurrentLine();
    if (line >= 0) {
        DoToggleFold(line, "...");
        if (GetLineVisible(line) == false) {
            // the caret line is hidden, make sure the caret is visible
            while (line >= 0) {
                if ((GetFoldLevel(line) & wxSTC_FOLDLEVELHEADERFLAG) && GetLineVisible(line)) {
                    SetCaretAt(PositionFromLine(line));
                    break;
                }
                line--;
            }
        }
    }
}

void clEditor::DoRecursivelyExpandFolds(bool expand, int startline, int endline)
{
    for (int line = startline; line < endline; ++line) {
        if (GetFoldLevel(line) & wxSTC_FOLDLEVELHEADERFLAG) {
            int BottomOfFold = GetLastChild(line, -1);

            if (expand) {
                // Expand this fold
                SetFoldExpanded(line, true);
                ShowLines(line + 1, BottomOfFold);
                // Recursively do any contained child folds
                DoRecursivelyExpandFolds(expand, line + 1, BottomOfFold);
            } else {
                DoRecursivelyExpandFolds(expand, line + 1, BottomOfFold);
                // Hide this fold
                SetFoldExpanded(line, false);
                HideLines(line + 1, BottomOfFold);
            }

            line = BottomOfFold; // Now skip over the fold we've just dealt with, ready for any
                                 // later siblings
        }
    }
}

void clEditor::ToggleAllFoldsInSelection()
{
    int selStart = GetSelectionStart();
    int selEnd = GetSelectionEnd();
    if (selStart == selEnd) {
        return; // No selection. UpdateUI prevents this from the menu, but not from an accelerator
    }

    int startline = LineFromPos(selStart);
    int endline = LineFromPos(selEnd);
    if (startline == endline) {
        DoToggleFold(startline, "..."); // For a single-line selection just toggle
        return;
    }
    if (startline > endline) {
        wxSwap(startline, endline);
    }

    // First see if there are any folded lines in the selection. If there are, we'll be in 'unfold'
    // mode
    bool expanding(false);
    for (int line = startline; line < endline; ++line) { // not <=. If only the last line of the sel is folded it's
                                                         // unlikely that the user meant it
        if (!GetLineVisible(line)) {
            expanding = true;
            break;
        }
    }

    for (int line = startline; line < endline; ++line) {
        if (!(GetFoldLevel(line) & wxSTC_FOLDLEVELHEADERFLAG)) {
            continue;
        }
        int BottomOfFold = GetLastChild(line, -1);
        if (BottomOfFold > (endline + 1)) { // GetLastChild() seems to be 1-based, not zero-based. Without the +1,
                                            // a } at endline will be considered outside the selection
            continue;                       // This fold continues past the end of the selection
        }
        DoRecursivelyExpandFolds(expanding, line, BottomOfFold);
        line = BottomOfFold;
    }

    if (!expanding) {
        // The caret will (surely) be inside the selection, and unless it was on the first line or
        // an unfolded one, it'll now be hidden If so place it at the top, which will be visible.
        // Unfortunately SetCaretAt() destroys the selection, and I can't find a way to
        // preserve/reinstate it while still setting the caret
        int caretline = LineFromPos(GetCurrentPos());
        if (!GetLineVisible(caretline)) {
            SetCaretAt(selStart);
        }
    }
}

// If the cursor is on/in/below an open fold, collapse all. Otherwise expand all
void clEditor::FoldAll()
{
    // >(0,-1);  SciTE did this here, but it doesn't seem to accomplish anything

    // First find the current fold-point, and ask it whether or not it's folded
    int lineSeek = GetCurrentLine();
    while (true) {
        if (GetFoldLevel(lineSeek) & wxSTC_FOLDLEVELHEADERFLAG)
            break;
        int parentline = GetFoldParent(lineSeek); // See if we're inside a fold area
        if (parentline >= 0) {
            lineSeek = parentline;
            break;
        } else
            lineSeek--; // Must have been between folds
        if (lineSeek < 0)
            return;
    }
    bool expanded = GetFoldExpanded(lineSeek);

    int maxLine = GetLineCount();

    // Some files, especially headers with #ifndef FOO_H, will collapse into one big fold
    // So, if we're collapsing, skip any all-encompassing top level fold
    bool SkipTopFold = false;
    if (expanded) {
        int topline = 0;
        while (!(GetFoldLevel(topline) & wxSTC_FOLDLEVELHEADERFLAG)) {
            // This line wasn't a fold-point, so inc until we find one
            if (++topline >= maxLine)
                return;
        }
        int BottomOfFold = GetLastChild(topline, -1);
        if (BottomOfFold >= maxLine || BottomOfFold == -1)
            return;
        // We've found the bottom of the topmost fold-point. See if there's another fold below it
        ++BottomOfFold;
        while (!(GetFoldLevel(BottomOfFold) & wxSTC_FOLDLEVELHEADERFLAG)) {
            if (++BottomOfFold >= maxLine) {
                // If we're here, the top fold must encompass the whole file, so set the flag
                SkipTopFold = true;
                break;
            }
        }
    }

    // Now go through the whole document, toggling folds that match the original one's level if
    // we're collapsing or all collapsed folds if we're expanding (so that internal folds get
    // expanded too). The (level & wxSTC_FOLDLEVELHEADERFLAG) means "If this level is a Fold start"
    // (level & wxSTC_FOLDLEVELNUMBERMASK) returns a value for the 'indent' of the fold.
    // This starts at wxSTC_FOLDLEVELBASE==1024. A sub fold-point == 1025, a subsub 1026...
    for (int line = 0; line < maxLine; line++) {
        int level = GetFoldLevel(line);
        // If we're skipping an all-encompassing fold, we use wxSTC_FOLDLEVELBASE+1
        if ((level & wxSTC_FOLDLEVELHEADERFLAG) &&
            (expanded ? ((level & wxSTC_FOLDLEVELNUMBERMASK) == (wxSTC_FOLDLEVELBASE + SkipTopFold))
                      : ((level & wxSTC_FOLDLEVELNUMBERMASK) >= wxSTC_FOLDLEVELBASE))) {
            if (GetFoldExpanded(line) == expanded)
                DoToggleFold(line, "...");
        }
    }

    // make sure the caret is visible. If it was hidden, place it at the first visible line
    int curpos = GetCurrentPos();
    if (curpos != wxNOT_FOUND) {
        int curline = LineFromPosition(curpos);
        if (curline != wxNOT_FOUND && GetLineVisible(curline) == false) {
            // the caret line is hidden, make sure the caret is visible
            while (curline >= 0) {
                if ((GetFoldLevel(curline) & wxSTC_FOLDLEVELHEADERFLAG) && GetLineVisible(curline)) {
                    SetCaretAt(PositionFromLine(curline));
                    break;
                }
                curline--;
            }
        }
    }
}

// Toggle all the highest-level folds in the selection i.e. if the selection contains folds of level
// 3, 4 and 5, toggle all the level 3 ones
void clEditor::ToggleTopmostFoldsInSelection()
{
    int selStart = GetSelectionStart();
    int selEnd = GetSelectionEnd();
    if (selStart == selEnd) {
        return; // No selection. UpdateUI prevents this from the menu, but not from an accelerator
    }

    int startline = LineFromPos(selStart);
    int endline = LineFromPos(selEnd);
    if (startline == endline) {
        DoToggleFold(startline, "..."); // For a single-line selection just toggle
        return;
    }
    if (startline > endline) {
        wxSwap(startline, endline);
    }

    // Go thru the selection to find the topmost contained fold level. Also ask the first one of
    // this level if it's folded
    int toplevel(wxSTC_FOLDLEVELNUMBERMASK);
    bool expanded(true);
    for (int line = startline; line < endline; ++line) { // not <=. If only the last line of the sel is folded it's
                                                         // unlikely that the user meant it
        if (!GetLineVisible(line)) {
            break;
        }
        if (GetFoldLevel(line) & wxSTC_FOLDLEVELHEADERFLAG) {
            int level = GetFoldLevel(line) & wxSTC_FOLDLEVELNUMBERMASK;
            if (level < toplevel) {
                toplevel = level;
                expanded = GetFoldExpanded(line);
            }
        }
    }
    if (toplevel == wxSTC_FOLDLEVELNUMBERMASK) { // No fold found
        return;
    }

    for (int line = startline; line < endline; ++line) {
        if (GetFoldLevel(line) & wxSTC_FOLDLEVELHEADERFLAG) {
            if ((GetFoldLevel(line) & wxSTC_FOLDLEVELNUMBERMASK) == toplevel && GetFoldExpanded(line) == expanded) {
                DoToggleFold(line, "...");
            }
        }
    }

    // make sure the caret is visible. If it was hidden, place it at the first visible line
    int curpos = GetCurrentPos();
    if (expanded && curpos != wxNOT_FOUND) {
        int curline = LineFromPosition(curpos);
        if (curline != wxNOT_FOUND && GetLineVisible(curline) == false) {
            // the caret line is hidden, make sure the caret is visible
            while (curline >= 0) {
                if ((GetFoldLevel(curline) & wxSTC_FOLDLEVELHEADERFLAG) && GetLineVisible(curline)) {
                    SetCaretAt(PositionFromLine(curline));
                    break;
                }
                curline--;
            }
        }
    }
}

void clEditor::StoreCollapsedFoldsToArray(clEditorStateLocker::VecInt_t& folds) const
{
    clEditorStateLocker::SerializeFolds(
        const_cast<wxStyledTextCtrl*>(static_cast<const wxStyledTextCtrl*>(this)), folds);
}

void clEditor::LoadCollapsedFoldsFromArray(const clEditorStateLocker::VecInt_t& folds)
{
    clEditorStateLocker::ApplyFolds(GetCtrl(), folds);
}

//----------------------------------------------
// Bookmarks
//----------------------------------------------
void clEditor::AddMarker()
{
    int nPos = GetCurrentPos();
    int nLine = LineFromPosition(nPos);
    int nBits = MarkerGet(nLine);
    if (nBits & mmt_standard_bookmarks) {
        clDEBUG() << "Marker already exists in" << GetFileName() << ":" << nLine;
        return;
    }
    MarkerAdd(nLine, GetActiveBookmarkType());

    // Notify about marker changes
    NotifyMarkerChanged(nLine);
}

void clEditor::DelMarker()
{
    int nPos = GetCurrentPos();
    int nLine = LineFromPosition(nPos);
    for (int i = smt_FIRST_BMK_TYPE; i < smt_LAST_BMK_TYPE; ++i) {
        MarkerDelete(nLine, i);
        // Notify about marker changes
        NotifyMarkerChanged(nLine);
    }
}

void clEditor::ToggleMarker()
{
    // Add/Remove marker
    if (!LineIsMarked(mmt_standard_bookmarks)) {
        AddMarker();
    } else {
        while (LineIsMarked(mmt_standard_bookmarks)) {
            DelMarker();
        }
    }
}

bool clEditor::LineIsMarked(enum marker_mask_type mask)
{
    int nPos = GetCurrentPos();
    int nLine = LineFromPosition(nPos);
    int nBits = MarkerGet(nLine);
    // 'mask' is a bitmap representing a bookmark, or a type of breakpt, or...
    return (nBits & mask ? true : false);
}

void clEditor::StoreMarkersToArray(wxArrayString& bookmarks)
{
    clEditorStateLocker::SerializeBookmarks(GetCtrl(), bookmarks);
}

void clEditor::LoadMarkersFromArray(const wxArrayString& bookmarks)
{
    clEditorStateLocker::ApplyBookmarks(GetCtrl(), bookmarks);
}

void clEditor::DelAllMarkers(int which_type)
{
    // Delete all relevant markers from the view
    // If 0, delete just the currently active type, -1 delete them all.
    // Otherwise just the specified type, which will usually be the 'find' bookmark
    if (which_type > 0) {
        MarkerDeleteAll(which_type);
    } else if (which_type == 0) {
        MarkerDeleteAll(GetActiveBookmarkType());
    } else {
        for (size_t bmt = smt_FIRST_BMK_TYPE; bmt <= smt_LAST_BMK_TYPE; ++bmt) {
            MarkerDeleteAll(bmt);
        }
    }

    // delete other markers as well
    SetIndicatorCurrent(1);
    IndicatorClearRange(0, GetLength());

    SetIndicatorCurrent(INDICATOR_WORD_HIGHLIGHT);
    IndicatorClearRange(0, GetLength());

    SetIndicatorCurrent(INDICATOR_HYPERLINK);
    IndicatorClearRange(0, GetLength());

    SetIndicatorCurrent(INDICATOR_DEBUGGER);
    IndicatorClearRange(0, GetLength());

    SetIndicatorCurrent(INDICATOR_FIND_BAR_WORD_HIGHLIGHT);
    IndicatorClearRange(0, GetLength());

    // Notify about marker changes
    NotifyMarkerChanged();
}

size_t clEditor::GetFindMarkers(std::vector<std::pair<int, wxString>>& bookmarksVector)
{
    int nPos = 0;
    int nFoundLine = LineFromPosition(nPos);
    while (nFoundLine < GetLineCount()) {
        nFoundLine = MarkerNext(nFoundLine, GetActiveBookmarkMask());
        if (nFoundLine == wxNOT_FOUND) {
            break;
        }
        wxString snippet = GetLine(nFoundLine);
        snippet.Trim().Trim(false);
        if (!snippet.IsEmpty()) {
            snippet = snippet.Mid(0, snippet.size() > 40 ? 40 : snippet.size());
            if (snippet.size() == 40) {
                snippet << "...";
            }
        }
        bookmarksVector.push_back({nFoundLine + 1, snippet});
        ++nFoundLine;
    }
    return bookmarksVector.size();
}

void clEditor::FindNextMarker()
{
    int nPos = GetCurrentPos();
    int nLine = LineFromPosition(nPos);
    int nFoundLine = MarkerNext(nLine + 1, GetActiveBookmarkMask());
    if (nFoundLine >= 0) {
        // mark this place before jumping to next marker
        CenterLine(nFoundLine);
    } else {
        // We reached the last marker, try again from top
        nLine = LineFromPosition(0);
        nFoundLine = MarkerNext(nLine, GetActiveBookmarkMask());
        if (nFoundLine >= 0) {
            CenterLine(nFoundLine);
        }
    }
    if (nFoundLine >= 0) {
        EnsureVisible(nFoundLine);
        EnsureCaretVisible();
    }
}

void clEditor::FindPrevMarker()
{
    int nPos = GetCurrentPos();
    int nLine = LineFromPosition(nPos);
    int mask = GetActiveBookmarkMask();
    int nFoundLine = MarkerPrevious(nLine - 1, mask);
    if (nFoundLine >= 0) {
        CenterLine(nFoundLine);
    } else {
        // We reached first marker, try again from button
        int nFileSize = GetLength();
        nLine = LineFromPosition(nFileSize);
        nFoundLine = MarkerPrevious(nLine, mask);
        if (nFoundLine >= 0) {
            CenterLine(nFoundLine);
        }
    }
    if (nFoundLine >= 0) {
        EnsureVisible(nFoundLine);
        EnsureCaretVisible();
    }
}

int clEditor::GetActiveBookmarkType() const
{
    if (IsFindBookmarksActive()) {
        return smt_find_bookmark;

    } else {
        return BookmarkManager::Get().GetActiveBookmarkType();
    }
}

enum marker_mask_type clEditor::GetActiveBookmarkMask() const
{
    wxASSERT(1 << smt_find_bookmark == mmt_find_bookmark);
    if (IsFindBookmarksActive()) {
        return mmt_find_bookmark;
    } else {
        return (marker_mask_type)(1 << BookmarkManager::Get().GetActiveBookmarkType());
    }
}

wxString clEditor::GetBookmarkLabel(sci_marker_types type)
{
    wxCHECK_MSG(type >= smt_FIRST_BMK_TYPE && type <= smt_LAST_BMK_TYPE, "", "Invalid marker type");
    wxString label = BookmarkManager::Get().GetMarkerLabel(type);
    if (label.empty()) {
        label = wxString::Format(_("Type %i bookmark"), type - smt_FIRST_BMK_TYPE + 1);
    }

    return label;
}

void clEditor::OnChangeActiveBookmarkType(wxCommandEvent& event)
{
    int requested = event.GetId() - XRCID("BookmarkTypes[start]");
    BookmarkManager::Get().SetActiveBookmarkType(requested + smt_FIRST_BMK_TYPE - 1);
    if ((requested + smt_FIRST_BMK_TYPE - 1) != smt_find_bookmark) {
        SetFindBookmarksActive(false);
    }

    clMainFrame::Get()->SelectBestEnvSet(); // Updates the statusbar display
}

void clEditor::GetBookmarkTooltip(int lineno, wxString& tip, wxString& title)
{
    title << "### " << _("Bookmarks");
    // If we've arrived here we know there's a bookmark on the line; however we don't know which
    // type(s) If multiple, list each, with the visible one first
    int linebits = MarkerGet(lineno);
    if (linebits & GetActiveBookmarkMask()) {
        tip << GetBookmarkLabel((sci_marker_types)GetActiveBookmarkType());
    }

    for (int bmt = smt_FIRST_BMK_TYPE; bmt <= smt_LAST_BMK_TYPE; ++bmt) {
        if (bmt != GetActiveBookmarkType()) {
            if (linebits & (1 << bmt)) {
                if (!tip.empty()) {
                    tip << "\n";
                }
                tip << GetBookmarkLabel((sci_marker_types)bmt);
            }
        }
    }
}

wxFontEncoding clEditor::GetFileEncoding() const
{
    if (m_fileBom.Len() > 0) {
        // The mark at the start of the file says it. It is written again, so the text must fit to it
        return m_fileEncoding;
    }
    // A new choice in the settings wins
    const wxFontEncoding from_settings = m_options->GetFileFontEncoding();
    return m_fileEncoding == wxFONTENCODING_DEFAULT || from_settings != m_settingsEncoding ? from_settings
                                                                                           : m_fileEncoding;
}

void clEditor::SetFileEncoding(wxFontEncoding detected, const wxString& text)
{
    m_settingsEncoding = GetOptions()->GetFileFontEncoding();
    m_fileEncoding = m_settingsEncoding;
    if (const wxFontEncoding from_bom = m_fileBom.Encoding(); from_bom != wxFONTENCODING_SYSTEM) {
        m_fileEncoding = from_bom;
        detected = from_bom;
    }
    if (text.empty()) {
        return;
    }

    // ReadFileWithConversion() tries these in the same order, but it does not tell which one it used
    if (TextFile::IsWideEncoding(detected)) {
        m_fileEncoding = detected;
        return;
    }
    const size_t file_size = FileUtils::GetFileSize(m_fileName) - m_fileBom.Len();
    for (wxFontEncoding encoding : {detected, wxFONTENCODING_UTF8, wxFONTENCODING_ISO8859_1}) {
        if (EncodeText(text, encoding).length() == file_size) {
            m_fileEncoding = encoding;
            return;
        }
    }
}

bool clEditor::ReadFromDisk(wxString& text, BOM& bom, wxFontEncoding& encoding) const
{
    bom.Clear();
    if (TextFile::IsWideEncoding(encoding)) {
        // It is found in the file again. As a guess it is wrong: most files can be read as UTF-16
        encoding = m_options->GetFileFontEncoding();
    }
    wxFontEncoding wide_encoding = wxFONTENCODING_DEFAULT;
    if (ReadFileWithConversion(m_fileName.GetFullPath(), text, encoding, &bom, &wide_encoding)) {
        if (wide_encoding != wxFONTENCODING_DEFAULT) {
            encoding = wide_encoding;
        }
        return true;
    }
    // No text: this is fine only for an empty file
    return m_fileName.FileExists() && m_fileName.IsFileReadable() &&
           FileUtils::GetFileSize(m_fileName) <= static_cast<size_t>(bom.Len());
}

void clEditor::SetDiskText(const wxString& text) { m_diskTextHash = HashOf(text); }

wxFontEncoding clEditor::DetectEncoding(const wxString& filename)
{
    wxFontEncoding encoding = GetOptions()->GetFileFontEncoding();
#if defined(USE_UCHARDET)
    wxFile file(filename);
    if (!file.IsOpened())
        return encoding;

    size_t size = file.Length();
    if (size == 0) {
        file.Close();
        return encoding;
    }

    wxByte* buffer = (wxByte*)malloc(sizeof(wxByte) * (size + 4));
    if (!buffer) {
        file.Close();
        return encoding;
    }
    buffer[size + 0] = 0;
    buffer[size + 1] = 0;
    buffer[size + 2] = 0;
    buffer[size + 3] = 0;

    size_t readBytes = file.Read((void*)buffer, size);
    bool result = false;
    if (readBytes > 0) {
        uchardet_t ud = uchardet_new();
        if (0 == uchardet_handle_data(ud, (const char*)buffer, readBytes)) {
            uchardet_data_end(ud);
            wxString charset(uchardet_get_charset(ud));
            charset.MakeUpper();
            if (charset.find("UTF-8") != wxString::npos) {
                encoding = wxFONTENCODING_UTF8;
            } else if (charset.find("GB18030") != wxString::npos) {
                encoding = wxFONTENCODING_GB2312;
            } else if (charset.find("BIG5") != wxString::npos) {
                encoding = wxFONTENCODING_BIG5;
            } else if (charset.find("EUC-JP") != wxString::npos) {
                encoding = wxFONTENCODING_EUC_JP;
            } else if (charset.find("EUC-KR") != wxString::npos) {
                encoding = wxFONTENCODING_EUC_KR;
            } else if (charset.find("WINDOWS-1252") != wxString::npos) {
                encoding = wxFONTENCODING_CP1252;
            } else if (charset.find("WINDOWS-1255") != wxString::npos) {
                encoding = wxFONTENCODING_CP1255;
            } else if (charset.find("ISO-8859-8") != wxString::npos) {
                encoding = wxFONTENCODING_ISO8859_8;
            } else if (charset.find("SHIFT_JIS") != wxString::npos) {
                encoding = wxFONTENCODING_SHIFT_JIS;
            }
        }
        uchardet_delete(ud);
    }
    file.Close();
    free(buffer);
#endif
    return encoding;
}

void clEditor::DoUpdateLineNumbers(bool relative_numbers, bool force)
{
    auto state = EditorViewState::From(this);
    if (state == m_editorState && !force) {
        return;
    }

    if (!GetOptions()->IsLineNumberHighlightCurrent() && !force)
        return;

    int linesOnScreen = LinesOnScreen();
    int current_line = GetCurrentLine();

    std::vector<int> lines;
    lines.reserve(linesOnScreen);

    // GetFirstVisibleLine() does not report the correct visible line when
    // there are folded lines above it, so we calculate it manually
    int lastLine = GetNumberOfLines();
    int counter = 0;

    // this should return the real first visible line number
    int first_visible_line = DocLineFromVisible(GetFirstVisibleLine());

    wxString line_text;
    line_text.reserve(100);

    // now calculate the last line that we want draw
    int curline = first_visible_line;
    counter = 0;
    while ((counter < linesOnScreen + 1) && curline <= lastLine) {
        if (GetLineVisible(curline)) {
            counter++;
            lines.push_back(curline);
        }
        curline++;
    }

    // first: the real line number
    // second: line number to display in the margin
    // when relative_numbers is TRUE, the values are
    // different, otherwise, they are identical
    std::vector<std::pair<int, int>> lines_to_draw;

    // update the lines to relative if needed
    // this method takes folded / annotations lines into consideration
    //
    // 10 | ..
    // 11 + folded line
    // 15 | ..
    // 16 | <== current line
    // 17 + folded line
    // 20 | ..
    //
    // Becomes:
    //
    // ||
    // \/
    //
    // 6  | ..
    // 5  + folded line
    // 1  | ..
    // 16 | <== current line
    // 1  + folded line
    // 4  | ..
    lines_to_draw.reserve(lines.size());
    for (int line : lines) {
        if (relative_numbers) {
            if (line < current_line) {
                lines_to_draw.push_back({line, current_line - line});
            } else if (line == current_line) {
                // nothing to be done here
                lines_to_draw.push_back({line, line + 1});
            } else {
                lines_to_draw.push_back({line, line - current_line});
            }
        } else {
            lines_to_draw.push_back({line, line + 1});
        }
    }

    // set the line numbers, taking hidden lines into consideration
    for (auto& [line_number, line_to_render] : lines_to_draw) {
        line_text.Printf(wxT("%d"), line_to_render);
        MarginSetText(line_number, line_text);

        bool is_current_line = (line_number == current_line);
        if (m_trackChanges) {
            if (auto iter = m_modifiedLines.find(line_number); iter != m_modifiedLines.end()) {
                const auto& line_status = iter->second;
                if (line_status == LINE_MODIFIED) {
                    MarginSetStyle(line_number, is_current_line ? STYLE_CURRENT_LINE_MODIFIED : STYLE_MODIFIED_LINE);
                } else if (line_status == LINE_SAVED) {
                    MarginSetStyle(line_number, is_current_line ? STYLE_CURRENT_LINE_SAVED : STYLE_SAVED_LINE);
                } else {
                    MarginSetStyle(line_number, is_current_line ? STYLE_CURRENT_LINE : STYLE_NORMAL_LINE);
                }
            } else {
                // normal line
                MarginSetStyle(line_number, is_current_line ? STYLE_CURRENT_LINE : STYLE_NORMAL_LINE);
            }
        } else {
            MarginSetStyle(line_number, is_current_line ? STYLE_CURRENT_LINE : STYLE_NORMAL_LINE);
        }
    }
}

void clEditor::UpdateLineNumbers(bool force)
{
    OptionsConfigPtr c = GetOptions();
    if (!c->GetDisplayLineNumbers() || !c->IsLineNumberHighlightCurrent()) {
        return;
    }
    DoUpdateLineNumbers(c->GetRelativeLineNumbers(), force);
}

void clEditor::OpenFile()
{
    wxBusyCursor bc;
    wxWindowUpdateLocker locker(this);
    SetReloadingFile(true);

    DoCancelCalltip();
    GetFunctionTip()->Deactivate();

    if (m_fileName.GetFullPath().IsEmpty() == true || !m_fileName.FileExists()) {
        SetEOLMode(GetEOLByOS());
        SetReloadingFile(false);
        return;
    }

    // State locker (on dtor it restores: bookmarks, current line, breakpoints and folds)
    clEditorStateLocker stateLocker(GetCtrl());

    int lineNumber = GetCurrentLine();
    m_mgr->GetStatusBar()->SetMessage(_("Loading file..."));

    wxString text;

    // Read the file we currently support:
    // BOM, Auto-Detect encoding & User defined encoding
    m_fileBom.Clear();
    wxFontEncoding encoding = DetectEncoding(m_fileName.GetFullPath());
    ReadFromDisk(text, m_fileBom, encoding);
    SetFileEncoding(encoding, text);

    SetText(text);
    SetDiskText(text);

    m_modifyTime = GetFileLastModifiedTime();

    SetSavePoint();
    EmptyUndoBuffer();
    GetCommandsProcessor().Reset();

    // Update the editor properties
    UpdateOptions();
    UpdateLineNumberMarginWidth();
    UpdateColours();
    SetEOL();

    int doclen = GetLength();
    int lastLine = LineFromPosition(doclen);
    lineNumber > lastLine ? lineNumber = lastLine : lineNumber;

    SetEnsureCaretIsVisible(PositionFromLine(lineNumber));

    // mark read only files
    clMainFrame::Get()->GetMainBook()->MarkEditorReadOnly(this);
    SetReloadingFile(false);

    // Notify that a file has been loaded into the editor
    clCommandEvent fileLoadedEvent(wxEVT_FILE_LOADED);
    fileLoadedEvent.SetFileName(FileUtils::RealPath(GetFileName().GetFullPath()));
    EventNotifier::Get()->AddPendingEvent(fileLoadedEvent);

    SetProperty(wxT("lexer.cpp.track.preprocessor"), wxT("0"));
    SetProperty(wxT("lexer.cpp.update.preprocessor"), wxT("0"));
    m_mgr->GetStatusBar()->SetMessage(_("Ready"));
    CallAfter(&clEditor::SetProperties);
}

void clEditor::SetEditorText(const wxString& text)
{
    wxWindowUpdateLocker locker(this);
    SetText(text);

    // remove breakpoints belongs to this file
    DelAllBreakpointMarkers();
}

void clEditor::CreateRemote(const wxString& local_path, const wxString& remote_path, const wxString& ssh_account)
{
    SetFileName(local_path);

#if USE_SFTP
    m_watcher = std::make_unique<clWatchedFileLocker>(remote_path, ssh_account, this);
#endif

    SetProject(wxEmptyString);
    SetSyntaxHighlight(false);
    // mark this file as remote by setting a remote data
    IEditor::SetClientData("sftp", std::make_unique<SFTPClientData>(local_path, remote_path, ssh_account));
    OpenFile();
}

void clEditor::NotifyFileClosed(const wxString& path)
{
    // Also when the file does not exist any more: the language servers and the "Problems" tab still know it. A new file
    // that was never saved has no folder
    if (wxFileName(path).IsAbsolute()) {
        clCommandEvent event(wxEVT_FILE_CLOSED);
        event.SetFileName(path);
        EventNotifier::Get()->AddPendingEvent(event);
    }
}

void clEditor::FileMoved(const wxFileName& new_path)
{
    NotifyFileClosed(GetFileName().GetFullPath()); // the file is not there any more, so its real path is not known
    SetFileName(new_path);
    m_watcher = std::make_unique<clWatchedFileLocker>(new_path.GetFullPath(), this);
    SetSyntaxHighlight(false);
}

void clEditor::Create(const wxString& project, const wxFileName& fileName)
{
    // set the file name
    SetFileName(fileName);
    m_watcher = std::make_unique<clWatchedFileLocker>(fileName.GetFullPath(), this);

    // set the project name
    SetProject(project);

    // let the editor choose the syntax highlight to use according to file extension
    // and set the editor properties to default
    SetSyntaxHighlight(false); // Don't call 'UpdateColors' it is called in 'OpenFile'

    // reload the file from disk
    OpenFile();
}

void clEditor::InsertTextWithIndentation(const wxString& text, int lineno)
{
    wxString textTag = FormatTextKeepIndent(text, PositionFromLine(lineno));
    InsertText(PositionFromLine(lineno), textTag);
}

wxString clEditor::FormatTextKeepIndent(const wxString& text, int pos, size_t flags)
{
    // keep the page indentation level
    wxString textToInsert(text);
    wxString indentBlock;

    int indentSize = 0;
    int indent = 0;

    if (flags & Format_Text_Indent_Prev_Line) {
        indentSize = GetIndent();
        int foldLevel = (GetFoldLevel(LineFromPosition(pos)) & wxSTC_FOLDLEVELNUMBERMASK) - wxSTC_FOLDLEVELBASE;
        indent = foldLevel * indentSize;

    } else {
        indentSize = GetIndent();
        indent = GetLineIndentation(LineFromPosition(pos));
    }

    if (GetUseTabs()) {
        if (indentSize)
            indent = indent / indentSize;

        for (int i = 0; i < indent; i++) {
            indentBlock << wxT("\t");
        }
    } else {
        for (int i = 0; i < indent; i++) {
            indentBlock << wxT(" ");
        }
    }

    wxString eol = GetEolString();
    textToInsert.Replace(wxT("\r"), wxT("\n"));
    wxStringTokenizerMode tokenizerMode = (flags & Format_Text_Save_Empty_Lines) ? wxTOKEN_RET_EMPTY : wxTOKEN_STRTOK;
    wxArrayString lines = wxStringTokenize(textToInsert, wxT("\n"), tokenizerMode);

    textToInsert.Clear();
    for (size_t i = 0; i < lines.GetCount(); i++) {
        textToInsert << indentBlock;
        textToInsert << lines.Item(i) << eol;
    }
    return textToInsert;
}

void clEditor::OnContextMenu(wxContextMenuEvent& event)
{
    wxString selectText = GetSelectedText();
    wxPoint pt = event.GetPosition();
    if (pt != wxDefaultPosition) { // Analyze position only for mouse-originated events
        wxPoint clientPt = ScreenToClient(pt);

        // If the right-click is in the margin, provide a different context menu: bookmarks/breakpts
        int margin = 0;
        for (int n = 0; n < LAST_MARGIN_ID;
             ++n) { // Assume a click anywhere to the left of the fold margin is for markers
            margin += GetMarginWidth(n);
        }

        if (clientPt.x < margin) {
            GotoPos(PositionFromPoint(clientPt));
            DoBreakptContextMenu(clientPt);
            return;
        }

        int closePos = PositionFromPointClose(clientPt.x, clientPt.y);
        if (closePos != wxNOT_FOUND) {
            if (!selectText.IsEmpty()) {
                // If the selection text is placed under the cursor,
                // keep it selected, else, unselect the text
                // and place the caret to be under cursor
                int selStart = GetSelectionStart();
                int selEnd = GetSelectionEnd();
                if (closePos < selStart || closePos > selEnd) {
                    // cursor is not over the selected text, unselect and re-position caret
                    SetCaretAt(closePos);
                }
            } else {
                // no selection, just place the caret
                SetCaretAt(closePos);
            }
        }
    }
    // Let the plugins handle this event first
    wxCommandEvent contextMenuEvent(wxEVT_CMD_EDITOR_CONTEXT_MENU, GetId());
    contextMenuEvent.SetEventObject(this);
    if (EventNotifier::Get()->ProcessEvent(contextMenuEvent))
        return;

    wxMenu* menu = m_context->GetMenu();
    if (!menu)
        return;

    // Let the context add it dynamic content
    m_context->AddMenuDynamicContent(menu);

    // add the debugger (if currently running) to add its dynamic content
    IDebugger* debugger = DebuggerMgr::Get().GetActiveDebugger();
    if (debugger && debugger->IsRunning()) {
        AddDebuggerContextMenu(menu);
    }

    // turn the popupIsOn value to avoid annoying
    // calltips from firing while our menu is popped
    m_popupIsOn = true;

    // Notify about menu is about to be shown
    clContextMenuEvent menuEvent(wxEVT_CONTEXT_MENU_EDITOR);
    menuEvent.SetEditor(this);
    menuEvent.SetMenu(menu);
    EventNotifier::Get()->ProcessEvent(menuEvent);

    // let the plugins hook their content
    PluginManager::Get()->HookPopupMenu(menu, MenuTypeEditor);

    // +++++------------------------------------------------------
    // if the selection is URL, offer to open it in the browser
    // +++++------------------------------------------------------
    wxString selectedText = GetSelectedText();
    if (!selectedText.IsEmpty() && !selectedText.Contains("\n")) {
        if (selectText.StartsWith("https://") || selectText.StartsWith("http://")) {
            // Offer to open the URL
            if (ID_OPEN_URL == wxNOT_FOUND) {
                ID_OPEN_URL = ::wxNewId();
            }

            wxString text;
            text << "Open: " << selectText;
            menu->PrependSeparator();
            menu->Prepend(ID_OPEN_URL, text);
            menu->Bind(wxEVT_MENU, &clEditor::OpenURL, this, ID_OPEN_URL);
        }
    }
    // +++++--------------------------
    // Popup the menu
    // +++++--------------------------
    CursorChanger cd{this};
    clKeyboardManager::Get()->RemoveMissingCommands(*menu);
    clKeyboardManager::Get()->UpdateMenuShortcuts(*menu);
    PopupMenu(menu);
    wxDELETE(menu);

    m_popupIsOn = false;
    event.Skip();
}

void clEditor::OnKeyDown(wxKeyEvent& event)
{
    __PERF_IF_ENABLED(BlockTimer timer{"clEditor::OnKeyDown"})
    if (event.GetKeyCode() == WXK_ESCAPE && m_pressedBreakpointLine != wxNOT_FOUND) {
        // Leave the breakpoint where it was
        EndBreakpointDrag();
        return;
    }
    if (m_calltipTimer.IsRunning()) {
        // The tip is open only because the mouse may be on its way to it
        DoCancelCalltip();
    }
    // Scintilla replaces a selection inside one line with the Tab. Indent the line instead, and keep the selection.
    // The completion list and the snippet fields got the key before us
    if (event.GetKeyCode() == WXK_TAB && (event.GetModifiers() == wxMOD_NONE || event.GetModifiers() == wxMOD_SHIFT) &&
        HasSelectionInsideLine()) {
        IndentLines(!event.ShiftDown());
        return;
    }
    if (event.GetKeyCode() == WXK_BACK) {
        bool is_pos_before_whitespace = wxIsspace(SafeGetChar(PositionBefore(GetCurrentPos())));
        bool backspace_triggers_cc = TagsManagerST::Get()->GetCtagsOptions().GetFlags() & CC_BACKSPACE_TRIGGER;
        if (backspace_triggers_cc && !is_pos_before_whitespace && !m_calltip) {
            // try to code complete
            LSP::Manager::GetInstance().CodeComplete(this, LSP::CompletionItem::kTriggerUser);
        }
    }

    m_prevSelectionInfo.Clear();
    // A quote or a bracket that is typed over a snippet field replaces the text of the field, it does not wrap it
    if (HasSelection() && !clSnippetManager::Get().IsFieldSelected(this)) {
        __PERF_IF_ENABLED(BlockTimer timer_selection{"HasSelection"})
        for (int i = 0; i < GetSelections(); ++i) {
            int selStart = GetSelectionNStart(i);
            int selEnd = GetSelectionNEnd(i);
            if (selEnd > selStart) {
                m_prevSelectionInfo.AddSelection(selStart, selEnd);
            } else {
                m_prevSelectionInfo.Clear();
                break;
            }
        }
        m_prevSelectionInfo.Sort();
    }

    bool escapeUsed = false; // If the quickfind bar is open we'll use an ESC to close it; but only
                             // if we've not already used it for something else

    // Hide tooltip dialog if its ON
    IDebugger* dbgr = DebuggerMgr::Get().GetActiveDebugger();
    bool dbgTipIsShown = ManagerST::Get()->GetDebuggerTip()->IsShown();
    bool keyIsControl = event.GetModifiers() == wxMOD_CONTROL;

    if (keyIsControl) {
        // Debugger tooltip is shown when clicking 'Control/CMD'
        // while the mouse is over a word
        wxPoint pt = ScreenToClient(wxGetMousePosition());
        int pos = PositionFromPointClose(pt.x, pt.y);
        if (pos != wxNOT_FOUND) {
            // try the selection first
            wxString word = GetSelectedText();
            if (word.empty()) {
                // pick the word next to the cursor
                word = GetWordAtPosition(pos, false);
            }

            if (!word.IsEmpty()) {
                clDebugEvent tipEvent(wxEVT_DBG_EXPR_TOOLTIP);
                tipEvent.SetString(word);
                if (EventNotifier::Get()->ProcessEvent(tipEvent)) {
                    return;
                }
            }
        }
    }

    if (dbgTipIsShown && !keyIsControl) {

        // If any key is pressed, but the CONTROL key hide the
        // debugger tip
        ManagerST::Get()->GetDebuggerTip()->HideDialog();

        // Destroy any floating tooltips out there
        clCommandEvent destroyEvent(wxEVT_TOOLTIP_DESTROY);
        EventNotifier::Get()->AddPendingEvent(destroyEvent);

        escapeUsed = true;

    } else if (dbgr && dbgr->IsRunning() && ManagerST::Get()->DbgCanInteract() && keyIsControl) {

        DebuggerInformation info;
        DebuggerMgr::Get().GetDebuggerInformation(dbgr->GetName(), info);

        if (info.showTooltipsOnlyWithControlKeyIsDown) {
            // CONTROL Key + Debugger is running and interactive
            // and no debugger tip is shown -> emulate "Dwell" event
            wxStyledTextEvent sciEvent;
            wxPoint pt(ScreenToClient(wxGetMousePosition()));
            sciEvent.SetPosition(PositionFromPointClose(pt.x, pt.y));

            m_context->OnDbgDwellStart(sciEvent);
        }
    }

    if (event.GetKeyCode() == WXK_ESCAPE) {

        // Destroy any floating tooltips out there
        clCommandEvent destroyEvent(wxEVT_TOOLTIP_DESTROY);
        EventNotifier::Get()->AddPendingEvent(destroyEvent);

        // if we are in fullscreen mode, hitting ESC will disable this
        wxFrame* mainframe = EventNotifier::Get()->TopFrame();
        if (mainframe->IsFullScreen()) {
            mainframe->ShowFullScreen(
                false,
                wxFULLSCREEN_NOMENUBAR | wxFULLSCREEN_NOTOOLBAR | wxFULLSCREEN_NOBORDER | wxFULLSCREEN_NOCAPTION);
        }

        if (GetFunctionTip()->IsActive()) {
            GetFunctionTip()->Deactivate();
            escapeUsed = true;
        }

        // If we've not already used ESC, there's a reasonable chance that the user wants to close
        // the QuickFind bar
        if (!escapeUsed) {
            clMainFrame::Get()->GetMainBook()->ShowQuickBar(
                false); // There's no easy way to tell if it's actually showing, so just do a Close
            // In addition, if we have multiple selections, de-select them
            if (GetSelections()) {
                clEditorStateLocker editor(this);
                ClearSelections();
            }
        }
    }

    {
        __PERF_IF_ENABLED(BlockTimer context_key_down{"ContextKeyDown"})
        m_context->OnKeyDown(event);
    }
}

void clEditor::OnLeftUp(wxMouseEvent& event)
{
    __PERF_IF_ENABLED(BlockTimer timer{"OnLeftUp"})
    m_isDragging = false; // We can't still be in D'n'D, so stop disabling callticks

    if (m_pressedBreakpointLine != wxNOT_FOUND) {
        const int from_line = m_pressedBreakpointLine;
        const bool dragged = m_draggingBreakpoint;
        const int to_line = m_hoverBreakpointLine;
        EndBreakpointDrag();
        if (!dragged) {
            // A click
            GotoLine(from_line);
            ToggleBreakpoint(from_line + 1);
        } else if (to_line != wxNOT_FOUND) {
            MoveBreakpoint(from_line, to_line);
        }
        return;
    }

    if (m_pressedIconLine != wxNOT_FOUND) {
        const int line = std::exchange(m_pressedIconLine, wxNOT_FOUND);
        // As with every button: only when the mouse is still on it
        if (GetMarginAt(event.GetPosition()) == m_pressedIconMargin && GetLineAtY(event.GetY()) == line) {
            // Not now: GTK must be done with this event before a menu opens
            CallAfter(&clEditor::ClickMarginIcon, m_pressedIconMargin, line);
        }
        event.Skip();
        return;
    }

    PostCmdEvent(wxEVT_EDITOR_CLICKED);
    if (m_ignoreLeftUp) {
        // Scintilla did not get the button down event, so it does not get the button up event either
        m_ignoreLeftUp = false;
    } else {
        event.Skip();
    }

    {
        __PERF_IF_ENABLED(BlockTimer timer_line_numbers{"UpdateLineNumbers"})
        UpdateLineNumbers(true);
    }
}

void clEditor::OnLeaveWindow(wxMouseEvent& event)
{
    m_hyperLinkIndicatroStart = wxNOT_FOUND;
    m_hyperLinkIndicatroEnd = wxNOT_FOUND;

    SetIndicatorCurrent(INDICATOR_HYPERLINK);
    IndicatorClearRange(0, GetLength());
    if (m_pressedBreakpointLine == wxNOT_FOUND) {
        ClearMarginsHover();
    }
    event.Skip();
}

int clEditor::GetMarginAt(const wxPoint& pt) const
{
    int right = 0;
    for (int margin = 0; margin <= LAST_MARGIN_ID; ++margin) {
        right += GetMarginWidth(margin);
        if (pt.x >= 0 && pt.x < right) {
            return margin;
        }
    }
    return wxNOT_FOUND;
}

int clEditor::GetLineAtY(int y) const
{
    auto* self = const_cast<clEditor*>(this);
    const int line = self->LineFromPosition(self->PositionFromPoint(wxPoint(0, y)));
    const int top = self->PointFromPosition(self->PositionFromLine(line)).y;
    const int height = self->TextHeight(line) * std::max(1, self->WrapCount(line));
    return y < top + height ? line : wxNOT_FOUND;
}

bool clEditor::IsNearChangesStrip(const wxPoint& pt, int line) const
{
    if (line == wxNOT_FOUND || GetMarginWidth(CHANGES_MARGIN_ID) == 0 ||
        !(const_cast<clEditor*>(this)->MarkerGet(line) & mmt_all_git)) {
        return false;
    }
    const int left = GetMarginWidth(FOLD_MARGIN_ID) + GetMarginWidth(NUMBER_MARGIN_ID);
    const int right = left + GetMarginWidth(CHANGES_MARGIN_ID);
    const int tolerance = FromDIP(CHANGES_MARGIN_TOLERANCE);
    return pt.x >= left - tolerance && pt.x < right + (m_changesMarginGrown ? 0 : tolerance);
}

void clEditor::SetChangesMarginGrown(bool grown)
{
    if (m_changesMarginGrown == grown) {
        return;
    }
    // Take the space from the margin next to it, so the text does not move
    const int delta = FromDIP(CHANGES_MARGIN_WIDTH_HOVER) - FromDIP(CHANGES_MARGIN_WIDTH);
    const int symbols_width = GetMarginWidth(SYMBOLS_MARGIN_ID);
    if (GetMarginWidth(CHANGES_MARGIN_ID) == 0 || symbols_width == 0) {
        return;
    }
    m_changesMarginGrown = grown;
    SetMarginWidth(CHANGES_MARGIN_ID, FromDIP(grown ? CHANGES_MARGIN_WIDTH_HOVER : CHANGES_MARGIN_WIDTH));
    SetMarginWidth(SYMBOLS_MARGIN_ID, symbols_width + (grown ? -delta : delta));
}

void clEditor::ShowFoldArrows(bool show)
{
    if (!m_foldArrowsOnHover || m_foldArrowsShown == show) {
        return;
    }
    m_foldArrowsShown = show;
    const int symbol = show ? wxSTC_MARK_ARROWDOWN : wxSTC_MARK_EMPTY;
    MarkerDefine(wxSTC_MARKNUM_FOLDEROPEN, symbol);
    MarkerDefine(wxSTC_MARKNUM_FOLDEROPENMID, symbol);
}

void clEditor::ShowHoverBreakpoint(int line)
{
    if (line == m_hoverBreakpointLine) {
        return;
    }
    // Remove it from the whole file, not only from the last line: there must never be a second one
    MarkerDeleteAll(smt_hover_breakpoint);
    m_hoverBreakpointLine = line;
    // A marker without a visible margin colours the whole line
    if (line != wxNOT_FOUND && GetMarginWidth(SYMBOLS_MARGIN_ID) > 0) {
        MarkerAdd(line, smt_hover_breakpoint);
    }
}

void clEditor::UpdateMarginsHover(const wxPoint& pt)
{
    const int margin = GetMarginAt(pt);
    const int line = margin == wxNOT_FOUND ? wxNOT_FOUND : GetLineAtY(pt.y);
    ShowFoldArrows(margin != wxNOT_FOUND);

    const bool near_changes = IsNearChangesStrip(pt, line);
    SetChangesMarginGrown(near_changes);

    int breakpoint_line = wxNOT_FOUND;
    if (line != wxNOT_FOUND && !near_changes && IsBreakpointsMargin(margin)) {
        const int markers = MarkerGet(line);
        if (!IsMarginButton(margin, markers) && !(markers & (mmt_all_breakpoints | mmt_compiler))) {
            breakpoint_line = line;
        }
    }
    ShowHoverBreakpoint(breakpoint_line);
}

void clEditor::ClearMarginsHover()
{
    ShowFoldArrows(false);
    SetChangesMarginGrown(false);
    ShowHoverBreakpoint(wxNOT_FOUND);
}

void clEditor::UpdateRunMargin()
{
    const bool show = GetOptions()->GetDisplayBookmarkMargin() && MarkerNext(0, mmt_run_main) != wxNOT_FOUND;
    SetMarginWidth(RUN_MARGIN_ID, show ? FromDIP(MARGIN_WIDTH) : 0);
}

void clEditor::DoSetSize(int x, int y, int width, int height, int flags)
{
    // Not a complete new place: only the values that are given
    if (x != wxDefaultCoord || (flags & wxSIZE_ALLOW_MINUS_ONE)) {
        m_fullRect.x = x;
    }
    if (y != wxDefaultCoord || (flags & wxSIZE_ALLOW_MINUS_ONE)) {
        m_fullRect.y = y;
        y += m_topSpace;
    }
    if (width != wxDefaultCoord) {
        m_fullRect.width = width;
    }
    if (height != wxDefaultCoord) {
        m_fullRect.height = height;
        height = std::max(1, height - m_topSpace);
    }
    wxStyledTextCtrl::DoSetSize(x, y, width, height, flags);
}

void clEditor::SetTopSpace(int height)
{
    if (height == m_topSpace) {
        return;
    }
    m_topSpace = height;
    if (m_fullRect.width > 0 && m_fullRect.height > 0) {
        SetSize(m_fullRect, wxSIZE_ALLOW_MINUS_ONE);
    }
}

void clEditor::UpdateBulbMargin()
{
    const bool show =
        m_hasBulbs && GetOptions()->GetDisplayBookmarkMargin() && clConfig::Get().Read(kConfigShowLightBulbs, true);
    // The text can be bigger than usual: the zoom of the editor, or the text size of the desktop
    const int size = std::max(FromDIP(MARGIN_WIDTH - 2), TextHeight(0) * 2 / 3);
    SetMarginWidth(BULB_MARGIN_ID, show ? size + FromDIP(2) : 0);
    if (!show) {
        // A marker without a visible margin colours the whole line
        MarkerDefine(smt_light_bulb, wxSTC_MARK_EMPTY);
        MarkerDefine(smt_light_bulb_fix, wxSTC_MARK_EMPTY);
        return;
    }
    const wxColour colour = DrawingUtils::IsDark(StyleGetBackground(0)) ? wxColour("#FFCC33") : wxColour("#C99700");
    MarkerDefineBitmap(smt_light_bulb, DrawBulb(false, colour, size));
    MarkerDefineBitmap(smt_light_bulb_fix, DrawBulb(true, colour, size));
}

void clEditor::ShowFixBulbs(const std::set<int>& lines)
{
    if (!m_hasBulbs) {
        m_hasBulbs = true;
        UpdateBulbMargin();
    }
    MarkerDeleteAll(smt_light_bulb_fix);
    for (const int line : lines) {
        MarkerAdd(line, smt_light_bulb_fix);
        MarkerDelete(line, smt_light_bulb); // one bulb is enough
    }
}

void clEditor::ShowCaretBulb(int line)
{
    MarkerDeleteAll(smt_light_bulb);
    if (line == wxNOT_FOUND) {
        return;
    }
    if (!m_hasBulbs) {
        m_hasBulbs = true;
        UpdateBulbMargin();
    }
    if (!(MarkerGet(line) & (1 << smt_light_bulb_fix))) {
        MarkerAdd(line, smt_light_bulb);
    }
}

void clEditor::ClickMarginIcon(int margin, int line)
{
    if (margin == RUN_MARGIN_ID) {
        ClickRunIcon(line);
    } else if (MarkerGet(line) & mmt_all_light_bulbs) {
        clEditorEvent event_clicked{wxEVT_EDITOR_LIGHT_BULB_CLICKED};
        event_clicked.SetFileName(GetRemotePathOrLocal());
        event_clicked.SetLineNumber(line);
        EventNotifier::Get()->QueueEvent(event_clicked.Clone());
    }
}

bool clEditor::ClickRunIcon(int line)
{
    if (!(MarkerGet(line) & mmt_run_main)) {
        return false;
    }
    clEditorEvent event_run_clicked{wxEVT_EDITOR_RUN_ICON_CLICKED};
    event_run_clicked.SetFileName(GetRemotePathOrLocal());
    event_run_clicked.SetLineNumber(line + 1);
    EventNotifier::Get()->ProcessEvent(event_run_clicked);
    return true;
}

void clEditor::MoveBreakpoint(int from_line, int to_line)
{
    if (from_line == to_line || (MarkerGet(to_line) & mmt_all_breakpoints)) {
        return;
    }
    const wxString file_path = GetRemotePathOrLocal();
    clDebugEvent move_event(wxEVT_DBG_UI_MOVE_BREAKPOINT);
    move_event.SetFileName(file_path);
    move_event.SetLineNumber(from_line + 1);
    move_event.SetInt(to_line + 1);
    if (!EventNotifier::Get()->ProcessEvent(move_event)) {
        ManagerST::Get()->GetBreakpointsMgr()->MoveBreakpoint(file_path, from_line + 1, to_line + 1);
    }
}

void clEditor::EndBreakpointDrag()
{
    m_pressedBreakpointLine = wxNOT_FOUND;
    m_draggingBreakpoint = false;
    ShowHoverBreakpoint(wxNOT_FOUND);
    // Scintilla remembers which cursor it has set, and does not set the same one again
    SetCursor(m_cursorBeforeDrag);
    if (HasCapture()) {
        ReleaseMouse();
    }
}

void clEditor::OnCaptureLost(wxMouseCaptureLostEvent& event)
{
    if (m_pressedBreakpointLine != wxNOT_FOUND) {
        EndBreakpointDrag();
    } else {
        event.Skip();
    }
}

int clEditor::FindLinkAt(const wxPoint& pt, int& start, int& end)
{
    const int offset = FromDIP(6);
    for (int dx : {0, -offset, offset}) {
        const int pos = PositionFromPointClose(pt.x + dx, pt.y);
        if (pos != wxSTC_INVALID_POSITION && m_context->GetHyperlinkRange(pos, start, end)) {
            // On the word itself, not after its last character
            return std::max(start, std::min(pos, PositionBefore(end)));
        }
    }
    start = end = wxNOT_FOUND;
    return wxNOT_FOUND;
}

void clEditor::OnFocusLost(wxFocusEvent& event)
{
    m_isFocused = false;
    event.Skip();
    UpdateLineNumbers(true);

    // release the tooltip
    DoCancelCalltip();
    DoCancelCodeCompletionBox();

    if (HasCapture()) {
        ReleaseMouse();
    }

    clCommandEvent focus_lost{wxEVT_STC_LOST_FOCUS};
    EventNotifier::Get()->AddPendingEvent(focus_lost);
}

void clEditor::OnMotion(wxMouseEvent& event)
{
    if (m_pressedBreakpointLine != wxNOT_FOUND) {
        if (!event.LeftIsDown()) {
            EndBreakpointDrag();
            return;
        }
        // A small movement is still a click
        const int threshold = std::max(FromDIP(5), TextHeight(0) / 2);
        if (!m_draggingBreakpoint && std::abs(event.GetY() - m_pressedBreakpointPt.y) > threshold) {
            m_draggingBreakpoint = true;
        }
        if (m_draggingBreakpoint) {
            // Show where the breakpoint will be. Too far to the right: the drop is ignored
            const bool is_valid = event.GetX() < m_pressedBreakpointPt.x + FromDIP(150);
            const int line = is_valid ? GetLineAtY(event.GetY()) : wxNOT_FOUND;
            ShowHoverBreakpoint(line);
            SetCursor(wxCursor(line == wxNOT_FOUND ? wxCURSOR_NO_ENTRY : wxCURSOR_HAND));
        }
        return;
    }
    if (!event.LeftIsDown()) {
        UpdateMarginsHover(event.GetPosition());
    }

    int mod = GetCodeNavModifier();
    // While the left button is down, let Scintilla handle the drag (for example, a rectangular selection)
    if (event.GetModifiers() == mod && mod != wxMOD_NONE && !event.LeftIsDown()) {

        m_hyperLinkIndicatroStart = wxNOT_FOUND;
        m_hyperLinkIndicatroEnd = wxNOT_FOUND;

        SetIndicatorCurrent(INDICATOR_HYPERLINK);
        IndicatorClearRange(0, GetLength());
        DoMarkHyperlink(event, true);
    } else {
        event.Skip();
        if (GetSTCCursor() != wxSTC_CURSORNORMAL) {
            SetSTCCursor(wxSTC_CURSORNORMAL);
        }
    }
}

void clEditor::OnLeftDown(wxMouseEvent& event)
{
    __PERF_IF_ENABLED(BlockTimer timer{"clEditor::OnLeftDown"})

    HighlightWord(false);
    wxDELETE(m_richTooltip);

    {
        // Clear context word highlight
        __PERF_IF_ENABLED(BlockTimer timer_highlight_word{"ClearIndicators"})
        SetIndicatorCurrent(INDICATOR_CONTEXT_WORD_HIGHLIGHT);
        IndicatorClearRange(0, GetLength());
    }

    // hide completion box
    DoCancelCalltip();
    GetFunctionTip()->Deactivate();

    if (!event.ControlDown() && !event.AltDown()) {
        const int margin = GetMarginAt(event.GetPosition());
        const int line = margin == wxNOT_FOUND ? wxNOT_FOUND : GetLineAtY(event.GetY());
        const int markers = line == wxNOT_FOUND ? 0 : MarkerGet(line);
        if (IsBreakpointsMargin(margin) && !IsMarginButton(margin, markers) && (markers & mmt_all_breakpoints) &&
            !(markers & mmt_compiler)) {
            // A click removes the breakpoint, a drag moves it: we know it only later
            m_pressedBreakpointLine = line;
            m_pressedBreakpointPt = event.GetPosition();
            m_cursorBeforeDrag = GetCursor();
            m_draggingBreakpoint = false;
            ShowHoverBreakpoint(wxNOT_FOUND);
            SetActive();
            if (!HasCapture()) {
                CaptureMouse();
            }
            return;
        }
        if (margin != CHANGES_MARGIN_ID && IsNearChangesStrip(event.GetPosition(), line)) {
            // Slightly beside the strip
            clEditorEvent event_clicked{wxEVT_EDITOR_CHANGES_MARGIN_CLICKED};
            event_clicked.SetFileName(GetRemotePathOrLocal());
            event_clicked.SetLineNumber(line);
            EventNotifier::Get()->QueueEvent(event_clicked.Clone());
            m_ignoreLeftUp = true;
            return;
        }
    }

    if (ManagerST::Get()->GetDebuggerTip()->IsShown()) {
        ManagerST::Get()->GetDebuggerTip()->HideDialog();
    }

    // Go to the definition now, on the button down. The button down and button up events are not passed to Scintilla,
    // so it does not add a caret (Ctrl+Click) or start a selection. Waiting for the button up is not reliable: the link
    // can be cleared in between (for example, by a "leave window" event when Scintilla captures the mouse)
    int mod = GetCodeNavModifier();
    bool handled = false;
    m_ignoreLeftUp = false;
    int click_pos = PositionFromPointClose(event.GetX(), event.GetY());
    if (event.GetModifiers() == mod && mod != wxMOD_NONE) {
        // Look for the link now: the user can press the key and click without moving the mouse in between
        int link_start = wxNOT_FOUND;
        int link_end = wxNOT_FOUND;
        const int link_pos = FindLinkAt(event.GetPosition(), link_start, link_end);

        // Clear the link
        m_hyperLinkIndicatroStart = wxNOT_FOUND;
        m_hyperLinkIndicatroEnd = wxNOT_FOUND;
        SetIndicatorCurrent(INDICATOR_HYPERLINK);
        IndicatorClearRange(0, GetLength());

        if (link_pos != wxNOT_FOUND) {
            // A single caret at the clicked position: the request uses the caret position
            SetSelection(link_pos, link_pos);
            handled = true;
        } else if (mod == wxMOD_CONTROL) {
            // Nothing to go to: this is a normal click. With Ctrl, Scintilla would add a second caret
            event.SetControlDown(false);
        }

    } else if (mod == wxMOD_CONTROL && event.GetModifiers() == wxMOD_ALT && click_pos != wxSTC_INVALID_POSITION) {
        // Ctrl+Click goes to the definition, so Alt+Click adds a caret (as Ctrl+Click does in Scintilla)
        AddSelection(click_pos, click_pos);
        handled = true;
    }

    {
        __PERF_IF_ENABLED(BlockTimer timer2{"SetActive"})
        SetActive();
    }

    {
        __PERF_IF_ENABLED(BlockTimer timer3{"TipDestroy + StatusBar"})
        // Destroy any floating tooltips out there
        clCommandEvent destroyEvent(wxEVT_TOOLTIP_DESTROY);
        EventNotifier::Get()->AddPendingEvent(destroyEvent);

        // Clear any messages from the status bar
        clGetManager()->GetStatusBar()->SetMessage(wxEmptyString);
    }

    if (handled) {
        m_ignoreLeftUp = true;
        // Go to the definition (if the caret was not added by Alt+Click)
        if (event.GetModifiers() == mod) {
            LSP::Manager::GetInstance().FindSymbol(this);
        }
        return;
    }
    event.Skip();
}

void clEditor::OnPopupMenuUpdateUI(wxUpdateUIEvent& event)
{
    // pass it to the context
    m_context->ProcessEvent(event);
}

BrowseRecord clEditor::CreateBrowseRecord()
{
    // Remember this position before skipping to the next one
    BrowseRecord record;
    record.lineno = LineFromPosition(GetCurrentPos()); // scintilla counts from zero, while tagentry from 1
    record.filename = GetRemotePathOrLocal();
    record.project = GetProject();
    record.firstLineInView = GetFirstVisibleLine();
    record.column = GetColumn(GetCurrentPosition());
    if (IsRemoteFile()) {
        record.ssh_account = GetRemoteData()->GetAccountName();
    }
    return record;
}

void clEditor::DoBreakptContextMenu(wxPoint pt)
{
    // turn the popupIsOn value to avoid annoying
    // calltips from firing while our menu is popped
    m_popupIsOn = true;

    wxMenu menu;

    // First, add/del bookmark
    menu.Append(XRCID("toggle_bookmark"),
                LineIsMarked(mmt_standard_bookmarks) ? wxString(_("Remove Bookmark")) : wxString(_("Add Bookmark")));
    menu.Append(XRCID("removeall_bookmarks"), _("Remove All Bookmarks"));

    BookmarkManager::Get().CreateBookmarksSubmenu(&menu);
    menu.AppendSeparator();

    menu.Append(XRCID("copy_breakpoint_format"), _("Copy lldb/gdb 'set breakpoint' command to clipboard"));
    menu.AppendSeparator();

    menu.Append(XRCID("add_breakpoint"), wxString(_("Add Breakpoint")));
    menu.Append(XRCID("insert_temp_breakpoint"), wxString(_("Add a Temporary Breakpoint")));
    menu.Append(XRCID("insert_disabled_breakpoint"), wxString(_("Add a Disabled Breakpoint")));
    menu.Append(XRCID("insert_cond_breakpoint"), wxString(_("Add a Conditional Breakpoint..")));
    menu.Append(XRCID("insert_logpoint"), _("Add or Edit Logpoint..."));
    menu.Append(XRCID("set_breakpoint_hit_count"), _("Stop on Hit Count..."));

    clDebuggerBreakpoint bp;
    if (!BreakptMgr::GetPluginBreakpoint(GetRemotePathOrLocal(), GetCurrentLine() + 1, bp)) {
        bp = ManagerST::Get()->GetBreakpointsMgr()->GetBreakpoint(
            FileUtils::RealPath(GetFileName().GetFullPath()), GetCurrentLine() + 1);
    }

    // What we show depends on whether there's already a bp here (or several)
    if (!bp.IsNull()) {

        // Disable all the "Add*" entries
        menu.Enable(XRCID("add_breakpoint"), false);
        menu.Enable(XRCID("insert_temp_breakpoint"), false);
        menu.Enable(XRCID("insert_disabled_breakpoint"), false);
        menu.Enable(XRCID("insert_cond_breakpoint"), false);
        menu.AppendSeparator();

        menu.Append(XRCID("delete_breakpoint"), wxString(_("Remove Breakpoint")));
        menu.Append(XRCID("ignore_breakpoint"), wxString(_("Ignore Breakpoint")));
        // On MSWin it often crashes the debugger to try to load-then-disable a bp
        // so don't show the menu item unless the debugger is running *** Hmm, that was written
        // about 4 years ago. Let's try it again...
        menu.Append(XRCID("toggle_breakpoint_enabled_status"),
                    bp.is_enabled ? wxString(_("Disable Breakpoint")) : wxString(_("Enable Breakpoint")));
        menu.Append(XRCID("edit_breakpoint"), wxString(_("Edit Breakpoint")));
    }

    if (ManagerST::Get()->DbgCanInteract()) {
        menu.AppendSeparator();
        menu.Append(XRCID("dbg_run_to_cursor"), _("Run to here"));
    }

    clContextMenuEvent event(wxEVT_CONTEXT_MENU_EDITOR_MARGIN);
    event.SetMenu(&menu);
    if (EventNotifier::Get()->ProcessEvent(event))
        return;

    menu.Bind(
        wxEVT_MENU,
        [this, pt](wxCommandEvent& evt) {
            wxUnusedVar(evt);
            // build a command that can be used by gdb / lldb cli
            int line = LineFromPosition(PositionFromPoint(pt)) + 1;
            wxString set_breakpoint_cmd;
            set_breakpoint_cmd << "b " << GetRemotePathOrLocal() << ":" << line;
            ::CopyToClipboard(set_breakpoint_cmd);
            clGetManager()->SetStatusMessage(_("Breakpoint command copied to clipboard!"), 3);
        },
        XRCID("copy_breakpoint_format"));

    PopupMenu(&menu);
    m_popupIsOn = false;
}

void clEditor::AddOtherBreakpointType(wxCommandEvent& event)
{
    bool is_temp = (event.GetId() == XRCID("insert_temp_breakpoint"));
    bool is_disabled = (event.GetId() == XRCID("insert_disabled_breakpoint"));

    wxString conditions;
    if (event.GetId() == XRCID("insert_cond_breakpoint")) {
        conditions = wxGetTextFromUser(_("Enter the condition statement"), _("Create Conditional Breakpoint"));
        if (conditions.IsEmpty()) {
            return;
        }
    }

    AddBreakpoint(-1, conditions, is_temp, is_disabled);
}

void clEditor::OnIgnoreBreakpoint()
{
    if (ManagerST::Get()->GetBreakpointsMgr()->IgnoreByLineno(
            FileUtils::RealPath(GetFileName().GetFullPath()), GetCurrentLine() + 1)) {
        clMainFrame::Get()->GetDebuggerPane()->GetBreakpointView()->Initialize();
    }
}

void clEditor::OnEditBreakpoint()
{
    ManagerST::Get()->GetBreakpointsMgr()->EditBreakpointByLineno(
        FileUtils::RealPath(GetFileName().GetFullPath()), GetCurrentLine() + 1);
    clMainFrame::Get()->GetDebuggerPane()->GetBreakpointView()->Initialize();
}

void clEditor::AddBreakpoint(int lineno /*= -1*/,
                             const wxString& conditions /*=wxT("")*/,
                             const bool is_temp /*=false*/,
                             const bool is_disabled /*=false*/)
{
    if (lineno == -1) {
        lineno = GetCurrentLine() + 1;
    }

    wxString file_path = GetRemotePathOrLocal();
    ManagerST::Get()->GetBreakpointsMgr()->SetExpectingControl(true);
    if (!ManagerST::Get()->GetBreakpointsMgr()->AddBreakpointByLineno(
            file_path, lineno, conditions, is_temp, is_disabled)) {
        clMessageBox(_("Failed to insert breakpoint"));

    } else {

        clMainFrame::Get()->GetDebuggerPane()->GetBreakpointView()->Initialize();
        wxString message(_("Breakpoint successfully added")), prefix;
        if (is_temp) {
            prefix = _("Temporary ");
        } else if (is_disabled) {
            prefix = _("Disabled ");
        } else if (!conditions.IsEmpty()) {
            prefix = _("Conditional ");
        }
        m_mgr->GetStatusBar()->SetMessage(prefix + message);
    }
}

void clEditor::DelBreakpoint(int lineno /*= -1*/)
{
    if (lineno == -1) {
        lineno = GetCurrentLine() + 1;
    }
    wxString message;
    // enable the 'expectingControl' to 'true'
    // this is used by Manager class to detect whether the control
    // was triggered by user action
    ManagerST::Get()->GetBreakpointsMgr()->SetExpectingControl(true);

    wxString file_path = GetRemotePathOrLocal();
    int result = false;
    clDebuggerBreakpoint plugin_bp;
    if (BreakptMgr::GetPluginBreakpoint(file_path, lineno, plugin_bp)) {
        result = !plugin_bp.IsNull() && BreakptMgr::SetPluginBreakpoint(file_path, lineno, {});
    } else {
        result = ManagerST::Get()->GetBreakpointsMgr()->DelBreakpointByLineno(file_path, lineno);
    }
    switch (result) {
    case true:
        clMainFrame::Get()->GetDebuggerPane()->GetBreakpointView()->Initialize();
        m_mgr->GetStatusBar()->SetMessage(_("Breakpoint successfully deleted"));
        return;
    case wxID_CANCEL:
        return;
    case false:
        message = _("No breakpoint found on this line");
        break;
    default:
        message = _("Breakpoint deletion failed");
    }

    clMessageBox(message, _("Breakpoint not deleted"), wxICON_ERROR | wxOK);
}

void clEditor::ToggleBreakpoint(int lineno)
{
    // Coming from OnMarginClick() means that lineno comes from the mouse position, not necessarily
    // the current line
    if (lineno == -1) {
        lineno = GetCurrentLine() + 1;
    }

    wxString file_path = GetRemotePathOrLocal();

    // Does any of the plugins want to handle this?
    clDebugEvent dbgEvent(wxEVT_DBG_UI_TOGGLE_BREAKPOINT);
    dbgEvent.SetInt(lineno);
    dbgEvent.SetLineNumber(lineno);
    dbgEvent.SetFileName(file_path);
    if (clWorkspaceManager::Get().IsWorkspaceOpened()) {
        dbgEvent.SetDebuggerName(clWorkspaceManager::Get().GetWorkspace()->GetDebuggerName());

    } else {
        // use the global debugger selected in the quick debug view
        QuickDebugInfo info;
        EditorConfigST::Get()->ReadObject(wxT("QuickDebugDlg"), &info);

        wxArrayString debuggers = DebuggerMgr::Get().GetAvailableDebuggers();
        if (debuggers.empty() || info.GetSelectedDbg() < 0 || info.GetSelectedDbg() >= (int)debuggers.size()) {
            dbgEvent.SetDebuggerName(wxEmptyString);
        } else {
            dbgEvent.SetDebuggerName(debuggers[info.GetSelectedDbg()]);
        }
    }

    if (EventNotifier::Get()->ProcessEvent(dbgEvent)) {
        return;
    }

    const clDebuggerBreakpoint& bp = ManagerST::Get()->GetBreakpointsMgr()->GetBreakpoint(file_path, lineno);
    if (bp.IsNull()) {
        // This will (always?) be from a margin mouse-click, so assume it's a standard breakpt
        // that's wanted
        AddBreakpoint(lineno);
    } else {
        DelBreakpoint(lineno);
    }
}

void clEditor::ShowProblemTip(const std::vector<ProblemCard>& cards, int fix_line)
{
    DoCancelCalltip();
    m_problemTipLine = fix_line;
    m_calltip = new ProblemTipWindow(this, cards, fix_line != wxNOT_FOUND);
    wxPoint pt = ::wxGetMousePosition();
    DoAdjustCalltipPos(pt);
    m_calltip->CallAfter(&CCBoxTipWindow::PositionAt, pt, this);
}

void clEditor::OnProblemTipFix(clCommandEvent& event)
{
    wxUnusedVar(event);
    DoCancelCalltip();
    clEditorEvent event_clicked{wxEVT_EDITOR_LIGHT_BULB_CLICKED};
    event_clicked.SetFileName(GetRemotePathOrLocal());
    event_clicked.SetLineNumber(m_problemTipLine);
    EventNotifier::Get()->QueueEvent(event_clicked.Clone());
}

void clEditor::OnProblemTipGoTo(clCommandEvent& event)
{
    DoCancelCalltip();
    const LSP::Position position{event.GetLineNumber(), event.GetInt()};
    const LSP::Range range{position, position};
    clGetManager()->OpenFileAndAsyncExecute(event.GetFileName(), [range](IEditor* editor) {
        editor->GetCtrl()->ClearSelections();
        editor->SelectRangeAfter(range);
        editor->SetActive();
    });
}

void clEditor::SetWarningMarker(int lineno, CompilerMessage&& msg)
{
    if (lineno < 0) {
        return;
    }

    // Keep the text message
    if (m_compilerMessagesMap.count(lineno)) {
        m_compilerMessagesMap.erase(lineno);
    }

    wxString display_message = msg.message;
    m_compilerMessagesMap.insert({lineno, std::move(msg)});

    if (m_buildOptions.GetErrorWarningStyle() == BuildTabSettingsData::MARKER_BOOKMARKS) {
        MarkerAdd(lineno, smt_warning);
        NotifyMarkerChanged(lineno);
    }

    if (m_buildOptions.GetErrorWarningStyle() == BuildTabSettingsData::MARKER_ANNOTATE) {
        // define the warning marker
        AnnotationSetText(lineno, display_message);
        AnnotationSetStyle(lineno, ANNOTATION_STYLE_WARNING);
    }
}

void clEditor::SetErrorMarker(int lineno, CompilerMessage&& msg)
{
    if (lineno < 0) {
        return;
    }

    // Keep the text message
    if (m_compilerMessagesMap.count(lineno)) {
        m_compilerMessagesMap.erase(lineno);
    }

    wxString display_message = msg.message;
    m_compilerMessagesMap.insert({lineno, std::move(msg)});

    if (m_buildOptions.GetErrorWarningStyle() == BuildTabSettingsData::MARKER_BOOKMARKS) {
        MarkerAdd(lineno, smt_error);
        NotifyMarkerChanged(lineno);
    }

    if (m_buildOptions.GetErrorWarningStyle() == BuildTabSettingsData::MARKER_ANNOTATE) {
        AnnotationSetText(lineno, display_message);
        AnnotationSetStyle(lineno, ANNOTATION_STYLE_ERROR);
    }
}

void clEditor::DelAllCompilerMarkers()
{
    MarkerDeleteAll(smt_warning);
    MarkerDeleteAll(smt_error);
    AnnotationClearAll();
    m_compilerMessagesMap.clear();

    // Notify about marker changes
    NotifyMarkerChanged();
}

// Maybe one day we'll display multiple bps differently
void clEditor::SetBreakpointMarker(int lineno,
                                   BreakpointType bptype,
                                   bool is_disabled,
                                   const std::vector<clDebuggerBreakpoint>& bps)
{
    BPtoMarker bpm = GetMarkerForBreakpt(bptype);
    sci_marker_types markertype = is_disabled ? bpm.marker_disabled : bpm.marker;
    int markerHandle = MarkerAdd(lineno - 1, markertype);
    NotifyMarkerChanged(lineno - 1);
    // keep the breakpoint info vector for this marker
    m_breakpointsInfo.insert(std::make_pair(markerHandle, bps));
}

void clEditor::DelAllBreakpointMarkers()
{
    // remove the stored information
    m_breakpointsInfo.clear();

    for (int bp_type = BP_FIRST_ITEM; bp_type <= BP_LAST_MARKED_ITEM; ++bp_type) {
        BPtoMarker bpm = GetMarkerForBreakpt((BreakpointType)bp_type);
        MarkerDeleteAll(bpm.marker);
        MarkerDeleteAll(bpm.marker_disabled);
    }
    // A logpoint is not in the range above
    MarkerDeleteAll(smt_logpoint);
    MarkerDeleteAll(smt_logpoint_disabled);
    // Notify about marker changes
    NotifyMarkerChanged();
}

void clEditor::HighlightLine(int lineno)
{
    if (GetLineCount() <= 0) {
        return;
    }

    if (GetLineCount() < lineno - 1) {
        lineno = GetLineCount() - 1;
    }
    // Only one line is the current one, also after two fast steps
    MarkerDeleteAll(smt_indicator);
    MarkerAdd(lineno, smt_indicator);
    NotifyMarkerChanged(lineno);
}

void clEditor::UnHighlightAll()
{
    MarkerDeleteAll(smt_indicator); // Notify about marker changes
    NotifyMarkerChanged();
}

void clEditor::AddDebuggerContextMenu(wxMenu* menu)
{
    if (!ManagerST::Get()->DbgCanInteract()) {
        return;
    }

    wxString word = GetSelectedText();
    if (word.IsEmpty()) {
        word = GetWordAtCaret();
        if (word.IsEmpty()) {
            return;
        }
    }

    if (word.Contains("\n")) {
        // Don't create massive context menu
        return;
    }

    // Truncate the word
    if (word.length() > 20) {
        word = word.Mid(0, 20);
        word << "...";
    }

    m_customCmds.clear();
    wxString menuItemText;

    wxMenuItem* item;
    item = new wxMenuItem(menu, wxID_SEPARATOR);
    menu->Prepend(item);
    m_dynItems.push_back(item);

    //---------------------------------------------
    // Add custom commands
    //---------------------------------------------
    menu->Prepend(XRCID("debugger_watches"), _("More Watches"), DoCreateDebuggerWatchMenu(word));

    menuItemText.Clear();
    menuItemText << _("Add Watch") << wxT(" '") << word << wxT("'");
    item = new wxMenuItem(menu, wxNewId(), menuItemText);
    menu->Prepend(item);
    menu->Connect(
        item->GetId(), wxEVT_COMMAND_MENU_SELECTED, wxCommandEventHandler(clEditor::OnDbgAddWatch), nullptr, this);
    m_dynItems.push_back(item);

    menuItemText.Clear();
    menu->Prepend(XRCID("dbg_run_to_cursor"), _("Run to Caret Line"), _("Run to Caret Line"));
    menu->Prepend(XRCID("dbg_jump_cursor"), _("Jump to Caret Line"), _("Jump to Caret Line"));
    m_dynItems.push_back(item);
}

void clEditor::OnDbgAddWatch(wxCommandEvent& event)
{
    wxUnusedVar(event);

    wxString word = GetSelectedText();
    if (word.IsEmpty()) {
        word = GetWordAtCaret();
        if (word.IsEmpty()) {
            return;
        }
    }
    clMainFrame::Get()->GetDebuggerPane()->GetWatchesTable()->AddExpression(word);
    clMainFrame::Get()->GetDebuggerPane()->SelectTab(wxGetTranslation(DebuggerPane::WATCHES));
    clMainFrame::Get()->GetDebuggerPane()->GetWatchesTable()->RefreshValues();
}

void clEditor::OnDbgCustomWatch(wxCommandEvent& event)
{
    wxUnusedVar(event);
    wxString word = GetSelectedText();
    if (word.IsEmpty()) {
        word = GetWordAtCaret();
        if (word.IsEmpty()) {
            return;
        }
    }

    // find the custom command to run
    std::map<int, wxString>::iterator iter = m_customCmds.find(event.GetId());
    if (iter != m_customCmds.end()) {

        // Replace $(Variable) with the actual string
        wxString command = iter->second;
        command = StringUtils::ReplaceVariable(command, wxT("variable"), word, true);

        clMainFrame::Get()->GetDebuggerPane()->GetWatchesTable()->AddExpression(command);
        clMainFrame::Get()->GetDebuggerPane()->SelectTab(wxGetTranslation(DebuggerPane::WATCHES));
        clMainFrame::Get()->GetDebuggerPane()->GetWatchesTable()->RefreshValues();
    }
}

void clEditor::UpdateColours() { Colourise(0, wxSTC_INVALID_POSITION); }

int clEditor::SafeGetChar(int pos)
{
    if (pos < 0 || pos >= GetLength()) {
        return 0;
    }
    return GetCharAt(pos);
}

void clEditor::OnDragStart(wxStyledTextEvent& e)
{
    m_isDragging = true; // Otherwise it sometimes obscures the desired drop zone!
    e.Skip();
}

void clEditor::OnDragEnd(wxStyledTextEvent& e)
{
    // For future reference, this will only be called when D'n'D ends successfully with a drop.
    // Unfortunately scintilla doesn't seem to provide any notification when ESC is pressed, or the
    // drop-zone is invalid
    m_isDragging = false; // Turn on calltips again

    e.Skip();
}

int clEditor::GetCurrLineHeight()
{
    int point = GetCurrentPos();
    wxPoint pt = PointFromPosition(point);

    // calculate the line height
    int curline = LineFromPosition(point);
    int ll;
    int hh(0);
    if (curline > 0) {
        ll = curline - 1;
        int pp = PositionFromLine(ll);
        wxPoint p = PointFromPosition(pp);
        hh = pt.y - p.y;
    } else {
        ll = curline + 1;
        int pp = PositionFromLine(ll);
        wxPoint p = PointFromPosition(pp);
        hh = p.y - pt.y;
    }

    if (hh == 0) {
        hh = 12; // default height on most OSs
    }

    return hh;
}

std::vector<std::pair<int, int>> clEditor::GetVisibleTextRanges()
{
    // GetFirstVisibleLine() counts rows on the screen: a wrapped line takes several of them and a folded line none.
    // DocLineFromVisible() turns a row into a line of the document
    const int firstRow = GetFirstVisibleLine();
    const int firstLine = DocLineFromVisible(firstRow);
    const int lastLine = std::min(DocLineFromVisible(firstRow + LinesOnScreen()), GetLineCount() - 1);

    std::vector<std::pair<int, int>> ranges;
    for (int line = firstLine; line <= lastLine; ++line) {
        if (!GetLineVisible(line)) {
            continue; // Folded
        }
        const int start = PositionFromLine(line);
        const int end = start + LineLength(line);
        if (!ranges.empty() && ranges.back().second == start) {
            ranges.back().second = end;
        } else {
            ranges.push_back({start, end});
        }
    }
    return ranges;
}

void clEditor::DoHighlightWord()
{
    // Read the primary selected text
    int mainSelectionStart = GetSelectionNStart(GetMainSelection());
    int mainSelectionEnd = GetSelectionNEnd(GetMainSelection());
    wxString word = GetTextRange(mainSelectionStart, mainSelectionEnd);

    wxString selectedTextTrimmed = word;
    selectedTextTrimmed.Trim().Trim(false);
    if (selectedTextTrimmed.IsEmpty()) {
        return;
    }

    // Search only the visible areas, with the control's own search: its positions are in the same units as the
    // indicators (bytes, not characters), so a multi-byte character before a match does not move the highlight.
    StringHighlightOutput output;
    const int savedTargetStart = GetTargetStart();
    const int savedTargetEnd = GetTargetEnd();
    const int savedSearchFlags = GetSearchFlags();
    SetSearchFlags(wxSTC_FIND_MATCHCASE | wxSTC_FIND_WHOLEWORD);
    auto search_range = [this, &word, &output](int start, int end) {
        while (start < end) {
            SetTargetRange(start, end);
            if (SearchInTarget(word) == wxNOT_FOUND) {
                break;
            }
            const int matchStart = GetTargetStart();
            const int matchEnd = GetTargetEnd();
            output.matches.push_back({matchStart, matchEnd - matchStart});
            start = std::max(matchEnd, matchStart + 1);
        }
    };
    const auto ranges = GetVisibleTextRanges();
    for (const auto& [rangeStart, rangeEnd] : ranges) {
        search_range(rangeStart, rangeEnd);
    }

    SetSearchFlags(savedSearchFlags);
    SetTargetRange(savedTargetStart, savedTargetEnd);

    // Keep what was searched
    m_highlightedWordInfo.Clear();
    m_highlightedWordInfo.SetRanges(ranges);
    m_highlightedWordInfo.SetWord(word);
    HighlightWord(output);
}

void clEditor::HighlightWord(bool highlight)
{
    __PERF_IF_ENABLED(BlockTimer timer{"HighlightWord"})
    if (highlight) {
        __PERF_IF_ENABLED(BlockTimer timer_enable{"Enable"})
        DoHighlightWord();

    } else if (m_highlightedWordInfo.IsHasMarkers()) {
        __PERF_IF_ENABLED(BlockTimer timer_clear{"Clearing"})
        SetIndicatorCurrent(INDICATOR_WORD_HIGHLIGHT);
        IndicatorClearRange(0, GetLength());
        m_highlightedWordInfo.Clear();
    }
}

void clEditor::UpdateLanguageServers()
{
    // The timer fires every 100ms
    constexpr int kTicksBeforeSend = 5;

    if (m_pendingChanges.modification_count != m_modificationCount) {
        m_pendingChanges = {m_modificationCount, 0, false};
    } else if (!m_pendingChanges.sent && ++m_pendingChanges.ticks >= kTicksBeforeSend) {
        m_pendingChanges.sent = true;
        LSP::Manager::GetInstance().SendChanges(this);
    }
}

void clEditor::UpdateSymbolHighlight()
{
    // The timer fires every 100ms
    constexpr int kTicksBeforeRequest = 1;

    auto clear = [this]() {
        if (m_symbolHighlight.requested) {
            LSP::Manager::GetInstance().ClearSymbolHighlight(this);
            m_symbolHighlight.requested = false;
        }
    };

    if (HasSelection()) {
        clear();
        m_symbolHighlight.caret = wxNOT_FOUND;
        return;
    }

    const int caret = GetCurrentPos();
    if (caret != m_symbolHighlight.caret || m_modificationCount != m_symbolHighlight.modification_count) {
        // Keep the highlight when the caret moves inside it, or to another use of the same symbol
        const bool is_highlighted = IndicatorValueAt(INDICATOR_SYMBOL_HIGHLIGHT, caret) ||
                                    IndicatorValueAt(INDICATOR_SYMBOL_WRITE_HIGHLIGHT, caret);
        if (!is_highlighted || m_modificationCount != m_symbolHighlight.modification_count) {
            clear();
        }
        m_symbolHighlight.caret = caret;
        m_symbolHighlight.modification_count = m_modificationCount;
        m_symbolHighlight.ticks = 0;
        return;
    }

    if (m_symbolHighlight.ticks >= kTicksBeforeRequest || IsCompletionBoxShown()) {
        // Done, or wait until the list is closed
        return;
    }
    ++m_symbolHighlight.ticks;
    if (m_symbolHighlight.ticks == kTicksBeforeRequest && !GetWordAtCaret().empty() &&
        EditorConfigST::Get()->GetInteger("highlight_word", 1) == 1) {
        m_symbolHighlight.requested = true;
        LSP::Manager::GetInstance().HighlightSymbolAtCaret(this);
    }
}

void clEditor::UpdateInlayHints()
{
    // The timer fires every 100ms
    constexpr int kTicksBeforeRequest = 5;
    if (m_modificationCount != m_inlayHints.modification_count) {
        m_inlayHints = {.modification_count = m_modificationCount};
    } else if (m_inlayHints.ticks < kTicksBeforeRequest && ++m_inlayHints.ticks == kTicksBeforeRequest) {
        LSP::Manager::GetInstance().RequestInlayHints(this);
    }
}

void clEditor::OnLeftDClick(wxStyledTextEvent& event)
{
    long highlight_word = EditorConfigST::Get()->GetInteger(wxT("highlight_word"), 0);
    if (GetSelectedText().IsEmpty() == false && highlight_word) {
        DoHighlightWord();
    }
    event.Skip();
}

bool clEditor::IsCompletionBoxShown() { return wxCodeCompletionBoxManager::Get().IsShown(); }

int clEditor::GetCurrentLine()
{
    // return the current line number
    int pos = GetCurrentPos();
    return LineFromPosition(pos);
}

void clEditor::DoSetCaretAt(wxStyledTextCtrl* ctrl, long pos)
{
    ctrl->SetCurrentPos(pos);
    ctrl->SetSelectionStart(pos);
    ctrl->SetSelectionEnd(pos);
    int line = ctrl->LineFromPosition(pos);
    if (line >= 0) {
        // This is needed to unfold the line if it were folded
        // The various other 'EnsureVisible' things don't do this
        ctrl->EnsureVisible(line);
    }
}

int clEditor::GetEOLByContent()
{
    if (GetLength() == 0) {
        return wxNOT_FOUND;
    }

    // locate the first EOL
    wxString txt = GetText();
    size_t pos1 = static_cast<size_t>(txt.Find(wxT("\n")));
    size_t pos2 = static_cast<size_t>(txt.Find(wxT("\r\n")));
    size_t pos3 = static_cast<size_t>(txt.Find(wxT("\r")));

    size_t max_size_t = static_cast<size_t>(-1);
    // the buffer is not empty but it does not contain any EOL as well
    if (pos1 == max_size_t && pos2 == max_size_t && pos3 == max_size_t) {
        return wxNOT_FOUND;
    }

    size_t first_eol_pos(0);
    pos2 < pos1 ? first_eol_pos = pos2 : first_eol_pos = pos1;
    if (pos3 < first_eol_pos) {
        first_eol_pos = pos3;
    }

    // get the EOL at first_eol_pos
    wxChar ch = SafeGetChar(first_eol_pos);
    if (ch == wxT('\n')) {
        return wxSTC_EOL_LF;
    }

    if (ch == wxT('\r')) {
        wxChar secondCh = SafeGetChar(first_eol_pos + 1);
        if (secondCh == wxT('\n')) {
            return wxSTC_EOL_CRLF;
        } else {
            return wxSTC_EOL_CR;
        }
    }
    return wxNOT_FOUND;
}

int clEditor::GetEOLByOS()
{
    OptionsConfigPtr options = GetOptions();
    if (options->GetEolMode() == wxT("Unix (LF)")) {
        return wxSTC_EOL_LF;
    } else if (options->GetEolMode() == wxT("Mac (CR)")) {
        return wxSTC_EOL_CR;
    } else if (options->GetEolMode() == wxT("Windows (CRLF)")) {
        return wxSTC_EOL_CRLF;
    } else {
// set the EOL by the hosting OS
#if defined(__WXMAC__)
        return wxSTC_EOL_LF;
#elif defined(__WXGTK__)
        return wxSTC_EOL_LF;
#else
        return wxSTC_EOL_CRLF;
#endif
    }
}

void clEditor::ShowFunctionTipFromCurrentPos()
{
    if (TagsManagerST::Get()->GetCtagsOptions().GetFlags() & CC_DISP_FUNC_CALLTIP) {
        LSP::Manager::GetInstance().FunctionCalltip(this);
    }
}

wxString clEditor::GetSelection() { return wxStyledTextCtrl::GetSelectedText(); }

int clEditor::GetSelectionStart() { return wxStyledTextCtrl::GetSelectionStart(); }

int clEditor::GetSelectionEnd() { return wxStyledTextCtrl::GetSelectionEnd(); }

void clEditor::ReplaceSelection(const wxString& text) { wxStyledTextCtrl::ReplaceSelection(text); }

void clEditor::ClearUserIndicators()
{
    SetIndicatorCurrent(INDICATOR_USER);
    IndicatorClearRange(0, GetLength());
}

int clEditor::GetUserIndicatorEnd(int pos) { return wxStyledTextCtrl::IndicatorEnd(INDICATOR_USER, pos); }

int clEditor::GetUserIndicatorStart(int pos) { return wxStyledTextCtrl::IndicatorStart(INDICATOR_USER, pos); }

void clEditor::SelectText(int startPos, int len)
{
    SetSelectionStart(startPos);
    SetSelectionEnd(startPos + len);
}

void clEditor::SetUserIndicator(int startPos, int len)
{
    SetIndicatorCurrent(INDICATOR_USER);
    IndicatorFillRange(startPos, len);
}

void clEditor::SetUserIndicatorStyleAndColour(int style, const wxColour& colour)
{
    IndicatorSetForeground(INDICATOR_USER, colour);
    IndicatorSetStyle(INDICATOR_USER, style);
    IndicatorSetUnder(INDICATOR_USER, false);
    IndicatorSetAlpha(INDICATOR_USER, wxSTC_ALPHA_NOALPHA);
}

int clEditor::GetLexerId() { return GetLexer(); }

int clEditor::GetStyleAtPos(int pos) { return GetStyleAt(pos); }

int clEditor::WordStartPos(int pos, bool onlyWordCharacters)
{
    return wxStyledTextCtrl::WordStartPosition(pos, onlyWordCharacters);
}

int clEditor::WordEndPos(int pos, bool onlyWordCharacters)
{
    return wxStyledTextCtrl::WordEndPosition(pos, onlyWordCharacters);
}

void clEditor::DoMarkHyperlink(wxMouseEvent& event, bool isMiddle)
{
    if (event.m_controlDown || isMiddle) {
        SetIndicatorCurrent(INDICATOR_HYPERLINK);
        wxColour bgCol = StyleGetBackground(0);
        if (DrawingUtils::IsDark(bgCol)) {
            IndicatorSetForeground(INDICATOR_HYPERLINK, *wxWHITE);
        } else {
            IndicatorSetForeground(INDICATOR_HYPERLINK, *wxBLUE);
        }

        if (FindLinkAt(event.GetPosition(), m_hyperLinkIndicatroStart, m_hyperLinkIndicatroEnd) != wxNOT_FOUND) {
            IndicatorFillRange(m_hyperLinkIndicatroStart, m_hyperLinkIndicatroEnd - m_hyperLinkIndicatroStart);
            SetSTCCursor(8);
        } else if (GetSTCCursor() != wxSTC_CURSORNORMAL) {
            SetSTCCursor(wxSTC_CURSORNORMAL);
        }
    }
}

void clEditor::TrimText(size_t flags)
{
    bool trim = flags & TRIM_ENABLED;
    bool appendLf = flags & TRIM_APPEND_LF;
    bool dontTrimCaretLine = flags & TRIM_IGNORE_CARET_LINE;
    bool trimOnlyModifiedLInes = flags & TRIM_MODIFIED_LINES;

    if (!trim && !appendLf) {
        return;
    }

    // wrap the entire operation in a single undo action
    BeginUndoAction();

    if (trim) {
        int maxLines = GetLineCount();
        int currLine = GetCurrentLine();
        for (int line = 0; line < maxLines; line++) {

            // only trim lines modified by the user in this session
            bool is_modified_line = ((size_t)line < m_modifiedLines.size()) && (m_modifiedLines[line] == LINE_MODIFIED);
            if (trimOnlyModifiedLInes && !is_modified_line) {
                continue;
            }

            // We can trim in the following cases:
            // 1) line is NOT the caret line OR
            // 2) line is the caret line, however dontTrimCaretLine is FALSE
            bool canTrim = ((line != currLine) || (line == currLine && !dontTrimCaretLine));
            if (!canTrim) {
                continue;
            }

            int lineStart = PositionFromLine(line);
            int lineEnd = GetLineEndPosition(line);
            int i = lineEnd - 1;
            wxChar ch = (wxChar)(GetCharAt(i));
            while ((i >= lineStart) && ((ch == _T(' ')) || (ch == _T('\t')))) {
                i--;
                ch = (wxChar)(GetCharAt(i));
            }
            if (i < (lineEnd - 1)) {
                SetTargetStart(i + 1);
                SetTargetEnd(lineEnd);
                ReplaceTarget(_T(""));
            }
        }
    }

    if (appendLf) {
        // The following code was adapted from the SciTE sourcecode
        int maxLines = GetLineCount();
        int enddoc = PositionFromLine(maxLines);
        if (maxLines <= 1 || enddoc > PositionFromLine(maxLines - 1))
            InsertText(enddoc, GetEolString());
    }

    EndUndoAction();
}

void clEditor::TrimText(bool trim, bool appendLf)
{
    size_t flags = 0;
    if (trim) {
        flags |= TRIM_ENABLED;
    }
    if (appendLf) {
        flags |= TRIM_APPEND_LF;
    }
    if (GetOptions()->GetTrimOnlyModifiedLines()) {
        flags |= TRIM_MODIFIED_LINES;
    }
    if (GetOptions()->GetDontTrimCaretLine()) {
        flags |= TRIM_IGNORE_CARET_LINE;
    }
    TrimText(flags);
}

wxString clEditor::GetEolString()
{
    wxString eol;
    switch (this->GetEOLMode()) {
    case wxSTC_EOL_CR:
        eol = wxT("\r");
        break;
    case wxSTC_EOL_CRLF:
        eol = wxT("\r\n");
        break;
    case wxSTC_EOL_LF:
        eol = wxT("\n");
        break;
    }
    return eol;
}

void clEditor::DoShowCalltip(int pos, const wxString& title, const wxString& tip, bool strip_html_tags)
{
    DoCancelCalltip();
    wxPoint pt;
    wxString tooltip;
    tooltip << title;
    tooltip.Trim().Trim(false);
    if (!tooltip.empty()) {
        tooltip << "\n---\n";
    }
    tooltip << tip;
    m_calltip = new CCBoxTipWindow(this, tooltip, strip_html_tags);
    if (pos == wxNOT_FOUND) {
        pt = ::wxGetMousePosition();
    } else {
        pt = PointFromPosition(pos);
    }

    DoAdjustCalltipPos(pt);
    m_calltip->CallAfter(&CCBoxTipWindow::PositionAt, pt, this);
}

void clEditor::DoAdjustCalltipPos(wxPoint& pt) const
{
    wxSize size = m_calltip->GetSize();
    int disp = wxDisplay::GetFromPoint(pt);
    wxRect rect = wxDisplay(disp == wxNOT_FOUND ? 0 : disp).GetClientArea();
    auto checkX = [&](int xx) { return xx >= rect.GetX() && xx <= rect.GetX() + rect.GetWidth(); };
    auto checkY = [&](int yy) { return yy >= rect.GetY() && yy <= rect.GetY() + rect.GetHeight(); };
    // if neither fits, put at the rightmost/topmost of the display screen
    int x = rect.GetX() + rect.GetWidth() - size.GetWidth();
    int y = rect.GetY();
    if (checkX(pt.x + size.GetWidth())) {
        // right of the mouse position (preferred)
        x = pt.x;
    } else if (checkX(pt.x - size.GetWidth())) {
        // left of the mouse position
        x = pt.x - size.GetWidth();
    }
    if (checkY(pt.y - size.GetHeight())) {
        // top of the mouse position (preferred)
        y = pt.y - size.GetHeight();
    } else if (checkY(pt.y + size.GetHeight())) {
        // bottom of the mouse position
        y = pt.y;
    }
    pt = {x, y};
}

void clEditor::DoCancelCalltip()
{
    CallTipCancel();
    DoCancelCodeCompletionBox();
}

int clEditor::DoGetOpenBracePos()
{
    if (m_calltip && m_calltip->IsShown()) {
        return m_calltip->GetEditorStartPosition();
    }

    // determine the closest open brace from the current caret position
    int depth(0);
    int char_tested(0); // we add another performance tuning here: don't test more than 256 characters backward
    bool exit_loop(false);

    int pos = PositionBefore(GetCurrentPos());
    while ((pos > 0) && (char_tested < 256)) {
        wxChar ch = SafeGetChar(pos);
        if (m_context->IsCommentOrString(pos)) {
            pos = PositionBefore(pos);
            continue;
        }

        char_tested++;

        switch (ch) {
        case wxT('{'):
            depth++;
            pos = PositionBefore(pos);
            break;
        case wxT('}'):
            depth--;
            pos = PositionBefore(pos);
            break;
        case wxT(';'):
            exit_loop = true;
            break;
        case wxT('('):
            depth++;
            if (depth == 1) {
                pos = PositionAfter(pos);
                exit_loop = true;
            } else {
                pos = PositionBefore(pos);
            }
            break;
        case wxT(')'):
            depth--;
        // fall through
        default:
            pos = PositionBefore(pos);
            break;
        }

        if (exit_loop)
            break;
    }

    if (char_tested == 256) {
        return wxNOT_FOUND;
    } else if (depth == 1 && pos >= 0) {
        return pos;
    }
    return wxNOT_FOUND;
}

void clEditor::SetEOL()
{
    // set the EOL mode
    int eol = GetEOLByOS();
    int alternate_eol = GetEOLByContent();
    if (alternate_eol != wxNOT_FOUND) {
        eol = alternate_eol;
    }
    SetEOLMode(eol);
}

void clEditor::OnChange(wxStyledTextEvent& event)
{
    event.Skip();

    int modification_flags = event.GetModificationType();
    if (modification_flags & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT)) {
        // count only text changes, not style changes
        ++m_modificationCount;
    }
    bool isCoalesceStart = modification_flags & wxSTC_STARTACTION;
    bool isInsert = modification_flags & wxSTC_MOD_INSERTTEXT;
    bool isDelete = modification_flags & wxSTC_MOD_DELETETEXT;
    bool isUndo = modification_flags & wxSTC_PERFORMED_UNDO;
    bool isRedo = modification_flags & wxSTC_PERFORMED_REDO;

    bool line_numbers_margin_updated = false;
    if (isUndo || isRedo) {
        // update line numbers on the next event loop
        NotifyTextUpdated();
        line_numbers_margin_updated = true;
    }

    if (!line_numbers_margin_updated) {
        int newLineCount = GetLineCount();
        if (m_lastLineCount != newLineCount) {
            int lastWidthCount = log10(m_editorState.current_line) + 1;
            int newWidthCount = log10(newLineCount) + 1;
            if (newWidthCount != lastWidthCount) {
                NotifyTextUpdated();
                line_numbers_margin_updated = true;
            }
        }
    }

    // Notify about this editor being changed
    if (GetModify()) {
        clCommandEvent eventMod(wxEVT_EDITOR_MODIFIED);
        eventMod.SetFileName(FileUtils::RealPath(GetFileName().GetFullPath()));
        EventNotifier::Get()->QueueEvent(eventMod.Clone());
    }

    if ((m_autoAddNormalBraces && !m_disableSmartIndent) || GetOptions()->GetAutoCompleteDoubleQuotes()) {
        if ((event.GetModificationType() & wxSTC_MOD_BEFOREDELETE) &&
            (event.GetModificationType() & wxSTC_PERFORMED_USER)) {
            wxString deletedText = GetTextRange(event.GetPosition(), event.GetPosition() + event.GetLength());
            if (deletedText.IsEmpty() == false && deletedText.Length() == 1) {
                if (deletedText.GetChar(0) == wxT('[') || deletedText.GetChar(0) == wxT('(')) {
                    int where = wxStyledTextCtrl::BraceMatch(event.GetPosition());
                    if (where != wxNOT_FOUND) {
                        wxCommandEvent e(wxCMD_EVENT_REMOVE_MATCH_INDICATOR);
                        // the removal will take place after the actual deletion of the
                        // character, so we set it to be position before
                        e.SetInt(PositionBefore(where));
                        AddPendingEvent(e);
                    }
                } else if (deletedText.GetChar(0) == '\'' || deletedText.GetChar(0) == '"') {

                    wxChar searchChar = deletedText.GetChar(0);
                    // search for the matching close quote
                    int from = event.GetPosition() + 1;
                    int until = GetLineEndPosition(GetCurrentLine());

                    for (int i = from; i < until; ++i) {
                        if (SafeGetChar(i) == searchChar) {
                            wxCommandEvent e(wxCMD_EVENT_REMOVE_MATCH_INDICATOR);
                            // the removal will take place after the actual deletion of the
                            // character, so we set it to be position before
                            e.SetInt(PositionBefore(i));
                            AddPendingEvent(e);
                        }
                    }
                }
            }
        }
    }

    if (isCoalesceStart && GetCommandsProcessor().HasOpenCommand()) {
        // The user has changed mode e.g. from inserting to deleting, so the current command must be
        // closed
        GetCommandsProcessor().CommandProcessorBase::ProcessOpenCommand(); // Use the base-class method, as this time
                                                                           // we don't need to tell scintilla too
    }

    if (isInsert || isDelete) {

        if (!GetReloadingFile() && !isUndo && !isRedo) {
            CLCommand::Ptr_t currentOpen = GetCommandsProcessor().GetOpenCommand();
            if (!currentOpen) {
                GetCommandsProcessor().StartNewTextCommand(isInsert ? CLC_insert : CLC_delete);
            }
            // We need to cope with a selection being deleted by typing; this results in 0x2012
            // followed immediately by 0x11 i.e. with no intervening wxSTC_STARTACTION
            else if (isInsert && currentOpen->GetCommandType() != CLC_insert) {
                GetCommandsProcessor().ProcessOpenCommand();
                GetCommandsProcessor().StartNewTextCommand(CLC_insert);

            } else if (isDelete && currentOpen->GetCommandType() != CLC_delete) {
                GetCommandsProcessor().ProcessOpenCommand();
                GetCommandsProcessor().StartNewTextCommand(CLC_delete);
            }

            wxCHECK_RET(GetCommandsProcessor().HasOpenCommand(), "Trying to add to a non-existent or closed command");
            wxCHECK_RET(GetCommandsProcessor().CanAppend(isInsert ? CLC_insert : CLC_delete),
                        "Trying to add to the wrong type of command");
            GetCommandsProcessor().AppendToTextCommand(event.GetText(), event.GetPosition());
        }

        // Cache details of the number of lines added/removed
        // This is used to 'update' any affected FindInFiles result. See bug 3153847
        if (event.GetModificationType() & wxSTC_PERFORMED_UNDO) {
            m_deltas->Pop();
        } else {
            m_deltas->Push(
                event.GetPosition(), event.GetLength() * (event.GetModificationType() & wxSTC_MOD_DELETETEXT ? -1 : 1));
        }

        int numlines(event.GetLinesAdded());

        if (numlines) {
            if (GetReloadingFile() == false) {
                // a line was added to or removed from the document, so synchronize the breakpoints
                // on this editor and the breakpoint manager
                UpdateBreakpoints();
            } else {
                // The file has been reloaded, so the cached line-changes are no longer relevant
                m_deltas->Clear();
            }
        }

        // ignore this event incase we are in the middle of file reloading
        if (!GetReloadingFile()) {
            // keep track of modified lines
            int curline = LineFromPosition(event.GetPosition());
            if (numlines == 0) {
                // probably only the current line was modified
                m_modifiedLines[curline] = LINE_MODIFIED;
            } else {
                for (int i = 0; i <= numlines; i++) {
                    m_modifiedLines[curline + i] = LINE_MODIFIED;
                }
            }
        }
    }
}

void clEditor::OnRemoveMatchIndicator(wxCommandEvent& e)
{
    // get the current indicator end range
    if (IndicatorValueAt(INDICATOR_MATCH, e.GetInt()) == 1) {
        int curpos = GetCurrentPos();
        SetSelection(e.GetInt(), e.GetInt() + 1);
        ReplaceSelection(wxEmptyString);
        SetCaretAt(curpos);
    }
}

bool clEditor::FindAndSelect(const wxString& pattern, const wxString& what, int pos, NavMgr* navmgr)
{
    return DoFindAndSelect(pattern, what, pos, navmgr);
}

void clEditor::DoSelectRange(const LSP::Range& range, bool center_line)
{
    ClearSelections();
    SetSelectionStart(clSTCHelper::PositionFromLSP(this, range.GetStart()));
    SetSelectionEnd(clSTCHelper::PositionFromLSP(this, range.GetEnd()));

    if (center_line) {
        int lineNumber = range.GetStart().GetLine();
        CallAfter(&clEditor::CenterLinePreserveSelection, lineNumber);
    }
}

bool clEditor::SelectLocation(const LSP::Location& location)
{
    int lineNumber = location.GetRange().GetStart().GetLine();
    int pos = PositionFromLine(lineNumber);
    return DoFindAndSelect(location.GetName(), location.GetName(), pos, nullptr);
}

bool clEditor::SelectRangeAfter(const LSP::Range& range)
{
    // on GTK, DoSelectRange will probably fail since the file is not really loaded into screen yet
    // so we need to use here CallAfter
    CallAfter(&clEditor::DoSelectRange, range, true);
    return true;
}

void clEditor::SelectRange(const LSP::Range& range) { DoSelectRange(range, false); }

void clEditor::ApplyTextEdits(const std::vector<LSP::TextEdit>& edits)
{
    // Apply the edits from the end of the file to the start, so an edit does not move the ranges of the edits that are
    // applied after it. At the same start position, a replace goes before an insert, and inserts are applied last one
    // first, so they end up in the order they were given
    std::vector<size_t> order(edits.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::sort(order, std::greater<>{}, [&edits](size_t a) {
        const auto& range = edits[a].GetRange();
        return std::tuple{range.GetStart(), range.GetEnd(), a};
    });

    BeginUndoAction();
    for (size_t index : order) {
        SelectRange(edits[index].GetRange());
        ReplaceSelection(edits[index].GetNewText());
    }
    EndUndoAction();
}

bool clEditor::DoFindAndSelect(const wxString& _pattern, const wxString& what, int start_pos, NavMgr* navmgr)
{
    BrowseRecord jumpfrom = CreateBrowseRecord();

    bool realPattern(false);
    wxString pattern(_pattern);
    pattern.StartsWith(wxT("/^"), &pattern);
    if (_pattern.Length() != pattern.Length()) {
        realPattern = true;
    }

    if (pattern.EndsWith(wxT("$/"))) {
        pattern = pattern.Left(pattern.Len() - 2);
        realPattern = true;
    } else if (pattern.EndsWith(wxT("/"))) {
        pattern = pattern.Left(pattern.Len() - 1);
        realPattern = true;
    }

    size_t flags = wxSD_MATCHCASE | wxSD_MATCHWHOLEWORD;

    pattern.Trim();
    if (pattern.IsEmpty())
        return false;

    // keep current position
    long curr_pos = GetCurrentPos();
    int match_len(0), pos(0);

    // set the caret at the document start
    if (start_pos < 0 || start_pos > GetLength()) {
        start_pos = 0;
    }

    // set the starting point
    SetCurrentPos(0);
    SetSelectionStart(0);
    SetSelectionEnd(0);

    int offset(start_pos);
    bool again(false);
    bool res(false);

    do {
        again = false;
        flags = wxSD_MATCHCASE | wxSD_MATCHWHOLEWORD;

        if (StringFindReplacer::Search(GetText().wc_str(), offset, pattern.wc_str(), flags, pos, match_len)) {

            int line = LineFromPosition(pos);
            wxString dbg_line = GetLine(line).Trim().Trim(false);

            wxString tmp_pattern(pattern);
            tmp_pattern.Trim().Trim(false);
            if (dbg_line.Len() != tmp_pattern.Len() && tmp_pattern != what) {
                offset = pos + match_len;
                again = true;
            } else {

                // select only the name at the given text range
                wxString display_name = what.BeforeFirst(wxT('('));

                int match_len1(0), pos1(0);
                flags |= wxSD_SEARCH_BACKWARD;
                flags |= wxSD_MATCHWHOLEWORD;

                if (realPattern) {
                    // the inner search is done on the pattern without the part of the
                    // signature
                    pattern = pattern.BeforeFirst(wxT('('));
                }

                if (StringFindReplacer::Search(pattern.wc_str(),
                                               StringUtils::UTF8Length(pattern.wc_str(), pattern.Len()),
                                               display_name.wc_str(),
                                               flags,
                                               pos1,
                                               match_len1)) {

                    // select only the word
                    // Check that pos1 is *not* 0 otherwise will get into an infinite loop
                    if (pos1 && GetContext()->IsCommentOrString(pos + pos1)) {
                        // try again
                        offset = pos + pos1;
                        again = true;
                    } else {
                        SetSelection(pos + pos1, pos + pos1 + match_len1);
                        res = true;
                    }
                } else {

                    // as a fallback, mark the whole line
                    ClearSelections();
                    SetCurrentPos(pos);
                    SetSelectionStart(pos);
                    SetSelectionEnd(pos + match_len);
                    res = true;
                }

                if (res && (line >= 0) && !again) {
                    SetEnsureCaretIsVisible(pos);
                    SetLineVisible(LineFromPosition(pos));
                    CenterLinePreserveSelection(LineFromPosition(pos));
                }
            }

        } else {
            // match failed, restore the caret
            SetCurrentPos(curr_pos);
            SetSelectionStart(curr_pos);
            SetSelectionEnd(curr_pos);
        }
    } while (again);

    if (res && navmgr) {
        auto new_loc = CreateBrowseRecord();
        if (!new_loc.IsSameAs(jumpfrom)) {
            navmgr->StoreCurrentLocation(jumpfrom, new_loc);
        }
    }
    this->ScrollToColumn(0);
    return res;
}

wxMenu* clEditor::DoCreateDebuggerWatchMenu(const wxString& word)
{
    DebuggerSettingsPreDefMap data;
    DebuggerConfigTool::Get()->ReadObject(wxT("DebuggerCommands"), &data);

    DebuggerPreDefinedTypes preDefTypes = data.GetActiveSet();
    DebuggerCmdDataVec cmds = preDefTypes.GetCmds();

    wxMenu* menu = new wxMenu();
    wxMenuItem* item(nullptr);
    wxString menuItemText;

    for (DebuggerCmdData cmd : cmds) {
        menuItemText.Clear();
        menuItemText << _("Watch") << wxT(" '") << word << wxT("' ") << _("as") << wxT(" '") << cmd.GetName()
                     << wxT("'");
        item = new wxMenuItem(menu, wxNewId(), menuItemText);
        menu->Prepend(item);
        Connect(item->GetId(),
                wxEVT_COMMAND_MENU_SELECTED,
                wxCommandEventHandler(clEditor::OnDbgCustomWatch),
                nullptr,
                this);
        m_customCmds[item->GetId()] = cmd.GetCommand();
    }

    return menu;
}

void clEditor::UpdateOptions()
{
    // Start by getting the global settings
    m_options = EditorConfigST::Get()->GetOptions();

    // Now let any local preferences overwrite the global equivalent
    if (clCxxWorkspaceST::Get()->IsOpen()) {
        clCxxWorkspaceST::Get()->GetLocalWorkspace()->GetOptions(m_options, GetProject());
    }

    EditorConfigST::Get()->ReadObject(wxT("BuildTabSettings"), &m_buildOptions);

    clEditorConfigEvent event(wxEVT_EDITOR_CONFIG_LOADING);
    event.SetFileName(FileUtils::RealPath(GetFileName().GetFullPath()));
    if (EventNotifier::Get()->ProcessEvent(event)) {
        m_options->UpdateFromEditorConfig(event.GetEditorConfig());
    }
}

bool clEditor::ReplaceAllExactMatch(const wxString& what, const wxString& replaceWith)
{
    int offset(0);
    wxString findWhat = what;
    size_t flags = wxSD_MATCHWHOLEWORD | wxSD_MATCHCASE;

    int pos(0);
    int match_len(0);
    int posInChars(0);
    int match_lenInChars(0);
    int matchCount(0);
    wxString txt = GetText();

    while (StringFindReplacer::Search(
        txt.wc_str(), offset, findWhat.wc_str(), flags, pos, match_len, posInChars, match_lenInChars)) {
        txt.Remove(posInChars, match_lenInChars);
        txt.insert(posInChars, replaceWith);
        matchCount++;
        offset = pos + StringUtils::UTF8Length(replaceWith.wc_str(), replaceWith.length()); // match_len;
    }

    // replace the buffer
    BeginUndoAction();
    long savedPos = GetCurrentPos();

    SetText(txt);
    // Restore the caret
    SetCaretAt(savedPos);

    EndUndoAction();
    return (matchCount > 0);
}

void clEditor::SetLexerName(const wxString& lexerName) { SetSyntaxHighlight(lexerName); }

void clEditor::HighlightWord(const StringHighlightOutput& highlightOutput)
{
    // the search highlighter thread has completed the calculations,
    // fetch the results and mark them in the editor
    const std::vector<std::pair<int, int>>& matches = highlightOutput.matches;
    SetIndicatorCurrent(INDICATOR_WORD_HIGHLIGHT);

    // clear the old markers
    IndicatorClearRange(0, GetLength());
    if (!matches.empty()) {
        m_highlightedWordInfo.SetHasMarkers(true);
        const int selStart = GetSelectionStart();
        for (const std::pair<int, int>& p : matches) {
            // Don't highlight the current selection
            if (p.first != selStart) {
                IndicatorFillRange(p.first, p.second);
            }
        }
    } else {
        m_highlightedWordInfo.Clear();
    }
}

void clEditor::ChangeCase(bool toLower)
{
    bool hasSelection = (GetSelectedText().IsEmpty() == false);

    if (hasSelection) {

        // Simply change the case of the selection
        toLower ? LowerCase() : UpperCase();

    } else if (GetSelections() > 1) {

        // Change the character after every caret
        for (int i = 0; i < GetSelections(); ++i) {
            const int caret = GetSelectionNCaret(i);
            if (caret < GetLineEndPosition(LineFromPosition(caret))) {
                SetSelectionNAnchor(i, caret);
                SetSelectionNCaret(i, PositionAfter(caret));
            }
        }
        toLower ? LowerCase() : UpperCase();
        for (int i = 0; i < GetSelections(); ++i) {
            const int end = GetSelectionNEnd(i);
            SetSelectionNAnchor(i, end);
            SetSelectionNCaret(i, end);
        }

    } else {

        if (GetCurrentPos() >= GetLength())
            return;

        // Select the char
        SelectText(GetCurrentPos(), 1);
        toLower ? LowerCase() : UpperCase();
        CharRight();
    }
}

int clEditor::LineFromPos(int pos) { return wxStyledTextCtrl::LineFromPosition(pos); }

int clEditor::PosFromLine(int line) { return wxStyledTextCtrl::PositionFromLine(line); }

int clEditor::LineEnd(int line)
{
    int pos = wxStyledTextCtrl::PositionFromLine(line);
    return pos + wxStyledTextCtrl::LineLength(line);
}

wxString clEditor::GetTextRange(int startPos, int endPos) { return wxStyledTextCtrl::GetTextRange(startPos, endPos); }

void clEditor::DelayedSetActive() { CallAfter(&clEditor::SetActive); }

void clEditor::OnFocus(wxFocusEvent& event)
{
    m_isFocused = true;
    event.Skip();

    clCommandEvent focus_gained{wxEVT_STC_GOT_FOCUS};
    EventNotifier::Get()->AddPendingEvent(focus_gained);
}

bool clEditor::IsFocused() const
{
#ifdef __WXGTK__
    // Under GTK, when popup menu is ON, we will receive a "FocusKill" event
    // which means that we lost the focus. So the IsFocused() method is using
    // either the m_isFocused flag or the m_popupIsOn flag
    return m_isFocused || m_popupIsOn;
#else
    return m_isFocused;
#endif
}

void clEditor::ShowCalltip(clCallTipPtr tip)
{
    GetFunctionTip()->AddCallTip(tip);
    GetFunctionTip()->Highlight(m_context->DoGetCalltipParameterIndex());

    // In an ideal world, we would like our tooltip to be placed
    // on top of the caret.
    wxPoint pt = PointFromPosition(GetCurrentPosition());
    GetFunctionTip()->Activate(pt, GetCurrLineHeight(), StyleGetBackground(wxSTC_C_DEFAULT), GetLexerId());
}

int clEditor::PositionAfterPos(int pos) { return wxStyledTextCtrl::PositionAfter(pos); }

int clEditor::GetCharAtPos(int pos) { return wxStyledTextCtrl::GetCharAt(pos); }

int clEditor::PositionBeforePos(int pos) { return wxStyledTextCtrl::PositionBefore(pos); }

std::vector<int> clEditor::GetChanges() { return m_deltas->GetChanges(); }

void clEditor::OnFindInFiles() { m_deltas->Clear(); }

void clEditor::OnHighlightWordChecked(wxCommandEvent& e)
{
    e.Skip();
// Mainly needed under Mac to toggle the
// buffered drawing on and off
#ifdef __WXMAC__
    SetBufferedDraw(e.GetInt() == 1 ? true : false);
    // clLogMessage("Settings buffered drawing to: %d", e.GetInt());
    if (e.GetInt()) {
        Refresh();
    }
#endif
}

void clEditor::OnKeyUp(wxKeyEvent& event)
{
    event.Skip();
    if (event.GetKeyCode() == WXK_CONTROL || event.GetKeyCode() == WXK_SHIFT || event.GetKeyCode() == WXK_ALT) {

        // Clear hyperlink markers
        SetIndicatorCurrent(INDICATOR_HYPERLINK);
        IndicatorClearRange(0, GetLength());
        m_hyperLinkIndicatroEnd = m_hyperLinkIndicatroStart = wxNOT_FOUND;

        // Clear debugger marker
        SetIndicatorCurrent(INDICATOR_DEBUGGER);
        IndicatorClearRange(0, GetLength());
    }
    UpdateLineNumbers(true);
}

size_t clEditor::GetCodeNavModifier()
{
    // The mouse modifier for "go to definition": Alt+Click (the default), Ctrl+Click or Ctrl+Alt+Click.
    // `Opt_NavKey_Shift` is a legacy option that is no longer used: it meant Alt+Click, and it was always on, so
    // choosing "Control" gave Ctrl+Alt+Click
    size_t mod = wxMOD_NONE;
    if (GetOptions()->HasOption(OptionsConfig::Opt_NavKey_Alt))
        mod |= wxMOD_ALT;
    if (GetOptions()->HasOption(OptionsConfig::Opt_NavKey_Control))
        mod |= wxMOD_CONTROL;
    if (mod == wxMOD_NONE)
        mod = wxMOD_ALT;
    return mod;
}

void clEditor::ToggleBreakpointEnablement()
{
    int lineno = GetCurrentLine() + 1;

    clDebuggerBreakpoint plugin_bp;
    if (BreakptMgr::GetPluginBreakpoint(GetRemotePathOrLocal(), lineno, plugin_bp)) {
        if (!plugin_bp.IsNull()) {
            plugin_bp.is_enabled = !plugin_bp.is_enabled;
            BreakptMgr::SetPluginBreakpoint(GetRemotePathOrLocal(), lineno, plugin_bp);
        }
        return;
    }

    BreakptMgr* bm = ManagerST::Get()->GetBreakpointsMgr();
    clDebuggerBreakpoint bp = bm->GetBreakpoint(FileUtils::RealPath(GetFileName().GetFullPath()), lineno);
    if (bp.IsNull())
        return;

    if (!bm->DelBreakpointByLineno(bp.file, bp.lineno))
        return;

    bp.is_enabled = !bp.is_enabled;
    bp.debugger_id = wxNOT_FOUND;
    bp.internal_id = bm->GetNextID();
    ManagerST::Get()->GetBreakpointsMgr()->AddBreakpoint(bp);
    clMainFrame::Get()->GetDebuggerPane()->GetBreakpointView()->Initialize();
}

void clEditor::DoUpdateTLWTitle(bool raise)
{
    // ensure that the top level window parent of this editor is 'Raised'
    wxWindow* tlw = ::wxGetTopLevelParent(this);

    if (!IsDetached()) {
        clMainFrame::Get()->SetFrameTitle(this);

    } else {
        wxString title;
        if (IsRemoteFile()) {
            title << GetRemotePath() << "[" << GetRemoteData()->GetAccountName() << "]";
        } else {
            title << FileUtils::RealPath(GetFileName().GetFullPath());
        }
        if (GetModify()) {
            title.Prepend(wxT(" \u25CF "));
        }
        tlw->SetLabel(title);
    }
}

bool clEditor::IsDetached() const
{
    const wxWindow* tlw = ::wxGetTopLevelParent(const_cast<clEditor*>(this));
    return (tlw && (clMainFrame::Get() != tlw));
}

int clEditor::GetPosAtMousePointer()
{
    wxPoint mousePtInScreenCoord = ::wxGetMousePosition();
    wxPoint clientPt = ScreenToClient(mousePtInScreenCoord);
    return PositionFromPoint(clientPt);
}

void clEditor::GetWordAtMousePointer(wxString& word, wxRect& wordRect)
{
    word.clear();
    wordRect = wxRect();

    long start = wxNOT_FOUND;
    long end = wxNOT_FOUND;
    if (GetSelectedText().IsEmpty()) {
        int pos = GetPosAtMousePointer();
        if (pos != wxNOT_FOUND) {
            start = WordStartPosition(pos, true);
            end = WordEndPosition(pos, true);
        }
    } else {
        start = GetSelectionStart();
        end = GetSelectionEnd();
    }

    wxFont font = StyleGetFont(0);
    wxClientDC dc(this);

    dc.SetFont(font);
    wxSize sz = dc.GetTextExtent(GetTextRange(start, end));
    wxPoint ptStart = PointFromPosition(start);
    wxRect rr(ptStart, sz);

    word = GetTextRange(start, end);
    wordRect = rr;
}

void clEditor::ShowTooltip(const wxString& tip, const wxString& title, int pos)
{
    DoShowCalltip(pos, title, tip, false);
}

void clEditor::ShowRichTooltip(const wxString& tip, const wxString& title, int pos)
{
    if (m_richTooltip)
        return;
    wxUnusedVar(pos);
    wxString word;
    wxRect rect;
    GetWordAtMousePointer(word, rect);
    m_richTooltip = new wxRichToolTip(title, tip);
    m_richTooltip->ShowFor(this, &rect);
}

wxString clEditor::GetFirstSelection()
{
    int nNumSelections = GetSelections();
    if (nNumSelections > 1) {
        for (int i = 0; i < nNumSelections; ++i) {
            int startPos = GetSelectionNStart(i);
            int endPos = GetSelectionNEnd(i);
            if (endPos > startPos) {
                return wxStyledTextCtrl::GetTextRange(startPos, endPos);
            }
        }
        // default
        return wxEmptyString;

    } else {
        return wxStyledTextCtrl::GetSelectedText();
    }
}

void clEditor::SetLineVisible(int lineno)
{
    int offsetFromTop = 10;
    if (lineno != wxNOT_FOUND) {
        // try this: set the first visible line to be -10 lines from
        // the requested lineNo
        lineno -= offsetFromTop;
        lineno = std::max(lineno, 0);
        SetFirstVisibleLine(VisibleFromDocLine(lineno));
        // If the line is hidden - expand it
        EnsureVisible(lineno);
    }
}

void clEditor::DoWrapPrevSelectionWithChars(wxChar first, wxChar last)
{
    // Undo the previous action
    BeginUndoAction();

    // Restore the previous selection
    Undo();
    ClearSelections();

    int charsAdded(0);
    std::vector<std::pair<int, int>> selections;
    for (size_t i = 0; i < m_prevSelectionInfo.GetCount(); ++i) {
        int startPos, endPos;
        m_prevSelectionInfo.At(i, startPos, endPos);

        // insert the wrappers characters
        // Each time we add character into the document, we move the insertion
        // point by 1 (this is why charsAdded is used)
        startPos += charsAdded;
        InsertText(startPos, first);
        ++charsAdded;

        endPos += charsAdded;
        InsertText(endPos, last);
        ++charsAdded;

        selections.push_back(std::make_pair(startPos + 1, endPos));
    }

    // And select it
    for (size_t i = 0; i < selections.size(); ++i) {
        const std::pair<int, int>& range = selections.at(i);
        if (i == 0) {
            SetSelection(range.first, range.second);
        } else {
            AddSelection(range.first, range.second);
        }
    }
    EndUndoAction();
}

void clEditor::OnTimer(wxTimerEvent& event)
{
    event.Skip();
    m_timerHighlightMarkers->Start(100, true);
    // The text can also change without the focus: in the peek view, by "Replace All", or just before the user clicks
    // somewhere else. A tab that was never used is not sent (a session can have many of them)
    const bool has_focus = HasFocus();
    if (has_focus || m_pendingChanges.modification_count != 0 || GetModify()) {
        UpdateLanguageServers();
    }
    if (!has_focus) {
        return;
    }

    UpdateSymbolHighlight();
    UpdateInlayHints();
    if (!HasSelection() && m_highlightedWordInfo.IsHasMarkers()) {
        HighlightWord(false);

    } else if (HasSelection() && EditorConfigST::Get()->GetInteger("highlight_word") == 1) {
        int pos = GetCurrentPos();
        int wordStartPos = WordStartPos(pos, true);
        int wordEndPos = WordEndPos(pos, true);
        wxString word = GetTextRange(wordStartPos, wordEndPos);

        // Read the primary selected text
        int mainSelectionStart = GetSelectionNStart(GetMainSelection());
        int mainSelectionEnd = GetSelectionNEnd(GetMainSelection());

        wxString selectedText = GetTextRange(mainSelectionStart, mainSelectionEnd);
        if (!m_highlightedWordInfo.IsValid(GetVisibleTextRanges())) {

            // Check to see if we have marker already on
            // we got a selection
            bool textMatches = (selectedText == word);
            if (textMatches) {
                // No markers set yet
                DoHighlightWord();

            } else if (!textMatches) {
                // clear markers if the text does not match
                HighlightWord(false);
            }
        } else {
            // we got the markers on, check that they still matches the highlighted word
            if (selectedText != m_highlightedWordInfo.GetWord()) {
                HighlightWord(false);
            } else {
                // clDEBUG1() << "Markers are valid - nothing more to be done" << clEndl;
            }
        }
    }
}

void clEditor::SplitSelection()
{
    CHECK_COND_RET(HasSelection() && GetSelections() == 1);

    int selLineStart = LineFromPosition(GetSelectionStart());
    int selLineEnd = LineFromPosition(GetSelectionEnd());

    if (selLineEnd != selLineStart) {
        if (selLineStart > selLineEnd) {
            // swap
            std::swap(selLineEnd, selLineStart);
        }

        ClearSelections();
        for (int i = selLineStart; i <= selLineEnd; ++i) {
            int caretPos;
            if (i != GetLineCount() - 1) {
                // Normally use PositionBefore as LineEnd includes the EOL as well
                caretPos = PositionBefore(LineEnd(i));
            } else {
                caretPos = LineEnd(i); // but it seems not for the last line of the doc
            }
            if (i == selLineStart) {
                // first selection
                SetSelection(caretPos, caretPos);
            } else {
                AddSelection(caretPos, caretPos);
            }
        }
    }
}

void clEditor::CenterLinePreserveSelection(int line) { CallAfter(&clEditor::CenterLinePreserveSelectionAfter, line); }

void clEditor::CenterLinePreserveSelectionAfter(int line) { CenterLinePreserveSelection(this, line); }

void clEditor::CenterLinePreserveSelection(wxStyledTextCtrl* ctrl, int line)
{
    int selection_start = ctrl->GetSelectionStart();
    int selection_end = ctrl->GetSelectionEnd();

    clSTCHelper::CenterLine(ctrl, line, wxNOT_FOUND);

    if (selection_end != wxNOT_FOUND && selection_start != wxNOT_FOUND) {
        ctrl->SetSelection(selection_start, selection_end);
        scroll_range(ctrl, selection_start, selection_end);
    }
}

void clEditor::CenterLine(int line, int col) { clSTCHelper::CenterLine(this, line, col); }

void clEditor::OnEditorConfigChanged(wxCommandEvent& event)
{
    event.Skip();
    UpdateOptions();
    CallAfter(&clEditor::SetProperties);
    UpdateLineNumbers(true);
}

void clEditor::ConvertIndentToSpaces()
{
    clSTCLineKeeper lk(GetCtrl());
    bool useTabs = GetUseTabs();
    SetUseTabs(false);
    BeginUndoAction();
    int lineCount = GetLineCount();
    for (int i = 0; i < lineCount; ++i) {
        int indentStart = PositionFromLine(i);
        int indentEnd = GetLineIndentPosition(i);
        int lineIndentSize = GetLineIndentation(i);

        if (indentEnd > indentStart) {
            // this line have indentation
            // delete it
            DeleteRange(indentStart, indentEnd - indentStart);
            SetLineIndentation(i, lineIndentSize);
        }
    }
    EndUndoAction();
    SetUseTabs(useTabs);
}

void clEditor::ConvertIndentToTabs()
{
    clSTCLineKeeper lk(GetCtrl());
    bool useTabs = GetUseTabs();
    SetUseTabs(true);
    BeginUndoAction();
    int lineCount = GetLineCount();
    for (int i = 0; i < lineCount; ++i) {
        int indentStart = PositionFromLine(i);
        int indentEnd = GetLineIndentPosition(i);
        int lineIndentSize = GetLineIndentation(i);

        if (indentEnd > indentStart) {
            // this line have indentation
            // delete it
            DeleteRange(indentStart, indentEnd - indentStart);
            SetLineIndentation(i, lineIndentSize);
        }
    }
    EndUndoAction();
    SetUseTabs(useTabs);
}

void clEditor::DoCancelCodeCompletionBox()
{
    m_calltipTimer.Stop();
    if (m_calltip) {
        m_calltip->Hide();
        m_calltip->Destroy();
        m_calltip = nullptr;
    }
}

int clEditor::GetFirstSingleLineCommentPos(int from, int commentStyle)
{
    int lineNu = LineFromPos(from);
    int lastPos = from + LineLength(lineNu);
    for (int i = from; i < lastPos; ++i) {
        if (GetStyleAt(i) == commentStyle) {
            return i;
        }
    }
    return wxNOT_FOUND;
}

int clEditor::GetNumberFirstSpacesInLine(int line)
{
    int start = PositionFromLine(line);
    int lastPos = start + LineLength(line);
    for (int i = start; i < lastPos; ++i) {
        if (!isspace(GetCharAt(i))) {
            return i - start;
        }
    }
    return wxNOT_FOUND;
}

std::set<int> clEditor::GetSelectedLines()
{
    // Two carets can be on the same line: list it once
    std::set<int> lines;
    for (int i = 0; i < GetSelections(); ++i) {
        const int first_line = LineFromPosition(GetSelectionNStart(i));
        int last_line = LineFromPosition(GetSelectionNEnd(i));
        if (last_line > first_line && GetSelectionNEnd(i) == PositionFromLine(last_line)) {
            // The selection ends at the start of this line, so nothing on it is selected
            --last_line;
        }
        for (int line = first_line; line <= last_line; ++line) {
            lines.insert(line);
        }
    }
    return lines;
}

bool clEditor::HasSelectionInsideLine()
{
    for (int i = 0; i < GetSelections(); ++i) {
        const int start = GetSelectionNStart(i);
        const int end = GetSelectionNEnd(i);
        if (start != end && LineFromPosition(start) == LineFromPosition(end)) {
            return true;
        }
    }
    return false;
}

void clEditor::IndentAtEveryCaret(wxChar ch)
{
    if (m_disableSmartIndent) {
        return;
    }

    const int step = GetIndent() > 0 ? GetIndent() : GetTabWidth();
    for (int i = 0; i < GetSelections(); ++i) {
        const int caret = GetSelectionNCaret(i);
        const int line = LineFromPosition(caret);
        int new_caret = wxNOT_FOUND;
        if (ch == '\n') {
            // Enter tells us once for every caret, so this must give the same result every time
            if (line == 0) {
                continue;
            }
            wxString previous = GetLine(line - 1);
            previous.Trim();
            const int indentation = GetLineIndentation(line - 1) + (previous.EndsWith("{") ? step : 0);
            SetLineIndentation(line, indentation);
            new_caret = GetLineIndentPosition(line);
        } else {
            // A `}` that is alone on its line goes back to the line of its `{`
            long match = wxNOT_FOUND;
            if (caret - 1 != GetLineIndentPosition(line) || !MatchBraceBack('}', PositionBefore(caret), match)) {
                continue;
            }
            SetLineIndentation(line, GetLineIndentation(LineFromPosition(match)));
            new_caret = GetLineIndentPosition(line) + 1;
        }
        SetSelectionNAnchor(i, new_caret);
        SetSelectionNCaret(i, new_caret);
    }
}

void clEditor::SetCarets(const std::vector<int>& positions)
{
    if (positions.empty()) {
        return;
    }
    // SetSelection() alone changes only the main caret
    ClearSelections();
    SetSelection(positions.front(), positions.front());
    for (size_t i = 1; i < positions.size(); ++i) {
        // Carets that met are one caret now
        if (positions[i] != positions[i - 1]) {
            AddSelection(positions[i], positions[i]);
        }
    }
}

void clEditor::DeleteCaretLines()
{
    if (GetSelections() == 1) {
        LineDelete();
        return;
    }

    std::set<int> lines;
    for (int i = 0; i < GetSelections(); ++i) {
        lines.insert(LineFromPosition(GetSelectionNCaret(i)));
    }
    BeginUndoAction();
    for (auto iter = lines.rbegin(); iter != lines.rend(); ++iter) {
        const int start = PositionFromLine(*iter);
        const int end = *iter + 1 < GetLineCount() ? PositionFromLine(*iter + 1) : GetLength();
        DeleteRange(start, end - start);
    }
    EndUndoAction();

    std::vector<int> carets;
    int deleted = 0;
    for (int line : lines) {
        carets.push_back(PositionFromLine(std::min(line - deleted, GetLineCount() - 1)));
        ++deleted;
    }
    SetCarets(carets);
}

void clEditor::CopyCaretLines(bool cut)
{
    if (GetSelections() == 1) {
        cut ? LineCut() : LineCopy();
        return;
    }

    std::set<int> lines;
    for (int i = 0; i < GetSelections(); ++i) {
        lines.insert(LineFromPosition(GetSelectionNCaret(i)));
    }
    wxString text;
    for (int line : lines) {
        wxString line_text = GetLine(line);
        if (!line_text.EndsWith("\n") && !line_text.EndsWith("\r")) {
            line_text << GetEolString();
        }
        text << line_text;
    }
    CopyText(static_cast<int>(text.utf8_str().length()), text);
    if (cut) {
        DeleteCaretLines();
    }
}

void clEditor::MoveCaretLines(bool down)
{
    struct Caret {
        int anchor_line, anchor_column, caret_line, caret_column;
    };
    std::vector<Caret> carets;
    for (int i = 0; i < GetSelections(); ++i) {
        const int anchor = GetSelectionNAnchor(i);
        const int caret = GetSelectionNCaret(i);
        carets.push_back({LineFromPosition(anchor),
                          anchor - PositionFromLine(LineFromPosition(anchor)),
                          LineFromPosition(caret),
                          caret - PositionFromLine(LineFromPosition(caret))});
    }

    const std::set<int> lines = GetSelectedLines();
    if (lines.empty() || (down ? *lines.rbegin() >= GetLineCount() - 1 : *lines.begin() == 0)) {
        return;
    }

    // Move each block of lines: take the line on the other side of it and put it back behind the block
    BeginUndoAction();
    std::vector<std::pair<int, int>> blocks;
    for (int line : lines) {
        if (!blocks.empty() && blocks.back().second == line - 1) {
            blocks.back().second = line;
        } else {
            blocks.push_back({line, line});
        }
    }
    for (const auto& [first, last] : blocks) {
        const int from = down ? last + 1 : first - 1;
        const int to = down ? first : last;
        const int from_start = PositionFromLine(from);
        const wxString text = GetTextRange(from_start, GetLineEndPosition(from));
        // Delete the line with the line ending that belongs to it
        if (from + 1 < GetLineCount()) {
            DeleteRange(from_start, PositionFromLine(from + 1) - from_start);
        } else {
            const int previous_end = GetLineEndPosition(from - 1);
            DeleteRange(previous_end, GetLength() - previous_end);
        }
        if (down) {
            InsertText(PositionFromLine(to), text + GetEolString());
        } else {
            // After the block, which is now one line higher
            InsertText(GetLineEndPosition(to - 1), GetEolString() + text);
        }
    }
    EndUndoAction();

    ClearSelections();
    const int shift = down ? 1 : -1;
    for (size_t i = 0; i < carets.size(); ++i) {
        const Caret& c = carets[i];
        const int anchor_line = std::min(c.anchor_line + shift, GetLineCount() - 1);
        const int caret_line = std::min(c.caret_line + shift, GetLineCount() - 1);
        const int anchor = PositionFromLine(anchor_line) + c.anchor_column;
        const int caret = PositionFromLine(caret_line) + c.caret_column;
        if (i == 0) {
            SetSelection(anchor, caret);
        } else {
            AddSelection(caret, anchor);
        }
    }
    EnsureCaretVisible();
}

void clEditor::InsertTextKeepCarets(int pos, const wxString& text)
{
    // InsertText() would leave only one caret
    SetTargetRange(pos, pos);
    ReplaceTarget(text);
}

void clEditor::ToggleLineComment(const wxString& commentSymbol, int commentStyle, int mode)
{
    const bool several_carets = GetSelections() > 1;
    int start = GetSelectionStart();
    int end = GetSelectionEnd();

    if (start > end) {
        wxSwap(start, end);
    }

    int lineStart = LineFromPosition(start);
    int lineEnd = LineFromPosition(end);

    // Check if the "end" position is at the start of a line, in that case, don't
    // include it. Only do this in case of a selection.
    int endLineStartPos = PositionFromLine(lineEnd);
    if (lineStart < lineEnd && endLineStartPos == end) {
        --lineEnd;
    }

    bool indentedComments = GetOptions()->GetIndentedComments();

    std::set<int> lines;
    if (several_carets) {
        lines = GetSelectedLines();
        lineStart = *lines.begin();
        start = PositionFromLine(lineStart);
    } else {
        for (int i = lineStart; i <= lineEnd; ++i) {
            lines.insert(i);
        }
    }

    bool doingComment;
    int indent = 0;
    if (indentedComments) {
        // Check if there is a comment in the line 'lineStart'
        int startCommentPos = GetFirstSingleLineCommentPos(PositionFromLine(lineStart), commentStyle);
        doingComment = mode != 0 ? mode > 0 : startCommentPos == wxNOT_FOUND;
        if (doingComment) {
            // Find the minimum indent (in whitespace characters) among all the selected lines
            // The comments will be indented with the found number of characters
            indent = 100000;
            bool indentFound = false;
            for (int i : lines) {
                int indentThisLine = GetNumberFirstSpacesInLine(i);
                if ((indentThisLine != wxNOT_FOUND) && (indentThisLine < indent)) {
                    indent = indentThisLine;
                    indentFound = true;
                }
            }
            if (!indentFound) {
                // Set the indent to zero in case of selection of empty lines
                indent = 0;
            }
        }
    } else {
        doingComment = mode != 0 ? mode > 0 : GetStyleAt(start) != commentStyle;
    }

    BeginUndoAction();
    for (int line : lines) {
        start = PositionFromLine(line);
        if (doingComment) {
            if (indentedComments) {
                if (indent < LineLength(line)) {
                    // Shift the position of the comment by the 'indent' number of characters
                    InsertTextKeepCarets(start + indent, commentSymbol);
                }
            } else {
                InsertTextKeepCarets(start, commentSymbol);
            }

        } else {
            int firstCommentPos = GetFirstSingleLineCommentPos(start, commentStyle);
            if (firstCommentPos != wxNOT_FOUND) {
                if (GetStyleAt(firstCommentPos) == commentStyle) {
                    // The comment symbol is plain ASCII. Deleting a range keeps the other carets
                    DeleteRange(firstCommentPos, static_cast<int>(commentSymbol.size()));
                }
            }
        }
    }
    EndUndoAction();

    if (!several_carets) {
        SetCaretAt(PositionFromLine(lineEnd + 1));
        ChooseCaretX();
    }
}

void clEditor::CommentBlockSelection(const wxString& commentBlockStart, const wxString& commentBlockEnd)
{
    if (GetSelections() > 1) {
        std::vector<std::pair<int, int>> ranges;
        for (int i = 0; i < GetSelections(); ++i) {
            if (GetSelectionNStart(i) != GetSelectionNEnd(i)) {
                ranges.push_back({GetSelectionNStart(i), GetSelectionNEnd(i)});
            }
        }
        // From the end, so the other positions stay right
        std::sort(ranges.rbegin(), ranges.rend());
        BeginUndoAction();
        for (const auto& [from, to] : ranges) {
            InsertTextKeepCarets(to, commentBlockEnd);
            InsertTextKeepCarets(from, commentBlockStart);
        }
        EndUndoAction();
        return;
    }

    const int start = GetSelectionStart();
    int end = GetSelectionEnd();
    if (LineFromPosition(PositionBefore(end)) != LineFromPosition(end)) {
        end = std::max(start, PositionBefore(end));
    }
    if (start == end)
        return;

    SetCurrentPos(end);

    BeginUndoAction();
    InsertText(end, commentBlockEnd);
    InsertText(start, commentBlockStart);
    EndUndoAction();

    CharRight();
    CharRight();
    ChooseCaretX();
}

int clEditor::GetOccurrenceFlags()
{
    // The first key press selected a word: look only for the same word, and not for "i" in "if". For a text that the
    // user selected, use the options of the find bar, but never as a regular expression
    if (GetSelections() == 1) {
        m_isOccurrenceOfWord = m_occurrenceWord == std::pair<int, int>{GetSelectionStart(), GetSelectionEnd()};
    }
    if (m_isOccurrenceOfWord) {
        return wxSTC_FIND_MATCHCASE | wxSTC_FIND_WHOLEWORD;
    }
    return clMainFrame::Get()->GetMainBook()->GetFindBar()->GetSearchFlags() &
           (wxSTC_FIND_MATCHCASE | wxSTC_FIND_WHOLEWORD);
}

bool clEditor::SelectWordForOccurrences()
{
    if (!clOccurrences::SelectWord(this)) {
        return false;
    }
    m_occurrenceWord = {GetSelectionStart(), GetSelectionEnd()};
    return true;
}

void clEditor::QuickAddNext()
{
    if (!HasSelection()) {
        SelectWordForOccurrences();
        return;
    }

    const auto where = clOccurrences::AddNext(this, GetOccurrenceFlags());
    if (where.has_value()) {
        CenterLineIfNeeded(LineFromPos(*where));
        clGetManager()->SetStatusMessage(wxString::Format(_("Found and selected %d matches"), GetSelections()));
    } else {
        clGetManager()->SetStatusMessage(_("There are no more matches"), 5);
    }
}

void clEditor::AddCaretOnNextLine(bool below)
{
    // Use the widest column, so a short line in the middle does not move the next carets to the left
    int line = GetCurrentLine();
    int column = 0;
    for (int i = 0; i < GetSelections(); ++i) {
        const int caret = GetSelectionNCaret(i);
        const int caret_line = LineFromPosition(caret);
        line = below ? std::max(line, caret_line) : std::min(line, caret_line);
        column = std::max(column, GetColumn(caret));
    }

    line += below ? 1 : -1;
    if (line < 0 || line >= GetLineCount()) {
        return;
    }
    const int pos = FindColumn(line, column);
    AddSelection(pos, pos);
    EnsureCaretVisible();
}

void clEditor::SelectLine()
{
    const int start = PositionFromLine(LineFromPosition(GetSelectionStart()));
    const int last_line = LineFromPosition(GetSelectionEnd());
    const int end = last_line + 1 < GetLineCount() ? PositionFromLine(last_line + 1) : GetLength();
    SetSelection(start, end);
}

void clEditor::InsertLineBelow()
{
    BeginUndoAction();
    wxStyledTextCtrl::LineEnd();
    // Like the Enter key: this also applies the automatic indentation
    NewLine();
    EndUndoAction();
}

void clEditor::InsertLineAbove()
{
    if (GetSelections() > 1) {
        std::set<int> lines;
        for (int i = 0; i < GetSelections(); ++i) {
            lines.insert(LineFromPosition(GetSelectionNCaret(i)));
        }
        std::vector<int> carets;
        int added = 0;
        BeginUndoAction();
        for (int line : lines) {
            const int where = line + added++;
            const int indentation = GetLineIndentation(where);
            InsertText(PositionFromLine(where), GetEolString());
            SetLineIndentation(where, indentation);
        }
        EndUndoAction();
        added = 0;
        for (int line : lines) {
            carets.push_back(GetLineIndentPosition(line + added++));
        }
        SetCarets(carets);
        return;
    }

    const int line = GetCurrentLine();
    const int indentation = GetLineIndentation(line);
    BeginUndoAction();
    InsertText(PositionFromLine(line), GetEolString());
    SetLineIndentation(line, indentation);
    GotoPos(GetLineIndentPosition(line));
    EndUndoAction();
}

void clEditor::IndentLines(bool indent)
{
    const std::set<int> lines = GetSelectedLines();

    const int step = GetIndent() > 0 ? GetIndent() : GetTabWidth();
    BeginUndoAction();
    for (int line : lines) {
        if (indent && lines.size() > 1 && PositionFromLine(line) == GetLineEndPosition(line)) {
            continue; // don't add spaces to an empty line
        }
        SetLineIndentation(line, std::max(0, GetLineIndentation(line) + (indent ? step : -step)));
    }
    EndUndoAction();
}

void clEditor::QuickFindAll()
{
    if (GetSelections() != 1 || (!HasSelection() && !SelectWordForOccurrences())) {
        return;
    }

    wxBusyCursor busy;
    CallAfter(&clEditor::SetFocus);
    const int count = clOccurrences::SelectAll(this, GetOccurrenceFlags());
    if (count > 0) {
        CenterLineIfNeeded(LineFromPos(GetSelectionNStart(0)));
    }
    const wxString message = count >= clOccurrences::kMaxSelections
                                 ? _("Found many matches. Only the first %d are selected")
                                 : _("Found and selected %d matches");
    clGetManager()->SetStatusMessage(wxString::Format(message, count));
}

void clEditor::CenterLineIfNeeded(int line, bool force)
{
    // ensure that this line is visible
    EnsureVisible(line);

    // Center this line
    int linesOnScreen = LinesOnScreen();
    if (force || ((line < GetFirstVisibleLine()) || (line > (GetFirstVisibleLine() + LinesOnScreen())))) {
        // To place our line in the middle, the first visible line should be
        // the: line - (linesOnScreen / 2)
        int firstVisibleLine = line - (linesOnScreen / 2);
        if (firstVisibleLine < 0) {
            firstVisibleLine = 0;
        }
        EnsureVisible(firstVisibleLine);
        SetFirstVisibleLine(firstVisibleLine);
    }
}

void clEditor::Print()
{
#if wxUSE_PRINTING_ARCHITECTURE
    if (g_printData == nullptr) {
        g_printData = new wxPrintData();
        wxPrintPaperType* paper = wxThePrintPaperDatabase->FindPaperType(wxPAPER_A4);
        g_printData->SetPaperId(paper->GetId());
        g_printData->SetPaperSize(paper->GetSize());
        g_printData->SetOrientation(wxPORTRAIT);
        g_pageSetupData = new wxPageSetupDialogData();
        (*g_pageSetupData) = *g_printData;
        PageSetup();
    }

    // Black on White print mode
    SetPrintColourMode(wxSTC_PRINT_BLACKONWHITE);

    // No magnifications
    SetPrintMagnification(0);

    wxPrintDialogData printDialogData(*g_printData);
    wxPrinter printer(&printDialogData);
    clPrintout printout(this, FileUtils::RealPath(GetFileName().GetFullPath()));

    if (!printer.Print(this, &printout, true /*prompt*/)) {
        if (wxPrinter::GetLastError() == wxPRINTER_ERROR) {
            wxLogError(wxT("There was a problem printing. Perhaps your current printer is not set "
                           "correctly?"));
        } else {
            clLogMessage(wxT("You canceled printing"));
        }
    } else {
        (*g_printData) = printer.GetPrintDialogData().GetPrintData();
    }
#endif // wxUSE_PRINTING_ARCHITECTURE
}

void clEditor::PageSetup()
{
#if wxUSE_PRINTING_ARCHITECTURE
    if (g_printData == nullptr) {
        g_printData = new wxPrintData();
        wxPrintPaperType* paper = wxThePrintPaperDatabase->FindPaperType(wxPAPER_A4);
        g_printData->SetPaperId(paper->GetId());
        g_printData->SetPaperSize(paper->GetSize());
        g_printData->SetOrientation(wxPORTRAIT);
        g_pageSetupData = new wxPageSetupDialogData();
        (*g_pageSetupData) = *g_printData;
    }
    wxPageSetupDialog pageSetupDialog(this, g_pageSetupData);
    pageSetupDialog.ShowModal();
    (*g_printData) = pageSetupDialog.GetPageSetupData().GetPrintData();
    (*g_pageSetupData) = pageSetupDialog.GetPageSetupData();
#endif // wxUSE_PRINTING_ARCHITECTURE
}

void clEditor::OnMouseWheel(wxMouseEvent& event)
{
    event.Skip();
    if (::wxGetKeyState(WXK_CONTROL) && !GetOptions()->IsMouseZoomEnabled()) {
        event.Skip(false);
        return;
    } else if (IsCompletionBoxShown()) {
        // The list would stay at its old place
        wxCodeCompletionBoxManager::Get().DestroyCCBox();
    }
}

void clEditor::ApplyEditorConfig() { CallAfter(&clEditor::SetProperties); }

void clEditor::OpenURL(wxCommandEvent& event)
{
    wxString url = GetSelectedText();
    ::wxLaunchDefaultBrowser(url);
}

void clEditor::UpdateViewContent(const wxString& fileContent, bool keepUndoHistory)
{
    if (GetText() == fileContent) {
        clDEBUG() << "UpdateViewContent: content is the same, only refreshing the file state" << endl;
        // Keep the "modified on disk" state in sync, and clear the modified flag
        const bool wasModified = GetModify();
        m_modifyTime = GetFileLastModifiedTime();
        if (wasModified) {
            SetSavePoint();
        }

        if (!keepUndoHistory) {
            EmptyUndoBuffer();
            GetCommandsProcessor().Reset();
        }

        if (wasModified) {
            // The modified state changed: notify (this updates the tab title)
            clCommandEvent e(wxEVT_FILE_LOADED);
            e.SetFileName(GetRemotePathOrLocal());
            EventNotifier::Get()->AddPendingEvent(e);
        }
        return;
    }

    wxWindowUpdateLocker locker(GetParent());
    SetReloadingFile(true);
    clEditorStateLocker stateLocker(GetCtrl());

    // Scintilla ignores SetText() on a read-only editor: unlock it for the reload, then lock it again
    const bool readOnly = GetReadOnly();
    SetReadOnly(false);
    SetText(fileContent);
    SetReadOnly(readOnly);
    // clear the modified lines
    m_modifiedLines.clear();

    Colourise(0, wxNOT_FOUND);

    m_modifyTime = GetFileLastModifiedTime();
    SetSavePoint();

    UpdateOptions();
    CallAfter(&clEditor::SetProperties);

    if (!keepUndoHistory) {
        EmptyUndoBuffer();
        GetCommandsProcessor().Reset();
    }

    SetReloadingFile(false);

    // Notify about file-reload
    clCommandEvent e(wxEVT_FILE_LOADED);
    e.SetFileName(GetRemotePathOrLocal());
    EventNotifier::Get()->AddPendingEvent(e);
}

void clEditor::ReloadFromDisk(bool keepUndoHistory)
{
    DoCancelCalltip();
    GetFunctionTip()->Deactivate();

    if (m_fileName.GetFullPath().IsEmpty() == true || !m_fileName.FileExists()) {
        SetEOLMode(GetEOLByOS());
        return;
    }

    if (!IsRemoteFile()) {
        // Read the file from the local disk and update the view.
        wxString text;
        BOM bom;

        wxBusyCursor bc; // io operation tends to be lengthy
        // Read the file we currently support:
        // BOM, Auto-Detect encoding & User defined encoding
        wxFontEncoding encoding = GetFileEncoding();
        if (!ReadFromDisk(text, bom, encoding)) {
            // Keep the text that we have: an empty editor could later be saved over the file
            clWARNING() << "Failed to read file:" << m_fileName << endl;
            m_mgr->SetStatusMessage(
                wxString::Format(_("Could not read '%s'. The old text is kept"), m_fileName.GetFullName()), 5);
            return;
        }
        m_fileBom = bom;
        SetFileEncoding(encoding, text);
        SetDiskText(text);
        UpdateViewContent(text, keepUndoHistory);

    } else {
        // A remote file: read the content in the background. The view is updated
        // when the content arrives (wxEVT_FILE_LOADED is sent after the update).
#if USE_SFTP
        wxString remotePath = GetRemotePath();
        // The update is skipped if the user edits the editor (or another reload is applied) while we read.
        // This is on purpose: we never overwrite newer changes with older disk content.
        auto modificationsCount = GetModificationCount();
        auto OnRead = [remotePath, modificationsCount, keepUndoHistory](clStatusOr<wxString> content) {
            // Once we have the content, update the view with the new content.
            if (!content.ok()) {
                clWARNING() << "Failed to reload file from remote machine." << content.error_message() << endl;
                wxString message;
                message << _("Failed to reload remote file: ") << remotePath << "\n" << content.error_message();
                clMessageBox(message, "CodeLite", wxICON_WARNING | wxCENTRE | wxOK);
                return;
            }

            if (auto* editor = dynamic_cast<clEditor*>(clGetManager()->FindEditor(remotePath)); editor != nullptr) {
                if (editor->GetModificationCount() == modificationsCount) {
                    wxString text = content.value();
                    if (!text.StartsWith(L"\uFEFF")) {
                        editor->m_fileBom.Clear();
                    } else if (!editor->m_fileBom.IsEmpty()) {
                        // Saving writes the mark at the start again
                        text.Remove(0, 1);
                    }
                    editor->UpdateViewContent(text, keepUndoHistory);
                } else
                    clDEBUG() << "Skipped updating the file:" << remotePath
                              << ". File has changed since reload requested" << endl;
            } else {
                clDEBUG() << "Failed to reload file from remote machine. No editor that matches: " << remotePath
                          << endl;
            }
        };
        clSFTPManager::Get().ReadFileWithCallback(remotePath, GetRemoteData()->GetAccountName(), std::move(OnRead));
#endif
    }
}

void clEditor::PreferencesChanged()
{
    m_statusBarFields = 0;
    if (clConfig::Get().Read(kConfigStatusbarShowLine, true)) {
        m_statusBarFields |= kShowLine;
    }
    if (clConfig::Get().Read(kConfigStatusbarShowColumn, true)) {
        m_statusBarFields |= kShowColumn;
    }
    if (clConfig::Get().Read(kConfigStatusbarShowLineCount, false)) {
        m_statusBarFields |= kShowLineCount;
    }
    if (clConfig::Get().Read(kConfigStatusbarShowPosition, false)) {
        m_statusBarFields |= kShowPosition;
    }
    if (clConfig::Get().Read(kConfigStatusbarShowLength, false)) {
        m_statusBarFields |= kShowLen;
    }
    if (clConfig::Get().Read(kConfigStatusbarShowSelectedChars, true)) {
        m_statusBarFields |= kShowSelectedChars;
    }
    if (clConfig::Get().Read(kConfigStatusbarShowSelectedLines, true)) {
        m_statusBarFields |= kShowSelectedLines;
    }
}

void clEditor::NotifyMarkerChanged(int lineNumber)
{
    // Notify about marker changes
    clCommandEvent eventMarker(wxEVT_MARKER_CHANGED);
    eventMarker.SetFileName(FileUtils::RealPath(GetFileName().GetFullPath()));
    if (lineNumber != wxNOT_FOUND) {
        eventMarker.SetLineNumber(lineNumber);
    }
    EventNotifier::Get()->AddPendingEvent(eventMarker);
}

wxString clEditor::GetWordAtPosition(int pos, bool wordCharsOnly)
{
    // Get the partial word that we have
    if (wordCharsOnly) {
        long start = WordStartPosition(pos, true);
        long end = WordEndPosition(pos, true);
        return GetTextRange(start, end);

    } else {
        int start = pos;
        int end = pos;
        int where = pos;
        // find the start pos
        while (true) {
            int p = PositionBefore(where);
            if ((p != wxNOT_FOUND) && IsWordChar(GetCharAt(p))) {
                where = p;
                if (where == 0) {
                    break;
                }
                continue;
            } else {
                break;
            }
        }
        wxSwap(start, where);
        end = WordEndPosition(pos, true);
        return GetTextRange(start, end);
    }
}

int clEditor::GetFirstNonWhitespacePos(bool backward)
{
    int from = GetCurrentPos();
    if (from == wxNOT_FOUND) {
        return wxNOT_FOUND;
    }

    int pos = from;
    if (backward) {
        from = PositionBefore(from);
    } else {
        from = PositionAfter(from);
    }
    while (from != wxNOT_FOUND) {
        wxChar ch = GetCharAt(from);
        switch (ch) {
        case ' ':
        case '\t':
        case '\n':
            return pos;
        default:
            break;
        }

        // Keep the previous location
        pos = from;

        // Move the position
        if (backward) {
            from = PositionBefore(from);
        } else {
            from = PositionAfter(from);
        }
    }
    return pos;
}

#ifdef __WXGTK__
#define MARING_SPACER 15
#else
#define MARING_SPACER 10
#endif

void clEditor::UpdateLineNumberMarginWidth()
{
    int new_width = log10(GetLineCount()) + 1;

    if (m_default_text_width == std::numeric_limits<size_t>::max()) {
        UpdateDefaultTextWidth();
    }

    int size = new_width * m_default_text_width + FromDIP(MARING_SPACER);
    SetMarginWidth(NUMBER_MARGIN_ID, GetOptions()->GetDisplayLineNumbers() ? size : 0);
}

void clEditor::OnZoom(wxStyledTextEvent& event)
{
    event.Skip();
    // When zooming, update the line number margin, and the markers that have the height of the line
    UpdateLineNumberMarginWidth();
    SetupChangesMargin();
    UpdateBulbMargin();
    if (m_zoomProgrammatically) {
        m_zoomProgrammatically = false;
        return;
    }

    // User triggered this zoom
    int curzoom = GetZoom();
    SetGlobalZoomFactor(curzoom);

    auto editors = clMainFrame::Get()->GetMainBook()->GetAllEditors();

    for (auto editor : editors) {
        editor->SetZoomFactor(curzoom);
    }
}

void clEditor::SetupChangesMargin()
{
    const bool show = clConfig::Get().Read(kConfigGitChangeMarkers, true);
    SetChangesMarginGrown(false);
    clChangeMarkers::SetupMargin(this, CHANGES_MARGIN_ID, show ? FromDIP(CHANGES_MARGIN_WIDTH) : 0);
}

void clEditor::DoToggleFold(int line, const wxString& textTag)
{
    ToggleFoldShowText(line, GetOptions()->GetUnderlineFoldLine() ? wxString() : textTag);
}

size_t clEditor::GetEditorTextRaw(std::string& text)
{
    text.clear();
    wxCharBuffer cb = GetTextRaw();
    if (cb.length()) {
        text.reserve(cb.length() + 1);
        text.append(cb.data());
    }
    return text.length();
}

wxString clEditor::GetRemotePathOrLocal() const
{
    if (IsRemoteFile()) {
        return GetRemotePath();
    } else {
        return FileUtils::RealPath(GetFileName().GetFullPath());
    }
}

wxString clEditor::GetRemotePath() const
{
    if (IsRemoteFile()) {
        return GetRemoteData()->GetRemotePath();
    }
    return wxEmptyString;
}

bool clEditor::IsRemoteFile() const { return GetRemoteData() != nullptr; }

SFTPClientData* clEditor::GetRemoteData() const
{
    auto cd = IEditor::GetClientData("sftp");
    if (cd) {
        return reinterpret_cast<SFTPClientData*>(cd);
    }
    return nullptr;
}

void clEditor::SetSemanticTokens(const wxString& classes,
                                 const wxString& variables,
                                 const wxString& methods,
                                 const wxString& others)
{
    wxString flatStrClasses = classes;
    wxString flatStrLocals = variables;
    wxString flatStrOthers = others;
    wxString flatStrMethods = methods;

    flatStrClasses.Trim().Trim(false);
    flatStrLocals.Trim().Trim(false);
    flatStrOthers.Trim().Trim(false);
    flatStrMethods.Trim().Trim(false);

    // Optimization: skip expensive Colourise call if keywords haven't changed
    if (flatStrClasses == GetKeywordClasses() && flatStrLocals == GetKeywordLocals() &&
        flatStrMethods == GetKeywordMethods() && flatStrOthers == GetKeywordOthers()) {
        return;
    }

    __PERF_IF_ENABLED(BlockTimer timer{"SetSemanticTokens"})

    // locate the lexer
    auto lexer = ColoursAndFontsManager::Get().GetLexerForFile(FileUtils::RealPath(GetFileName().GetFullPath()));
    CHECK_PTR_RET(lexer);

    SetKeywordLocals(flatStrLocals);
    SetKeywordOthers(flatStrOthers);
    SetKeywordMethods(flatStrMethods);
    SetKeywordClasses(flatStrClasses);

    if (lexer->GetWordSet(LexerConf::WS_CLASS).is_ok()) {
        LOG_IF_DEBUG { clDEBUG1() << "Setting semantic tokens:" << endl; }
        lexer->ApplyWordSet(this, LexerConf::WS_CLASS, flatStrClasses);
        lexer->ApplyWordSet(this, LexerConf::WS_FUNCTIONS, flatStrMethods);
        lexer->ApplyWordSet(this, LexerConf::WS_VARIABLES, flatStrLocals);
        lexer->ApplyWordSet(this, LexerConf::WS_OTHERS, flatStrOthers);

    } else {
        LOG_IF_DEBUG { clDEBUG1() << "Setting semantic tokens (default):" << endl; }

        int keywords_class = wxNOT_FOUND;
        int keywords_variables = wxNOT_FOUND;

        switch (GetLexerId()) {
        case wxSTC_LEX_CPP:
            keywords_class = 1;
            keywords_variables = 3;
            break;

        case wxSTC_LEX_RUST:
            keywords_class = 3;
            keywords_variables = 4;
            break;

        case wxSTC_LEX_PYTHON:
            keywords_variables = 1;
            break;
        default:
            break;
        }
        if (!flatStrClasses.empty() && keywords_class != wxNOT_FOUND) {
            SetKeyWords(keywords_class, flatStrClasses);
            SetKeywordClasses(flatStrClasses);
        }

        if (!flatStrLocals.empty() && keywords_variables != wxNOT_FOUND) {
            SetKeyWords(keywords_variables, flatStrLocals);
            SetKeywordLocals(flatStrLocals);
        }
    }
    Colourise(0, wxSTC_INVALID_POSITION);
}

int clEditor::GetColumnInChars(int pos)
{
    int line = LineFromPosition(pos);
    int line_start_pos = PositionFromLine(line);
    // The language server protocol counts UTF-16 code units: an emoji counts as 2
    return CountCodeUnits(line_start_pos, pos);
}

void clEditor::SetZoomFactor(int zoom_factor)
{
    int curzoom = GetZoom();
    if (curzoom == zoom_factor) {
        return;
    }
    m_zoomProgrammatically = true;
    SetZoom(zoom_factor);
}

// ----------------------------------
// SelectionInfo
// ----------------------------------
struct SelectorSorter {
    bool operator()(const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first < b.first; }
};

void clEditor::SelectionInfo::Sort() { std::sort(this->selections.begin(), this->selections.end(), SelectorSorter()); }

void clEditor::DoSetCaretAt(long pos) { clEditor::DoSetCaretAt(this, pos); }

bool clEditor::HasBreakpointMarker(int line_number)
{
    int markers_bit_mask = MarkerGet(line_number);
    int mask = (1 << smt_breakpoint);
    return markers_bit_mask & mask;
}

size_t clEditor::GetBreakpointMarkers(std::vector<int>* lines)
{
    int mask = (1 << smt_breakpoint);
    int line = MarkerNext(0, mask);
    while (line != wxNOT_FOUND) {
        lines->push_back(line);
        line = MarkerNext(line + 1, mask);
    }
    return lines->size();
}

void clEditor::DeleteBreakpointMarkers(int line_number)
{
    // get a list of lines to work on
    std::vector<int> lines;
    if (line_number == wxNOT_FOUND) {
        GetBreakpointMarkers(&lines);
    } else {
        lines.push_back(line_number);
    }

    for (int line : lines) {
        MarkerDelete(line, smt_breakpoint);
    }
    m_breakpoints_tooltips.clear();
}

void clEditor::SetBreakpointMarker(int line_number, const wxString& tooltip)
{
    if (HasBreakpointMarker(line_number)) {
        m_breakpoints_tooltips.erase(line_number);
        m_breakpoints_tooltips.insert({line_number, tooltip});
        return;
    }

    MarkerAdd(line_number, smt_breakpoint);
    m_breakpoints_tooltips.insert({line_number, tooltip});
}

void clEditor::OnColoursAndFontsUpdated(clCommandEvent& event)
{
    event.Skip();
    UpdateDefaultTextWidth();

    // Clear the keywords - this ensures that we pass the optimization check at the start
    // of the method "SetSemanticTokens" on the next call.
    SetKeywordClasses(wxEmptyString);
    SetKeywordLocals(wxEmptyString);
    SetKeywordMethods(wxEmptyString);
    SetKeywordOthers(wxEmptyString);
}

void clEditor::UpdateDefaultTextWidth() { m_default_text_width = TextWidth(wxSTC_STYLE_LINENUMBER, "X"); }

void clEditor::OnIdle(wxIdleEvent& event)
{
    if (!IsShown()) {
        return;
    }

    event.Skip();

    if (!m_event_throttler.CanHandle()) {
        return;
    }

    // Optimization: do we need to update anything here?
    long current_pos = GetCurrentPosition();
    if (m_lastIdlePosition == current_pos) {
        // same position as last update, nothing to be done here
        return;
    }
    m_lastIdlePosition = current_pos;
    GetContext()->ProcessIdleActions();
}

void clEditor::ClearModifiedLines()
{
    // clear all modified lines
    m_clearModifiedLines = true;
}

void clEditor::OnFileDeleted(clFileSystemEvent& event) { event.Skip(); }

void clEditor::OnFileNotFound(clFileSystemEvent& event)
{
    event.Skip();
    if (!IsRemoteFile()) {
        // Many programs replace a file by deleting it and creating it again: wait a moment
        m_missingFileTimer.StartOnce(1000);
    }
}

void clEditor::OnMissingFileTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (m_missingOnDisk || m_modifyTime == 0 || m_fileName.FileExists()) {
        return;
    }
    m_missingOnDisk = true;
    clMainFrame::Get()->GetMainBook()->SetPageTitle(this, GetFileName(), true);
    if (clMainFrame::Get()->GetMainBook()->GetActiveEditor() == this) {
        DoUpdateTLWTitle(false);
    }
    m_mgr->SetStatusMessage(
        wxString::Format(_("'%s' was deleted on the disk. Save to create it again"), m_fileName.GetFullName()), 5);
}

bool clEditor::IsChangedOnDisk() const
{
    if (IsRemoteFile() || m_modifyTime == 0 || !m_fileName.FileExists() || GetFileLastModifiedTime() == m_modifyTime) {
        return false;
    }

    // The time can change without a change of the content, for example after "git stash"
    wxString text;
    BOM bom;
    wxFontEncoding encoding = GetFileEncoding();
    if (!ReadFromDisk(text, bom, encoding)) {
        return true;
    }
    return HashOf(text) != m_diskTextHash && text != const_cast<clEditor*>(this)->GetText();
}

void clEditor::OnFileModifiedExternally(clFileSystemEvent& event)
{
    event.Skip();
    if (m_missingOnDisk) {
        // It is back
        m_missingOnDisk = false;
        clMainFrame::Get()->GetMainBook()->SetPageTitle(this, GetFileName(), GetModify());
        if (clMainFrame::Get()->GetMainBook()->GetActiveEditor() == this) {
            DoUpdateTLWTitle(false);
        }
    }

    if (GetModify() && !IsRemoteFile()) {
        // There are unsaved changes here: MainBook tells the user that Ctrl+Z brings them back
        clMainFrame::Get()->GetMainBook()->CallAfter(&MainBook::ReloadExternallyModified);
        return;
    }
    ReloadFromDisk(true); // keep file history
}

void clEditor::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    m_lastIdlePosition = wxNOT_FOUND; // reset the idle position
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    if (editor->GetCtrl() != this) {
        return;
    }

    // Update line numbers drawings
    UpdateLineNumberMarginWidth();
    UpdateLineNumbers(true);
}

void clEditor::NotifyTextUpdated()
{
    // Use CallAfter
    CallAfter(&clEditor::DrawLineNumbers, true);
}

void clEditor::DrawLineNumbers(bool force)
{
    UpdateLineNumberMarginWidth();
    UpdateLineNumbers(force);
}

void clEditor::DoClearBraceHighlight()
{
    if (m_hasBraceHighlight) {
        m_hasBraceHighlight = false;
        wxStyledTextCtrl::BraceHighlight(wxSTC_INVALID_POSITION, wxSTC_INVALID_POSITION);
        wxStyledTextCtrl::SetHighlightGuide(0); // clear any indent lines highlight
    }
}

void clEditor::DoBraceMatching()
{
    if (!m_hightlightMatchedBraces || HasSelection()) {
        DoClearBraceHighlight();
        return;
    }

    long current_position = GetCurrentPosition();
    if (m_context->IsCommentOrString(PositionBefore(current_position))) {
        DoClearBraceHighlight();
        return;
    }

    int ch = SafeGetChar(current_position);
    static std::vector<int> braces = {'<', '>', '{', '}', '(', ')', '[', ']'};
    auto found = std::find_if(braces.begin(), braces.end(), [ch](const char c) { return c == ch; });
    if (found == braces.end()) {
        current_position = PositionBefore(current_position);
        ch = SafeGetChar(current_position);
        found = std::find_if(braces.begin(), braces.end(), [ch](const char c) { return c == ch; });
        if (found == braces.end()) {
            DoClearBraceHighlight();
            return;
        }
    }

    BraceMatch(current_position);
}
