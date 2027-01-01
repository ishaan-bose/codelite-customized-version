//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : frame.h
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
#pragma once

#include "AsyncProcess/ZombieReaperPOSIX.h"
#include "EnvironmentVariablesDlg.h"
#include "Notebook.h"
#include "NotebookNavigationDlg.h"
#include "SecondarySideBar.hpp"
#include "UIHangDetector.hpp"
#include "WindowLayoutGuard.hpp"
#include "clCaptionBar.hpp"
#include "clDockingManager.h"
#include "clInfoBar.h"
#include "clNewProjectDlg.hpp"
#include "clStatusBar.h"
#include "clToolBar.h"
#include "clUnsavedBackup.hpp"
#include "cl_aui_tool_stickness.h"
#include "cl_command_event.h"
#include "cl_editor.h"
#include "cl_process.h"
#include "debuggerpane.h"
#include "event_notifier.h"
#include "generalinfo.h"
#include "macros.h"
#include "mainbook.h"
#include "output_pane.h"
#include "tags_options_dlg.h"
#include "wxCustomControls.hpp"

#include <functional>
#include <set>
#include <wx/aui/aui.h>
#include <wx/choice.h>
#include <wx/cmndata.h>
#include <wx/combobox.h>
#include <wx/dcbuffer.h>
#include <wx/frame.h>
#include <wx/html/htmlwin.h>
#include <wx/infobar.h>
#include <wx/minifram.h>
#include <wx/process.h>
#include <wx/splash.h>
#include <wx/timer.h>

// forward decls
class OnSysColoursChanged;
class DebuggerToolBar;
class RunDebugManager;
class MissingLibraries;
class PaletteSettings;
class WebUpdateJob;
class CodeLiteApp;
class clSingleInstanceThread;
class wxCustomStatusBar;
class TagEntry;
class SideBar;
class wxToolBar;
class OpenWindowsPanel;
class WorkspaceTab;
class FileExplorer;
class OutputTabWindow;
class DockablePaneMenuManager;
class MyMenuBar;

//--------------------------------
// Helper class
//--------------------------------
extern const wxEventType wxEVT_LOAD_PERSPECTIVE;
extern const wxEventType wxEVT_REFRESH_PERSPECTIVE_MENU;
extern const wxEventType wxEVT_ACTIVATE_EDITOR;

struct StartPageData {
    wxString name;
    wxString file_path;
    wxString action;
};

/// The title of the main window, when the user did not choose another one
inline const char* const kFrameTitleDefaultPattern = "$filename - $project - CodeLite";


class clMainFrame : public wxFrame
{
public:
    /// Build the open Rust project with one of the commands of clCargoProject: "tests" or "clippy"
    void StartCargoCommand(const wxString& command);
    /// Close the open project, and open this folder instead
    void OpenProject(const wxString& path);
    /// Build this test, and start it in the debugger
    void DebugRustTest(const wxString& filename, const wxString& test);

    static bool m_initCompleted;

    void Raise() override;

    static clMainFrame* Get();
    static void Initialize(bool loadLastSession);

    wxPanel* GetMainPanel() const { return m_mainPanel; }

    clInfoBar* GetMessageBar() { return m_infoBar; }

    /**
     * @brief return the menu bar
     * @return
     */
    wxMenuBar* GetMainMenuBar() const { return m_mainMenuBar; }

    /// Open the "Settings" window. If `option` is not empty: at this option of this page
    void ShowSettings(const wxString& page = wxEmptyString, const wxString& option = wxEmptyString);

    /**
     * @brief goto anything..
     */
    void OnGotoAnything(wxCommandEvent& e);

    /**
     * @brief main book page navigation
     */
    void OnMainBookNavigating(wxCommandEvent& e);

    /**
     * @brief move the active tab right or left
     */
    void OnMainBookMovePage(wxCommandEvent& e);

    /**
     * @brief Return CodeLite App object
     */
    CodeLiteApp* GetTheApp();

    /**
     * @brief return the status bar
     */
    clStatusBar* GetStatusBar() { return m_statusBar; }

    /**
     * @brief update the parser (code completion) search paths using the
     * default compiler as the input provider
     */
    void UpdateParserSearchPathsFromDefaultCompiler();

    DockablePaneMenuManager* GetDockablePaneMenuManager() { return m_DPmenuMgr; }
    //--------------------- debugger --------------------------------
    //---------------------------------------------------------------

    /**
     * \brief update various AUI parameters like Output Pane View caption visible and other
     */
    void UpdateAUI();

    /**
     * @brief set the AUI manager flags as dictated from the configuration
     */
    void SetAUIManagerFlags();

    /**
     * @brief update the environment status message:
     * which displays to the user the current environment set used + the active builder
     */
    void SelectBestEnvSet();

    ~clMainFrame() override;
    /**
     * @brief set frame option flag
     * @param set
     * @param flag
     */
    void SetFrameFlag(bool set, int flag);

    /**
     * @brief return the current tags options data
     * @return
     */
    TagsOptionsData& GetTagsOptions() { return m_tagsOptionsData; }

    /**
     * @brief return true if the word under the caret should be highlighted
     * @return
     */
    bool GetHighlightWord() { return m_highlightWord; }

    /**
     * @brief
     * @param editor
     */
    void SetFrameTitle(clEditor* editor);

    MainBook* GetMainBook() const { return m_mainBook; }

    /**
     * @return the output pane (the bottom pane)
     */
    OutputPane* GetOutputPane() { return m_outputPane; }

    /**
     * return the debugger pane
     * @return
     */
    DebuggerPane* GetDebuggerPane() { return m_debuggerPane; }

    /**
     * @return the workspace pane (the one that contained the Symbol view & class view)
     */
    SideBar* GetWorkspacePane() { return m_sidebar; }

    /**
     * @return the workspace pane (the one that contained the Symbol view & class view)
     */
    SecondarySideBar* GetSecondarySideBar() { return m_secondary_sidebar; }

    /**
     * return the workspace tab pane
     */
    WorkspaceTab* GetWorkspaceTab();

    /**
     * return the file explorer pane
     */
    FileExplorer* GetFileExplorer();

    /**
     * @return return AUI docking manager
     */
    clDockingManager& GetDockingManager() { return m_mgr; }

    /// Open files as tabs and folders in the Explorer. Used for everything that is dropped on the window
    void OpenPaths(const wxArrayString& paths);

    wxAuiManager* GetDockingManagerPtr() { return &m_mgr; }

    /**
     * Load session into LE
     */
    void LoadSession(const wxString& sessionName);

    /**
     * Compelete the main frame initialization
     * this method is called immediately after the
     * main frame construction is over.
     */
    void CompleteInitialization();

    void RegisterDockWindow(int menuItemId, const wxString& name, std::function<void()> on_show_callback = nullptr);

    const GeneralInfo& GetFrameGeneralInfo() const { return m_frameGeneralInfo; }

    void OnSingleInstanceOpenFiles(clCommandEvent& e);
    void OnSingleInstanceRaise(clCommandEvent& e);

    /**
     * @brief build the given project
     * @param projectName
     */
    void BuildProject(const wxString& projectName);

    /**
     * @brief rebuild the given project
     * @param projectName
     */
    void RebuildProject(const wxString& projectName);

    /**
     * @brief execute a built program without attaching a debugger
     * @param promptToBuild
     */
    void ExecuteNoDebug(bool promptToBuild);

    /**
     * @brief handle custom build targets events
     */
    void OnBuildCustomTarget(wxCommandEvent& event);

    /**
     * @brief save the current IDE layout and session
     */
    bool SaveLayoutAndSession();

    /**
     * @brief save settings (such as whether to show the splashscreen) which should be saved
     * regardless of whether SaveLayoutAndSession is called
     */
    void SaveGeneralSettings();

    /**
     * @brief create the recently-opened-workspaces menu
     */
    void CreateRecentlyOpenedWorkspacesMenu();
    void DoSuggestRestart();

    void Bootstrap();

#ifdef __WXGTK__
    bool GetIsWaylandSession() const { return m_isWaylandSession; }
#endif

    void ViewPane(const wxString& paneName, bool checked);
    void ShowOrHideCaptions();
    clToolBarGeneric* GetPluginsToolBar() const { return m_pluginsToolbar; }

    template <typename ToolBar>
    void ShowBuildMenu(ToolBar* toolbar, wxWindowID buttonID)
    {
        CHECK_PTR_RET(toolbar);
        wxMenu menu;

        // let the plugins build a different menu
        clContextMenuEvent evt{wxEVT_BUILD_CUSTOM_TARGETS_MENU_SHOWING};
        evt.SetEventObject(toolbar);
        evt.SetMenu(&menu);
        if (!EventNotifier::Get()->ProcessEvent(evt)) {
            DoCreateBuildDropDownMenu(&menu);
        }

        // show the menu
        if constexpr (std::is_same_v<ToolBar, clToolBar>) {
            toolbar->ShowMenuForButton(buttonID, &menu);
        } else if constexpr (std::is_same_v<ToolBar, wxAuiToolBar>) {
            auto tb = static_cast<wxAuiToolBar*>(toolbar);
            clAuiToolStickness stickness{tb, buttonID};
            // line up our menu with the button
            wxRect rect = tb->GetToolRect(buttonID);
            wxPoint pt = tb->ClientToScreen(rect.GetBottomLeft());
            pt = ScreenToClient(pt);

            PopupMenu(&menu, pt);
        } else {
            // assume wxToolBar
            PopupMenu(&menu);
        }
    }

protected:
    bool IsEditorEvent(wxEvent& event);
    void DoSysColoursChanged();
    void DoCreateBuildDropDownMenu(wxMenu* menu);
    void DoShowToolbars(bool show, bool update = true);
    void InitializeLogo();
    void DoShowMenuBar(bool show);
    void OnSysColoursChanged(clCommandEvent& event);
    void OnBitmapsUpdated(clCommandEvent& event);
    void RestoreFrameSizeAndPosition();
    void UpdateMainToolbarOrientation(int newOrientation);
    void ShowNavDialog();

    //----------------------------------------------------
    // event handlers
    //----------------------------------------------------
    void OnInfobarButton(wxCommandEvent& event);
    void OnDebugStarted(clDebugEvent& event);
    void OnDebugEnded(clDebugEvent& event);

    void OnRestoreDefaultLayout(wxCommandEvent& e);
    void OnIdle(wxIdleEvent& e);
    void OnBuildEnded(clBuildEvent& event);
    void OnQuit(wxCommandEvent& WXUNUSED(event));
    void OnClose(wxCloseEvent& event);
    void OnCustomiseToolbar(wxCommandEvent& event);
    void OnSave(wxCommandEvent& event);
    void OnDuplicateTab(wxCommandEvent& event);
    void OnFileSaveUI(wxUpdateUIEvent& event);
    void OnSaveAs(wxCommandEvent& event);
    void OnFileReload(wxCommandEvent& event);
    void OnNativeTBUnRedoDropdown(wxCommandEvent& event);
    void OnTBUnRedo(wxCommandEvent& event);
    void OnTBUnRedoMenu(wxCommandEvent& event);
    void OnCodeComplete(wxCommandEvent& event);
    void OnWordComplete(wxCommandEvent& event);
    void OnCompleteWordRefreshList(wxCommandEvent& event);
    void OnFunctionCalltip(wxCommandEvent& event);
    void OnAbout(wxCommandEvent& event);
    void OnReportIssue(wxCommandEvent& event);
    void OnCheckForUpdate(wxCommandEvent& e);
    void OnResetCodeLite(wxCommandEvent& e);
    void OnAddLibrary(wxCommandEvent& e);
    void OnRunSetupWizard(wxCommandEvent& e);
    void OnFileNew(wxCommandEvent& event);
    void OnFileOpen(wxCommandEvent& event);
    void OnPathsDropped(clCommandEvent& event);
    void OnFileOpenFolder(wxCommandEvent& event);
    void OnFileClose(wxCommandEvent& event);
    void OnFileCloseUI(wxUpdateUIEvent& event);
    void OnFileSaveAll(wxCommandEvent& event);
    void OnFileExistUpdateUI(wxUpdateUIEvent& event);
    void OnCopyFilePathRelativeToWorkspaceUI(wxUpdateUIEvent& event);
    void OnFileSaveAllUI(wxUpdateUIEvent& event);
    void OnCompleteWordUpdateUI(wxUpdateUIEvent& event);
    void OnFunctionCalltipUI(wxUpdateUIEvent& event);
    void OnIncrementalSearch(wxCommandEvent& event);
    void OnIncrementalReplace(wxCommandEvent& event);
    void OnIncrementalSearchUI(wxUpdateUIEvent& event);
    void OnPrint(wxCommandEvent& event);
    void OnPageSetup(wxCommandEvent& event);
    void OnRecentWorkspaceUI(wxUpdateUIEvent& e);
    void OnViewOptions(wxCommandEvent& event);
    void OnToggleMainTBars(wxCommandEvent& event);
    void OnTogglePluginTBars(wxCommandEvent& event);
    void OnToggleMinimalView(wxCommandEvent& event);
    void OnToggleMinimalViewUI(wxUpdateUIEvent& event);
    void OnShowStatusBar(wxCommandEvent& event);
    void OnShowStatusBarUI(wxUpdateUIEvent& event);
    void OnShowMiniMap(wxCommandEvent& event);
    void OnShowMiniMapUI(wxUpdateUIEvent& event);
    void OnShowToolbar(wxCommandEvent& event);
    void OnShowToolbarUI(wxUpdateUIEvent& event);
    void OnShowMenuBar(wxCommandEvent& event);
    void OnShowMenuBarUI(wxUpdateUIEvent& event);
    void OnShowTabBar(wxCommandEvent& event);
    void OnShowTabBarUI(wxUpdateUIEvent& event);
    void OnProjectNewWorkspace(wxCommandEvent& event);
    void OnNewCppProject(wxCommandEvent& event);
    void OnNewRustProject(wxCommandEvent& event);
    void OnNewPythonProject(wxCommandEvent& event);
    void OnRunAllTestsUI(wxUpdateUIEvent& event);
    /// Of the project that was just made: m_newPythonProject
    void CreatePythonEnvironment();
    wxString m_newPythonProject;
    void OnSetupRust(wxCommandEvent& event);
    void OnSetupPython(wxCommandEvent& event);
    void OnSetupComputer(wxCommandEvent& event);
    void OnRunAllTests(wxCommandEvent& event);
    void OnCheckWithClippy(wxCommandEvent& event);
    void OnCargoCommandUI(wxUpdateUIEvent& event);
    void OnSetupXmake(wxCommandEvent& event);
    void ShowNewProjectWindow(clNewProjectDlg::Type type);
    /// Open this folder as the project. Asks first when another one is open
    void OpenProjectFolder(const wxString& path);
    /// Build the open Xmake project, and start the program when there are no errors. False: there is no such project
    bool BuildAndStartProject(bool debug);
    void OnBuildNotStarted(clBuildEvent& event);
    void OnProjectNewProject(wxCommandEvent& event);
    void OnReloadWorkspace(wxCommandEvent& event);
    void OnReloadWorkspaceUI(wxUpdateUIEvent& event);
    void OnSwitchWorkspace(wxCommandEvent& event);
    void OnSwitchWorkspaceUI(wxUpdateUIEvent& event);
    void OnNewWorkspaceUI(wxUpdateUIEvent& event);
    void OnCloseWorkspace(wxCommandEvent& event);
    void OnProjectAddProject(wxCommandEvent& event);
    void OnReconcileProject(wxCommandEvent& event);
    void OnWorkspaceOpen(wxUpdateUIEvent& event);
    void OnNewProjectUI(wxUpdateUIEvent& event);
    void OnAddEnvironmentVariable(wxCommandEvent& event);
    void OnAdvanceSettings(wxCommandEvent& event);
    void OnCtagsOptions(wxCommandEvent& event);
    void OnEditLuaScript(wxCommandEvent& event);
    void OnBuildProject(wxCommandEvent& event);
    void OnBuildProjectOnly(wxCommandEvent& event);
    void OnShowBuildMenu(wxCommandEvent& e);
    void OnBuildAndRunProject(wxCommandEvent& event);
    void OnRebuildProject(wxCommandEvent& event);
    void OnBuildProjectUI(wxUpdateUIEvent& event);
    void OnStopBuild(wxCommandEvent& event);
    void OnStopBuildUI(wxUpdateUIEvent& event);
    void OnStopExecutedProgram(wxCommandEvent& event);
    void OnStopExecutedProgramUI(wxUpdateUIEvent& event);
    void OnCleanProject(wxCommandEvent& event);
    void OnCleanProjectOnly(wxCommandEvent& event);
    void OnCleanProjectUI(wxUpdateUIEvent& event);
    void OnExecuteNoDebug(wxCommandEvent& event);
    void OnExecuteNoDebugUI(wxUpdateUIEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnFileCloseAll(wxCommandEvent& event);
    void OnQuickOutline(wxCommandEvent& event);
    void OnImportMSVS(wxCommandEvent& e);
    void OnDebugAttach(wxCommandEvent& event);
    void OnCopyFileFullPath(wxCommandEvent& event);
    void OnCopyFilePathRelativeToWorkspace(wxCommandEvent& event);
    void OnCopyFolder(wxCommandEvent& event);
    void OnCopyFileFullName(wxCommandEvent& event);
    void OnHighlightWord(wxCommandEvent& event);
    void OnHighlightWordUI(wxUpdateUIEvent& event);
    void OnShowNavBar(wxCommandEvent& e);
    void OnShowNavBarUI(wxUpdateUIEvent& e);
    void OnOpenShell(wxCommandEvent& e);
    void OnOpenFileExplorerFromFilePath(wxCommandEvent& e);
    void OnDetachEditor(wxCommandEvent& e);
    void OnMarkEditorReadonly(wxCommandEvent& e);
    void OnMarkEditorReadonlyUI(wxUpdateUIEvent& e);
    void OnDetachEditorUI(wxUpdateUIEvent& e);
    void OnQuickDebug(wxCommandEvent& e);
    void OnStartQuickDebug(clDebugEvent& e);
    void OnQuickDebugUI(wxUpdateUIEvent& e);
    void OnDebugCoreDump(wxCommandEvent& e);
    void OnNextFiFMatch(wxCommandEvent& e);
    void OnPreviousFiFMatch(wxCommandEvent& e);
    void OnNextFiFMatchUI(wxUpdateUIEvent& e);
    void OnPreviousFiFMatchUI(wxUpdateUIEvent& e);
    void OnGrepWord(wxCommandEvent& e);
    void OnGrepWordUI(wxUpdateUIEvent& e);
    void OnWebSearchSelection(wxCommandEvent& e);
    void OnWebSearchSelectionUI(wxUpdateUIEvent& e);
    void OnThemeChanged(wxCommandEvent& e);
    void OnEnvironmentVariablesModified(clCommandEvent& e);

    void OnRecentFile(wxCommandEvent& event);
    void OnRecentWorkspace(wxCommandEvent& event);
    void OnBackwardForward(wxCommandEvent& event);
    void OnBackwardForwardUI(wxUpdateUIEvent& event);

    void OnShowDebuggerWindow(wxCommandEvent& e);
    void OnShowDebuggerWindowUI(wxUpdateUIEvent& e);
    void OnDebug(wxCommandEvent& e);
    void StartDebugger();
    void OnDebugUI(wxUpdateUIEvent& e);
    void OnDebugRestart(wxCommandEvent& e);
    void OnDebugRestartUI(wxUpdateUIEvent& e);
    void OnDebugStop(wxCommandEvent& e);
    void OnDebugStopUI(wxUpdateUIEvent& e);
    void OnDebugManageBreakpointsUI(wxUpdateUIEvent& e);
    void OnDebugCmd(wxCommandEvent& e);
    void OnToggleReverseDebugging(wxCommandEvent& e);
    void OnToggleReverseDebuggingRecording(wxCommandEvent& e);
    void OnToggleReverseDebuggingUI(wxUpdateUIEvent& e);
    void OnToggleReverseDebuggingRecordingUI(wxUpdateUIEvent& e);
    void OnDebugCmdUI(wxUpdateUIEvent& e);

    void OnDebugRunToCursor(wxCommandEvent& e);
    void OnDebugJumpToCursor(wxCommandEvent& e);

    // Special UI handlers for debugger events
    void OnDebugStepInstUI(wxUpdateUIEvent& e);
    void OnDebugJumpToCursorUI(wxUpdateUIEvent& e);
    void OnDebugRunToCursorUI(wxUpdateUIEvent& e);
    void OnDebugInterruptUI(wxUpdateUIEvent& e);
    void OnDebugShowCursorUI(wxUpdateUIEvent& e);

    void OnDebuggerSettings(wxCommandEvent& e);
    void OnLinkClicked(wxHtmlLinkEvent& e);
    void OnLoadSession(wxCommandEvent& e);
    void OnAppActivated(wxActivateEvent& event);
    void OnChildFocus(wxChildFocusEvent& event);
    void OnReloadExternallModified(wxCommandEvent& e);
    void OnReloadExternallModifiedNoPrompt(wxCommandEvent& e);
    void OnCompileFile(wxCommandEvent& e);
    void OnCompileFileProject(wxCommandEvent& e);
    void OnCompileFileUI(wxUpdateUIEvent& e);
    void OnCloseAllButThis(wxCommandEvent& e);
    void OnCloseTabsToTheRight(wxCommandEvent& e);
    void OnWorkspaceMenuUI(wxUpdateUIEvent& e);
    void OnBuildWorkspace(wxCommandEvent& e);
    void OnBuildWorkspaceUI(wxUpdateUIEvent& e);
    void OnCleanWorkspace(wxCommandEvent& e);
    void OnCleanWorkspaceUI(wxUpdateUIEvent& e);
    void OnReBuildWorkspace(wxCommandEvent& e);
    void OnReBuildWorkspaceUI(wxUpdateUIEvent& e);

    // EOL
    void OnConvertEol(wxCommandEvent& e);
    void OnViewDisplayEOL(wxCommandEvent& e);
    void OnViewWordWrap(wxCommandEvent& e);
    void OnViewWordWrapUI(wxUpdateUIEvent& e);
    void OnViewDisplayEOL_UI(wxUpdateUIEvent& e);

    // Docking windows events
    void OnDockablePaneClosed(wxAuiManagerEvent& e);
    void OnViewPane(wxCommandEvent& event);
    void OnViewPaneUI(wxUpdateUIEvent& event);
    void OnDetachWorkspaceViewTab(wxCommandEvent& e);
    void OnHideWorkspaceViewTab(wxCommandEvent& e);
    void OnHideOutputViewTab(wxCommandEvent& e);
    void OnDetachDebuggerViewTab(wxCommandEvent& e);
    void OnNewDetachedPane(wxCommandEvent& e);
    void OnDestroyDetachedPane(wxCommandEvent& e);

    void OnManagePlugins(wxCommandEvent& e);
    void OnCppContextMenu(wxCommandEvent& e);
    void OnCppContextMenuUI(wxUpdateUIEvent& e);

    void OnConfigureAccelerators(wxCommandEvent& e);
    void OnStartPageEvent(wxCommandEvent& e);
    void OnNewVersionAvailable(wxCommandEvent& e);
    void OnVersionCheckError(wxCommandEvent& e);
    void OnGotoCodeLiteDownloadPage(wxCommandEvent& e);
    void OnBatchBuild(wxCommandEvent& e);
    void OnBatchBuildUI(wxUpdateUIEvent& e);
    void OnSyntaxHighlight(wxCommandEvent& e);
    void OnShowWhitespaceUI(wxUpdateUIEvent& e);
    void OnShowWhitespace(wxCommandEvent& e);
    void OnNextTab(wxCommandEvent& e);
    void OnPrevTab(wxCommandEvent& e);
    void OnNextPrevTab_UI(wxUpdateUIEvent& e);
    void OnShowFullScreen(wxCommandEvent& e);
    void OnShowBuiltInTerminal(wxCommandEvent& e);
    void OnFindResourceXXX(wxCommandEvent& e);
    void OnFindWorkspaceSymbol(wxCommandEvent& e);
    void OnReplaceInFiles(wxCommandEvent& e);
    void OnReopenClosedTab(wxCommandEvent& e);
    void OnReopenClosedTabUI(wxUpdateUIEvent& e);
    void OnPinTab(wxCommandEvent& e);
    void OnPinTabUI(wxUpdateUIEvent& e);
    void OnKeepTabOpen(wxCommandEvent& e);
    void OnKeepTabOpenUI(wxUpdateUIEvent& e);
    void OnSplitEditor(wxCommandEvent& e);
    void OnSplitEditorUI(wxUpdateUIEvent& e);
    void OnOpenRecent(wxCommandEvent& e);
    void OnShowExplorerView(wxCommandEvent& e);
    void OnShowSearchView(wxCommandEvent& e);
    /// Show the "Refactor" or the "Generate" sub-menu of the "Code" menu near the caret
    void OnShowCodeMenu(wxCommandEvent& e);
    void OnKeyboardShortcutsUpdated(clCommandEvent& e);
    /// Show the keyboard shortcuts in the tooltips of the main toolbar
    void UpdateToolbarTooltips();
    void OnShowActiveProjectSettings(wxCommandEvent& e);
    void OnShowActiveProjectSettingsUI(wxUpdateUIEvent& e);
    void OnWorkspaceSettings(wxCommandEvent& e);
    void OnWorkspaceEditorPreferences(wxCommandEvent& e);
    void OnSetActivePoject(wxCommandEvent& e);
    void OnSetActivePojectUI(wxUpdateUIEvent& e);

    void OnMainToolBarHide(wxCommandEvent& event);
    void OnMainToolBarHideUI(wxUpdateUIEvent& event);
    void OnMainToolBarPlaceTop(wxCommandEvent& event);
    void OnMainToolBarPlaceTopUI(wxUpdateUIEvent& event);
    void OnMainToolBarPlaceBottom(wxCommandEvent& event);
    void OnMainToolBarPlaceBottomUI(wxUpdateUIEvent& event);
    void OnMainToolBarPlaceLeft(wxCommandEvent& event);
    void OnMainToolBarPlaceLeftUI(wxUpdateUIEvent& event);
    void OnMainToolBarPlaceRight(wxCommandEvent& event);
    void OnMainToolBarPlaceRightUI(wxUpdateUIEvent& event);

    // Misc
    void OnActivateEditor(wxCommandEvent& e);
    void OnActiveEditorChanged(wxCommandEvent& e);
    void OnWorkspaceLoaded(clWorkspaceEvent& e);
    void OnWorkspaceClosed(clWorkspaceEvent& e);
    void OnChangeActiveBookmarkType(wxCommandEvent& e);
    void OnSettingsChanged(wxCommandEvent& e);
    void OnEditMenuOpened(wxMenuEvent& e);
    void OnProjectRenamed(clCommandEvent& event);

    // Search handlers
    void OnFindNext(wxCommandEvent& event);
    void OnFindPrevious(wxCommandEvent& event);

    void OnSwitchToPage(wxBookCtrlEvent& event);
    DECLARE_EVENT_TABLE()

private:
    enum class ePostBuildEndAction { kNone, kRunProject, kRebuildProject, kStartAfterBuild, kDebugAfterBuild };

    // make our frame's constructor private
    clMainFrame(wxWindow* pParent,
                wxWindowID id,
                const wxString& title,
                const wxPoint& pos,
                const wxSize& size,
                long style = wxMINIMIZE_BOX | wxMAXIMIZE_BOX | wxCLOSE_BOX | wxCAPTION | wxSYSTEM_MENU |
                             wxRESIZE_BORDER | wxCLIP_CHILDREN);
    void AddKeyboardAccelerators();
    void StartTimer();

    /**
     * Construct all the GUI controls of the main frame. this function is called
     * at construction time
     */
    void CreateGUIControls();

    /**
     * @brief construct the frame, we call this function in the first event loop after the application
     * is ready
     */
    void Construct();

    void PostConstruct();

    /**
     * Helper function that prompt user with a simple wxTextEntry dialog
     * @param msg message to display to user
     * @return user's string or wxEmptyString if 'Cancel' pressed.
     */
    void DispatchCommandEvent(wxCommandEvent& event);
    void DispatchUpdateUIEvent(wxUpdateUIEvent& event);

    void OnSplitSelection(wxCommandEvent& event);
    void OnSplitSelectionUI(wxUpdateUIEvent& event);

    /// Toolbar management
    void DoCreateToolBar(int toolSize);
    void ToggleToolBars(bool all);
    void ViewPaneUI(const wxString& paneName, wxUpdateUIEvent& event);
    void CreateRecentlyOpenedFilesMenu();
    void CreateWelcomePage();
    bool ReloadExternallyModifiedProjectFiles();
    /**
     * @brief show the startup wizard
     * @return true if a restart is needed
     */
    bool StartSetupWizard(bool firstTime);

    void DoShowCaptions(bool show);

    MainBook* m_mainBook;
    static clMainFrame* m_theFrame;
    clDockingManager m_mgr;
    OutputPane* m_outputPane;
    SideBar* m_sidebar = nullptr;
    SecondarySideBar* m_secondary_sidebar = nullptr;
    wxArrayString m_files;
    wxTimer* m_timer;
    std::map<int, wxString> m_viewAsMap;
    TagsOptionsData m_tagsOptionsData;
    DebuggerPane* m_debuggerPane;
    ePostBuildEndAction m_postBuildEndAction{ePostBuildEndAction::kNone};
    clUnsavedBackup m_unsavedBackup; // copies of the text that is not saved
    wxString m_droppedProjectFolder;
    wxTimer m_sizeCheckTimer; // looks at the window size a few times after the start
    int m_sizeChecks = 0;
    GeneralInfo m_frameGeneralInfo;
    /// Where the window is when it is not maximised or full screen: this is what is saved, so that
    /// "Restore" gives it back after the next start
    wxRect m_normalRect;
    /// What the settings say about the maximised window: written when it changes, so that it is right after a crash too
    bool m_savedMaximized = false;
    void RememberNormalRect();

public:
    /// Where a file dialog starts when no file gives a folder: the folder of the workspace, or the home folder.
    /// Without it, Windows starts in the folder of the program
    static wxString GetUserFolder();

private:
    std::map<int, std::pair<wxString, std::function<void()>>> m_panes;
    bool m_highlightWord{false};
    DockablePaneMenuManager* m_DPmenuMgr;
    wxPanel* m_mainPanel;
    wxString m_codeliteDownloadPageURL;
    wxString m_defaultLayout;
    int m_defaultLayoutZoom = 100; // the zoom that the sizes in m_defaultLayout belong to
    bool m_loadLastSession;
    wxMenuBar* m_mainMenuBar;

#ifndef __WXMSW__
    ZombieReaperPOSIX m_zombieReaper;
#endif

#ifdef __WXGTK__
    bool m_isWaylandSession{false};
#endif

    // Maintain a set of core toolbars (i.e. toolbars not owned by any plugin)
    wxStringSet_t m_coreToolbars;
    clStatusBar* m_statusBar;
    clSingleInstanceThread* m_singleInstanceThread{nullptr};

    // Printing
    wxPrintDialogData m_printDlgData;
    size_t m_debuggerFeatures = clDebugEvent::kAllFeatures;
    WebUpdateJob* m_webUpdate{nullptr};
    wxToolBar* m_mainToolbar{nullptr};
    clToolBarGeneric* m_pluginsToolbar{nullptr};
    DebuggerToolBar* m_debuggerToolbar = nullptr;
    clInfoBar* m_infoBar = nullptr;
#if !wxUSE_NATIVE_CAPTION
    clCaptionBar* m_captionBar = nullptr;
#endif
    // the main tool default style
    int m_mainToolbarStyle = wxTB_FLAT | wxTB_NODIVIDER /* toolbar is hidden by default */;
    wxString m_mainFrameTitleTemplate;
    wxWindowID m_lastFocusedWindowID{wxNOT_FOUND};
    std::unique_ptr<UIHangDetector> m_uiHangDetector;
    WindowLayoutGuard m_layoutGuard;
    std::unique_ptr<RunDebugManager> m_runDebugManager;
    std::unique_ptr<PaletteSettings> m_paletteSettings;
    std::unique_ptr<MissingLibraries> m_missingLibraries;
};
