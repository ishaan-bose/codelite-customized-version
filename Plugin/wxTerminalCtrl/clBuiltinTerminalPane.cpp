#include "clBuiltinTerminalPane.hpp"

#include "ColoursAndFontsManager.h"
#include "CompilerLocator/CompilerLocatorMSVC.h"
#include "Keyboard/clCommandRunner.hpp"
#include "Platform/MSYS2.hpp"
#include "Platform/Platform.hpp"
#include "RunDebug/ShellText.hpp"
#include "TabStatusIcon.hpp"
#include "Theme/clTheme.hpp"
#include "aui/clAuiToolBarArt.h"
#include "bitmap_loader.h"
#include "clAuiBook.hpp"
#include "clINIParser.hpp"
#include "clStrings.h"
#include "clWorkspaceManager.h"
#include "codelite_events.h"
#include "environmentconfig.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "globals.h"
#include "imanager.h"
#include "macros.h"
#include "ssh/ssh_account_info.h"
#include "terminal_view.h"
#include "wxTerminalCtrl/ChooseShellDlg.hpp"
#include "wxTerminalCtrl/TerminalSettingsDlg.hpp"

#include <filesystem>
#include <fstream>
#include <wx/app.h>
#include <wx/choicdlg.h>
#include <wx/clipbrd.h>
#include <wx/dir.h>
#include <wx/frame.h>
#include <wx/menu.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/xrc/xmlres.h>
#ifndef __WXMSW__
#include <unistd.h>
#endif

namespace
{
// Every Ctrl+<letter> not already bound to a dedicated command id below is routed through
// OnCtrlLetter() using an id in this range, so the accelerator table set on the terminal
// control itself claims the key. Without this, an unclaimed Ctrl+<letter> keystroke is left
// for the enclosing frame's accelerator table to resolve, which may match an unrelated menu
// shortcut (e.g. Ctrl+F for "Find") instead of being sent to the shell.
constexpr int ID_CTRL_LETTER_BASE = wxID_HIGHEST + 8000;

std::vector<std::pair<wxString, wxString>> LocateDefaultTerminals()
{
    std::vector<std::pair<wxString, wxString>> terminals;

    // Common shells
#ifdef __WXMSW__
    std::vector<std::pair<wxString, wxString>> shells_to_find{
        {"cmd", wxEmptyString},
        {"powershell", wxEmptyString},
        {"bash", " --login -i"},
        {"zsh", " --login -i"},
    };
#else
    std::vector<std::pair<wxString, wxString>> shells_to_find{
        {"bash", " --login -i"},
        {"zsh", " --login -i"},
    };
#endif

    for (const auto& [shell, extra_args] : shells_to_find) {
        auto fullcmd = ThePlatform->Which(shell);
        if (!fullcmd.has_value()) {
            continue;
        }
        terminals.push_back(std::make_pair(wxString::Format("%s%s", fullcmd.value(), extra_args),
                                           wxString::Format("%s%s", fullcmd.value(), extra_args)));
    }

#ifdef __WXMSW__
    // Custom code to handle WSL terminals
    auto wsl = ThePlatform->Which("wsl");
    if (wsl.has_value()) {
        wxString wsl_command = StringUtils::WrapWithDoubleQuotes(wsl.value());
        clDEBUG() << "Found WSL:" << wsl_command << endl;

        // List the available distros we got.
        std::vector<wxString> command = {
            wsl.value(),
            "-l",
            "-q",
        };
        wxString list_output;

        clEnvList_t env;
        env.push_back({"WSL_UTF8", "1"});
        auto process = ::CreateAsyncProcess(nullptr, command, IProcessCreateSync, wxEmptyString, &env, wxEmptyString);
        if (process) {
            process->WaitForTerminate(list_output);
        }
        clDEBUG() << list_output << endl;

        wxArrayString lines = wxStringTokenize(list_output, "\r\n", wxTOKEN_STRTOK);
        for (auto& output_line : lines) {
            output_line.Trim().Trim(false);
            wxString lc_line = output_line.Lower();
            if (lc_line.Contains("windows subsystem for linux distributions") || lc_line.empty()) {
                clDEBUG() << "Ignoring line: [" << lc_line << "]" << endl;
                continue;
            }

            clDEBUG() << "  Checking WSL distro: '" << output_line << "'" << output_line.size() << " bytes" << endl;
            wxString title;
            title << "WSL: " << output_line;
            wxString cmd;
            cmd << wsl_command << " --distribution " << StringUtils::WrapWithDoubleQuotes(output_line) << " --cd ~";
            clDEBUG() << "Adding:" << title << "=>" << cmd << endl;
            terminals.push_back(std::make_pair(title, cmd));
        }
    }
#endif

    return terminals;
}

/// The colours of the program, for the terminal
wxTerminalTheme MakeAppTheme()
{
    wxTerminalTheme theme = clTheme::IsDark() ? wxTerminalTheme::MakeDarkTheme() : wxTerminalTheme::MakeLightTheme();
    theme.bg = clTheme::Get(clThemeColour::kPanelBg);
    theme.fg = clTheme::Get(clThemeColour::kText);
    theme.selectionBg = clTheme::Get(clThemeColour::kSelectionBg);
    theme.selectionFg = clTheme::Get(clThemeColour::kSelectionText);
    theme.cursorColour = clTheme::Get(clThemeColour::kText);
    theme.linkColour = clTheme::Get(clThemeColour::kLink);
    theme.isBlockCursor = true;
    return theme;
}
} // namespace

wxDEFINE_EVENT(wxEVT_BUILTIN_TERMINAL_TERMINATED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_BUILTIN_TERMINAL_TITLE_CHANGED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_BUILTIN_TERMINAL_TEXT_LINK_CLICKED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_BUILTIN_TERMINAL_BELL, clCommandEvent);
wxDEFINE_EVENT(wxEVT_BUILTIN_TERMINAL_PROGRAM_STATUS, clCommandEvent);
wxDEFINE_EVENT(wxEVT_BUILTIN_TERMINAL_THEME_CHANGED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_BUILTIN_TERMINAL_SETTINGS_CHANGED, clCommandEvent);

TerminalHost::TerminalHost(wxWindow* parent)
    : wxPanel(parent, wxID_ANY)
{
    SetSizer(new wxBoxSizer(wxVERTICAL));
    Layout();

    // wxPanel forwards the focus to its last focused child. Make sure it is always the terminal.
    Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& event) {
        if (m_terminal != nullptr) {
            m_terminal->SetFocus();
        } else {
            event.Skip();
        }
    });
}

void TerminalHost::SetFocus()
{
    if (m_terminal != nullptr) {
        m_terminal->SetFocus();
    } else {
        wxPanel::SetFocus();
    }
}

void TerminalHost::SetCtrl(wxTerminalViewCtrl* ctrl, bool showProgressBar)
{
    CHECK_PTR_RET(ctrl);
    wxASSERT_MSG(m_terminal == nullptr, "TerminalHost::SetCtrl() was called twice");
    wxASSERT_MSG(ctrl->GetParent() == this, "The terminal must be a child of its host");
    m_terminal = ctrl;
    // The progress bar is added to the sizer of the parent of the terminal (it is skipped if the parent has no sizer or
    // is a book control). It must be shown before the terminal is added to the sizer, so the bar is above the terminal.
    m_terminal->ShowProgressBar(showProgressBar);
    GetSizer()->Add(m_terminal, wxSizerFlags(1).Expand());
    Layout();
}

void TerminalHost::ShowEnded(const wxString& shellCommand)
{
    if (m_ended) {
        return;
    }
    m_ended = true;

    wxString message;
    message << _("The shell of this terminal ended.") << "\n"
            << _("Shell: ") << shellCommand << "\n"
            << _("Folder: ") << m_folder;
    clWARNING() << "Terminal:" << message << endl;
    auto label = new wxStaticText(this, wxID_ANY, wxEmptyString);
    label->SetLabelText(message);
    GetSizer()->Insert(0, label, wxSizerFlags().Expand().Border(wxALL, FromDIP(5)));
    Layout();
}

clBuiltinTerminalPane::clBuiltinTerminalPane(wxWindow* parent, wxWindowID id)
    : wxPanel(parent, id)
{
    m_focusTimer.SetOwner(this);
    Bind(wxEVT_TIMER, &clBuiltinTerminalPane::OnFocusTimer, this, m_focusTimer.GetId());

    SetSizer(new wxBoxSizer(wxVERTICAL));
    m_book = new wxAuiNotebook(
        this,
        wxID_ANY,
        wxDefaultPosition,
        wxDefaultSize,
        wxAUI_NB_TAB_MOVE | wxAUI_NB_SCROLL_BUTTONS | wxAUI_NB_TAB_SPLIT | wxAUI_NB_CLOSE_ON_ALL_TABS);

    // Close the hovered tab
    m_book->Bind(wxEVT_AUINOTEBOOK_TAB_MIDDLE_UP, [this](wxAuiNotebookEvent& event) {
        int sel = event.GetSelection();
        if (sel == wxNOT_FOUND) {
            return;
        }
        // Remember the page and not its index: another tab can be closed before the call
        wxWindow* page = m_book->GetPage(sel);
        CallAfter([page, this]() {
            if (int where = m_book->FindPage(page); where != wxNOT_FOUND) {
                m_book->DeletePage(where);
            }
        });
    });

    // Load settings
    m_terminalSettings = TerminalSettings::Load();

    UpdateTabArt();

    m_toolbar = new wxAuiToolBar(this);
    m_toolbar->SetArtProvider(new clAuiToolBarArt());
    GetSizer()->Add(m_toolbar, wxSizerFlags().Expand().Proportion(0));
    GetSizer()->Add(m_book, wxSizerFlags().Expand().Proportion(1));

    auto image_list = clGetManager()->GetStdIcons();
    m_toolbar->AddTool(wxID_NEW, _("New"), image_list->LoadBitmap("file_new"), wxEmptyString, wxITEM_NORMAL);

    UpdateFont();
    m_toolbar->AddStretchSpacer();
    m_toolbar->AddTool(
        XRCID("terminal_more"), _("More Actions..."), image_list->LoadBitmap("more"), _("Colours and settings"));
    m_toolbar->Bind(
        wxEVT_TOOL,
        [this](wxCommandEvent&) { CallAfter(&clBuiltinTerminalPane::ShowMoreMenu); },
        XRCID("terminal_more"));
    m_toolbar->Realize();

    m_toolbar->Bind(wxEVT_TOOL, &clBuiltinTerminalPane::OnNew, this, wxID_NEW);

    GetSizer()->Fit(this);
    m_book->Bind(wxEVT_AUINOTEBOOK_PAGE_CHANGED, &clBuiltinTerminalPane::OnPageChanged, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_LOADED, &clBuiltinTerminalPane::OnWorkspaceLoaded, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &clBuiltinTerminalPane::OnThemeChanged, this);
    // The tab art uses the colours and the font of the editor: update it when they change
    EventNotifier::Get()->Bind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clBuiltinTerminalPane::OnEditorColoursUpdated, this);
    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &clBuiltinTerminalPane::OnInitDone, this);
    EventNotifier::Get()->Bind(wxEVT_TOOLS_PATH_CHANGED, &clBuiltinTerminalPane::OnToolsPathChanged, this);
    EventNotifier::Get()->Bind(
        wxEVT_KEYBOARD_SHORTCUTS_UPDATED, &clBuiltinTerminalPane::OnKeyboardShortcutsUpdated, this);

#ifdef __WXMAC__
    wxTheApp->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCopy, this, wxID_COPY);
#endif
    wxTheApp->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnPaste, this, wxID_PASTE);
}

clBuiltinTerminalPane::~clBuiltinTerminalPane()
{
    // Restore the icons of the tabs while the book and its pages are still there
    m_tabIcons.clear();
    m_book->Unbind(wxEVT_AUINOTEBOOK_PAGE_CHANGED, &clBuiltinTerminalPane::OnPageChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_LOADED, &clBuiltinTerminalPane::OnWorkspaceLoaded, this);
    EventNotifier::Get()->Unbind(wxEVT_TOOLS_PATH_CHANGED, &clBuiltinTerminalPane::OnToolsPathChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &clBuiltinTerminalPane::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clBuiltinTerminalPane::OnEditorColoursUpdated, this);
    EventNotifier::Get()->Unbind(
        wxEVT_KEYBOARD_SHORTCUTS_UPDATED, &clBuiltinTerminalPane::OnKeyboardShortcutsUpdated, this);
}

void clBuiltinTerminalPane::OnWorkspaceLoaded(clWorkspaceEvent& event) { event.Skip(); }

namespace
{
/// A notebook page is a TerminalHost (see AddTerminal()). Returns the host of `page`, or nullptr
TerminalHost* GetPageTerminal(wxWindow* page) { return dynamic_cast<TerminalHost*>(page); }

/// The index of the notebook page of `host`, or wxNOT_FOUND
int FindTerminalPage(wxBookCtrlBase* book, wxWindow* host) { return host ? book->FindPage(host) : wxNOT_FOUND; }

/// The host of the terminal control that fired `event`, or nullptr. The terminal fires its events with itself as the
/// event object.
TerminalHost* GetEventHost(const wxTerminalEvent& event)
{
    auto ctrl = dynamic_cast<wxTerminalViewCtrl*>(event.GetEventObject());
    return ctrl ? dynamic_cast<TerminalHost*>(ctrl->GetParent()) : nullptr;
}
} // namespace

TerminalHost* clBuiltinTerminalPane::GetActiveTerminal()
{
    // when we add tabs, return the active selected tab's terminal
    if (m_book->GetPageCount() == 0) {
        return nullptr;
    }
    return GetPageTerminal(m_book->GetPage(m_book->GetSelection()));
}

void clBuiltinTerminalPane::SetFocus()
{
    // wxPanel::SetFocus() would focus the last focused child (or the first focusable one, e.g. the toolbar), and the
    // book swallows the child-focus events so the panel never learns which child was focused. Pass the focus to the
    // terminal of the selected tab instead.
    auto* host = m_book != nullptr ? GetActiveTerminal() : nullptr;
    if (host != nullptr && host->GetCtrl() != nullptr) {
        host->GetCtrl()->SetFocus();
    } else {
        wxPanel::SetFocus();
    }
}

void clBuiltinTerminalPane::BindTerminalEvents(TerminalHost* host, const wxString& shellCommand, bool persistTabTitle)
{
    // Bind events
    host->GetCtrl()->Bind(wxEVT_TERMINAL_TITLE_CHANGED, [host, persistTabTitle, this](wxTerminalEvent& event) {
        if (persistTabTitle) {
            return;
        }
        wxString new_title = event.GetTitle();
        new_title.Trim().Trim(false);

        if (new_title.empty()) {
            new_title = _("Terminal");
        }
        int index = FindTerminalPage(m_book, host);
        if (index != wxNOT_FOUND) {
            SetTabTitle(index, new_title);
        } else {
            // Translate and re-fire the event.
            clCommandEvent evt{wxEVT_BUILTIN_TERMINAL_TITLE_CHANGED};
            evt.SetString(new_title);
            evt.SetEventObject(host->GetCtrl());
            EventNotifier::Get()->ProcessEvent(evt);
        }
    });

    host->GetCtrl()->Bind(wxEVT_CHAR_HOOK, [host](wxKeyEvent& event) {
        event.Skip();
        host->m_used = true;
    });

    host->GetCtrl()->Bind(wxEVT_TERMINAL_TERMINATED, [host, shellCommand, this](wxTerminalEvent& event) {
        int where = FindTerminalPage(m_book, host);
        if (where != wxNOT_FOUND && !host->m_used) {
            event.Skip(); // the terminal clears its state. Not in the other cases: it can be deleted there
            // The user did not write "exit": the shell could not start, or it failed. Do not hide the reason
            host->ShowEnded(shellCommand);
        } else if (where != wxNOT_FOUND) {
            m_book->DeletePage(where);
        } else {
            clCommandEvent evt{wxEVT_BUILTIN_TERMINAL_TERMINATED};
            evt.SetEventObject(host->GetCtrl());
            EventNotifier::Get()->ProcessEvent(evt);
        }
    });
    host->GetCtrl()->Bind(wxEVT_TERMINAL_TEXT_LINK, &clBuiltinTerminalPane::OnLinkClicked, this);
    host->GetCtrl()->Bind(wxEVT_TERMINAL_BELL, &clBuiltinTerminalPane::OnTerminalBell, this);
    host->GetCtrl()->Bind(wxEVT_TERMINAL_PROGRAM_STATUS, &clBuiltinTerminalPane::OnProgramStatus, this);
    host->GetCtrl()->Bind(wxEVT_TERMINAL_APP_SELECTION_CHANGED, &clBuiltinTerminalPane::OnAppSelectionChanged, this);
}

TerminalHost* clBuiltinTerminalPane::DoCreateTerminal(wxWindow* parent,
                                                      const wxString& shellCommand,
                                                      std::optional<wxString> workingDirectory)
{
    // CodeLite comes with multiple tools, we want them in our path as well.
    wxFileName fn{clStandardPaths::Get().GetExecutablePath()};
    wxString path;
    if (::wxGetEnv("PATH", &path)) {
        path << wxPATH_SEP << fn.GetPath();
    }

    // By default, inherit parent's env.
#ifdef __WXMSW__
    if (auto windowsOpenSSH = MSYS2::GetWindowsOpenSSHDir()) {
        path.Prepend(*windowsOpenSSH + wxPATH_SEP);
    }
#endif

    EnvSetter env_setter{"PATH", path};
    std::optional<wxTerminalViewCtrl::EnvironmentList> env{std::nullopt};

    wxWindowUpdateLocker locker{this};
    TerminalHost* host = new TerminalHost(parent);

    wxTerminalViewCtrl* ctrl = new wxTerminalViewCtrl(host, shellCommand, env, workingDirectory);
    host->SetCtrl(ctrl, m_terminalSettings.m_showProgressBar);

    // Call this after we initialize our terminal, so it will pick the actual terminal size.
    ctrl->CallAfter(&wxTerminalViewCtrl::EnsureStarted);

    ctrl->SetBufferSize(m_terminalSettings.m_scrollBackLines);
    ctrl->SetSelectionDelimChars(" \t\n\r()[]{}<>,;'\"|*!`");
    ctrl->SetTheme(GetActiveTheme());

    // wxTerminalViewCtrl's own wxEVT_CHAR_HOOK handler (bound in its constructor, above) swallows
    // some keys unconditionally regardless of modifiers (e.g. Tab) or sends Ctrl+<punctuation> as
    // literal input to the shell, which shadows application-wide shortcuts such as "RawCtrl-TAB"
    // (show recent tabs) and "Ctrl-`" (toggle output pane). Binding here, after the control's own
    // constructor already ran, makes this handler run first (wx tries the most-recently-bound
    // handler for a given event on an object first), so we can reserve those specific combinations
    // for the main frame before the terminal ever sees them.
    ctrl->Bind(wxEVT_CHAR_HOOK, &clBuiltinTerminalPane::OnTerminalShortcutCharHook, this);

    // Let the main frame handle its shortcuts (F6, ...) while this terminal has the focus
    ctrl->RegisterKeyEventFilter([this](const wxKeyEvent& event) { return HandleTerminalShortcut(event); });

    ctrl->EnableSafeDrawing(!m_terminalSettings.m_optimizedDrawings);

    // Register standard keyboard shortcuts for the terminal.
    std::vector<wxAcceleratorEntry> V;
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'R', XRCID("Ctrl_ID_command")});
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'U', XRCID("Ctrl_ID_clear_line")});
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'L', XRCID("Ctrl_ID_clear_screen")});
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'D', XRCID("Ctrl_ID_logout")});
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'C', XRCID("Ctrl_ID_ctrl_c")});
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'W', XRCID("Ctrl_ID_delete_word")});
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'Z', XRCID("Ctrl_ID_suspend")});
    V.push_back(wxAcceleratorEntry{wxACCEL_ALT, (int)'B', XRCID("Alt_ID_backward")});
    V.push_back(wxAcceleratorEntry{wxACCEL_ALT, (int)'F', XRCID("Alt_ID_forward")});
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'A', XRCID("Ctrl_ID_start_of_line")});
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'E', XRCID("Ctrl_ID_end_of_line")});

    // Claim every remaining Ctrl+<letter> combination for the terminal (see ID_CTRL_LETTER_BASE
    // above). R, U, L, D, C, W, Z, A, E and V are already claimed above/below.
    for (char letter : {'B', 'F', 'G', 'H', 'I', 'J', 'K', 'M', 'N', 'O', 'P', 'Q', 'S', 'T', 'X', 'Y'}) {
        V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)letter, ID_CTRL_LETTER_BASE + (letter - 'A')});
    }

#ifdef __WXMAC__
    V.push_back(wxAcceleratorEntry{wxACCEL_CMD, (int)'V', wxID_PASTE});
    V.push_back(wxAcceleratorEntry{wxACCEL_CMD, (int)'C', wxID_COPY});
#else
    V.push_back(wxAcceleratorEntry{wxACCEL_RAW_CTRL, (int)'V', wxID_PASTE});
#endif

    wxAcceleratorTable accel_table(V.size(), V.data());
    ctrl->SetAcceleratorTable(accel_table);

    // Bind menu events for keyboard shortcuts
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlR, this, XRCID("Ctrl_ID_command"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlU, this, XRCID("Ctrl_ID_clear_line"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlL, this, XRCID("Ctrl_ID_clear_screen"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlD, this, XRCID("Ctrl_ID_logout"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlC, this, XRCID("Ctrl_ID_ctrl_c"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlW, this, XRCID("Ctrl_ID_delete_word"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlZ, this, XRCID("Ctrl_ID_suspend"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnAltB, this, XRCID("Alt_ID_backward"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnAltF, this, XRCID("Alt_ID_forward"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlA, this, XRCID("Ctrl_ID_start_of_line"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlE, this, XRCID("Ctrl_ID_end_of_line"));
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCtrlLetter, this, ID_CTRL_LETTER_BASE, ID_CTRL_LETTER_BASE + 25);
#ifdef __WXMAC__
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnCopy, this, wxID_COPY);
#endif
    ctrl->Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnPaste, this, wxID_PASTE);
    ctrl->CallAfter(&wxTerminalViewCtrl::SetFocus);
    return host;
}

namespace
{
/// Can a program start in this folder?
bool IsUsableFolder(const wxString& path)
{
    if (path.empty() || !wxFileName::DirExists(path)) {
        return false;
    }
#ifdef __WXMSW__
    return true;
#else
    return ::access(path.fn_str(), X_OK) == 0;
#endif
}

/// The folder for a new shell. When the folder does not exist (for example, the folder of the workspace was renamed),
/// the shell ends before it can show anything, so use the next best one
wxString GetStartFolder(const wxString& requested)
{
    wxArrayString folders;
    folders.Add(requested);
    auto workspace = clWorkspaceManager::Get().GetWorkspace();
    if (workspace && !workspace->IsRemote()) {
        folders.Add(workspace->GetDir());
    } else {
        folders.Add(::wxGetCwd());
    }
    auto editor = clGetManager()->GetActiveEditor();
    if (editor && !editor->IsRemoteFile()) {
        folders.Add(editor->GetFileName().GetPath());
    }
    folders.Add(::wxGetHomeDir());

    for (const wxString& folder : folders) {
        if (IsUsableFolder(folder)) {
            return folder;
        }
        if (!folder.empty()) {
            clWARNING() << "Terminal: cannot start a shell in this folder:" << folder << endl;
        }
    }
    return "/";
}
} // namespace

TerminalHost* clBuiltinTerminalPane::NewTerminalHost(wxWindow* parent,
                                                     const wxString& shellCmd,
                                                     const wxString& workingDirectory,
                                                     const std::optional<SSHAccountInfo>& sshAccount,
                                                     bool persistTabTitle)
{
    // Create the terminal using the helper method. `workingDirectory` is a remote folder when there is an SSH account
    const wxString wd = GetStartFolder(sshAccount.has_value() ? wxString{} : workingDirectory);
    auto* terminalHost = DoCreateTerminal(parent, shellCmd, wd);
    if (!terminalHost) {
        return nullptr;
    }

    terminalHost->m_folder = wd;
    terminalHost->m_shell = sshAccount.has_value() ? wxString{} : shellCmd;
    BindTerminalEvents(terminalHost, shellCmd, persistTabTitle);

    // If working directory is provided, change to it
    // Handle SSH connection first if provided
    if (sshAccount.has_value() && sshAccount->IsOk()) {
        std::optional<wxString> ssh = ThePlatform->Which("ssh");
        if (ssh) {
            // Build SSH connection command
            wxString sshCommand;
            sshCommand << "\"" << ssh.value() << "\"";

            // Add key file if specified
            if (sshAccount->GetKeyFile().path) {
                sshCommand << " -i \"" << (*sshAccount->GetKeyFile().path) << "\"";
            }

            // Add user@host
            sshCommand << " " << sshAccount->GetUsername() << "@" << sshAccount->GetHost();

            // Add port if specified
            if (sshAccount->GetPort() != wxNOT_FOUND) {
                sshCommand << " -p " << sshAccount->GetPort();
            }
            terminalHost->GetCtrl()->SendCommand(sshCommand);
            // Give SSH time to connect before sending cd command
            // The user will see the connection prompt in the terminal
        } else {
            clDEBUG() << "Could not located SSH executable" << endl;
        }
    }

    // If we have SSH and a working directory, send cd command for the remote system. For a local terminal: the start
    // files of the shell could change the folder
    if (!workingDirectory.empty() && (sshAccount.has_value() || wd == workingDirectory)) {
        wxString cdCommand = wxString::Format("cd \"%s\"", workingDirectory);
#ifdef __WXMSW__
        const bool is_posix_shell = sshAccount.has_value();
#else
        const bool is_posix_shell = true;
#endif
        if (is_posix_shell) {
            cdCommand = "cd " + wxString::FromUTF8(ShellText::Quote(workingDirectory.ToStdString(wxConvUTF8)));
        }
        terminalHost->GetCtrl()->SendCommand(cdCommand);
    }
    return terminalHost;
}

void clBuiltinTerminalPane::CloseTerminalByTitle(const wxString& tabTitle)
{
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        if (m_book->GetPageText(i) == tabTitle) {
            m_book->DeletePage(i);
            break;
        }
    }
}

void clBuiltinTerminalPane::CloseTerminal(TerminalHost* host)
{
    int where = FindTerminalPage(m_book, host);
    if (where != wxNOT_FOUND) {
        m_book->DeletePage(where);
    }
}

TerminalHost* clBuiltinTerminalPane::FindTerminalByTitle(const wxString& tabTitle, bool makeVisible)
{
    if (tabTitle.IsEmpty()) {
        return nullptr;
    }

    // Iterate through all tabs to find a matching title
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        if (m_book->GetPageText(i) == tabTitle) {
            TerminalHost* ctrl = GetPageTerminal(m_book->GetPage(i));
            if (ctrl && ctrl->IsEnded()) {
                continue;
            }
            if (makeVisible) {
                m_book->SetSelection(i);
                clGetManager()->ShowOutputPane(TERMINAL_TAB);
            }
            return ctrl;
        }
    }

    return nullptr;
}

std::optional<wxString> clBuiltinTerminalPane::PromptForTerminal()
{
    auto terminals = GetTerminalsOptions();
    if (terminals.size() == 1)
        return terminals[0].second;
    else if (terminals.empty())
        return std::nullopt;

    wxArrayString shells;
    for (const auto& [_, cmd] : terminals)
        shells.Add(cmd);

    int initialSelection =
        m_terminalSettings.m_defaultShell.empty() ? wxNOT_FOUND : shells.Index(m_terminalSettings.m_defaultShell);

    // The answer can be reset ("Reset annoying dialogs answers"): read it again
    m_terminalSettings.m_askForShell = TerminalSettings::IsAskForShell();

    // The user chose "remember and don't ask me again": launch the default shell (if it is still available)
    if (!m_terminalSettings.m_askForShell && initialSelection != wxNOT_FOUND) {
        return m_terminalSettings.m_defaultShell;
    }

    if (initialSelection == wxNOT_FOUND)
        initialSelection = 0;

    ChooseShellDlg dlg(EventNotifier::Get()->TopFrame(), shells, initialSelection);
    if (dlg.ShowModal() != wxID_OK || dlg.GetSelection() == wxNOT_FOUND)
        return std::nullopt;

    const wxString shellCommand = terminals[dlg.GetSelection()].second;
    m_terminalSettings.m_defaultShell = shellCommand;
    m_terminalSettings.m_askForShell = !dlg.IsRemember();
    m_terminalSettings.Save();
    return shellCommand;
}

TerminalHost* clBuiltinTerminalPane::AddTerminal(const wxString& shellCmd,
                                                 const wxString& workingDirectory,
                                                 const std::optional<SSHAccountInfo>& sshAccount,
                                                 const wxString& tabTitle)
{
    auto host = NewTerminalHost(m_book, shellCmd, workingDirectory, sshAccount, !tabTitle.empty());
    if (!host) {
        return nullptr;
    }
    const wxString title = tabTitle.empty() ? shellCmd : tabTitle;
    m_book->AddPage(host, title, true);
    SetTabTitle(m_book->FindPage(host), title);
    BindTabWheel();
    clGetManager()->ShowOutputPane(TERMINAL_TAB);
    m_focusTries = 0;
    m_focusTimer.StartOnce(50);
    return host;
}

void clBuiltinTerminalPane::OnFocusTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    // When the panel was hidden, the focus goes to several places while it opens. Set it again at the end, or the user
    // types an answer to the program and nothing receives it
    constexpr int kMaxTries = 5;
    auto* host = GetActiveTerminal();
    if (host == nullptr || ++m_focusTries > kMaxTries) {
        return;
    }
    if (host->IsShownOnScreen() && !host->GetCtrl()->HasFocus()) {
        host->GetCtrl()->SetFocus();
    }
    m_focusTimer.StartOnce(50);
}

void clBuiltinTerminalPane::OnToolsPathChanged(clCommandEvent& event)
{
    event.Skip();
    // A shell that runs keeps the PATH that it started with, so it does not find the new tools. Start the shells that
    // the user did not use yet again: there is nothing in them to lose
    const int selection = m_book->GetSelection();
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        auto* old_host = dynamic_cast<TerminalHost*>(m_book->GetPage(i));
        if (!old_host || old_host->m_used || old_host->m_shell.empty()) {
            continue;
        }
        const wxString title = m_book->GetPageText(i);
        const wxString shell = old_host->m_shell;
        auto* host = NewTerminalHost(m_book, shell, old_host->m_folder, std::nullopt, title != shell);
        if (!host) {
            continue;
        }
        m_book->DeletePage(i);
        m_book->InsertPage(i, host, title, false);
        SetTabTitle(i, title);
    }
    if (selection != wxNOT_FOUND && selection < static_cast<int>(m_book->GetPageCount())) {
        m_book->ChangeSelection(selection);
    }
    BindTabWheel();
}

void clBuiltinTerminalPane::PromptForNewTerminal()
{
    auto shell = PromptForTerminal();
    if (shell) {
        AddTerminal(*shell, wxEmptyString);
    }
}

void clBuiltinTerminalPane::OnNew(wxCommandEvent& event)
{
    wxUnusedVar(event);
    PromptForNewTerminal();
}

void clBuiltinTerminalPane::SetTabTitle(int index, const wxString& title)
{
    // A long title is made shorter on the tab
    m_book->SetPageToolTip(index, title);
    if (m_book->GetPageText(index) == title) {
        return;
    }
    m_book->SetPageText(index, title);
#if wxCHECK_VERSION(3, 3, 0)
    if (index == m_book->GetSelection()) {
        // The tab may be wider now, and its X must not go behind the scroll buttons
        wxWindow* page = m_book->GetPage(index);
        for (wxAuiTabCtrl* tabs : m_book->GetAllTabCtrls()) {
            if (const int where = tabs->GetIdxFromWindow(page); where != wxNOT_FOUND) {
                tabs->MakeTabVisible(where, tabs);
            }
        }
    }
#endif
}

void clBuiltinTerminalPane::BindTabWheel()
{
#if wxCHECK_VERSION(3, 3, 0)
    for (wxAuiTabCtrl* tabs : m_book->GetAllTabCtrls()) {
        tabs->Unbind(wxEVT_MOUSEWHEEL, &clBuiltinTerminalPane::OnTabWheel, this);
        tabs->Bind(wxEVT_MOUSEWHEEL, &clBuiltinTerminalPane::OnTabWheel, this);
    }
#endif
}

void clBuiltinTerminalPane::OnTabWheel(wxMouseEvent& event)
{
#if wxCHECK_VERSION(3, 3, 0)
    auto* tabs = dynamic_cast<wxAuiTabCtrl*>(event.GetEventObject());
    if (tabs && event.GetWheelRotation() != 0) {
        clAuiBook::ScrollTabs(tabs, (event.GetWheelRotation() < 0) == (event.GetWheelAxis() == wxMOUSE_WHEEL_VERTICAL));
    }
#else
    event.Skip();
#endif
}

void clBuiltinTerminalPane::OnPageChanged(wxBookCtrlEvent& event)
{
    event.Skip();
    // A tab that was moved to a side is in a new tab bar
    BindTabWheel();
    // Find the terminal when the focus is set: another tab may be selected by then, and the focus would select this one
    // again. For example, a new "Debug" tab replaces the old one
    CallAfter([this]() {
        if (auto terminal = GetActiveTerminal()) {
            terminal->GetCtrl()->SetFocus();
        }
    });
}

void clBuiltinTerminalPane::DetectTerminals(std::vector<std::pair<wxString, wxString>>& terminals)
{
#ifdef __WXMSW__
    terminals = LocateDefaultTerminals();

    CompilerLocatorMSVC locator_msvc{};
    if (locator_msvc.Locate()) {
        // attempt to locate MSVC compilers
        const auto& compilers = locator_msvc.GetCompilers();
        for (auto compiler : compilers) {
            wxString build_tool = compiler->GetTool("MAKE");
            build_tool = build_tool.BeforeLast('>');
            build_tool.Prepend("CMD /K ");
            terminals.push_back({"CMD for " + compiler->GetName(), build_tool});
        }
    }
    WriteTerminalOptionsToDisk(terminals);
#endif
}

bool clBuiltinTerminalPane::ReadTerminalOptionsFromDisk(std::vector<std::pair<wxString, wxString>>& terminals)
{
    wxArrayString results = clConfig::Get().Read("terminal/options", wxArrayString{});
    if (results.empty() || results.size() % 2 != 0) {
        return false;
    }

    terminals.clear();
    // we serialise the map into vectr as pairs of: [key,value,key2,value...]
    for (size_t i = 0; i < results.size() / 2; ++i) {
        wxString name = results[i * 2];
        wxString command = results[i * 2 + 1];
        terminals.push_back(std::make_pair(name, command));
    }
    return true;
}

void clBuiltinTerminalPane::WriteTerminalOptionsToDisk(const std::vector<std::pair<wxString, wxString>>& terminals)
{
    wxArrayString result;
    result.reserve(terminals.size() * 2);

    for (const auto& [name, command] : terminals) {
        result.Add(name);
        result.Add(command);
    }

    // persist the results
    clConfig::Get().Write("terminal/options", result);
}

std::vector<std::pair<wxString, wxString>> clBuiltinTerminalPane::GetTerminalsOptions(bool scan)
{
    auto terminals = LocateDefaultTerminals();
#ifdef __WXMSW__
    if (scan) {
        terminals.clear();
        DetectTerminals(terminals);

    } else {
        // Try to read the terminals from previous scans. If we never scanned for terminals
        // before, this function does not affect "terminals" variable
        ReadTerminalOptionsFromDisk(terminals);
    }
#else
    wxUnusedVar(scan);
#endif
    return terminals;
}

namespace
{
wxTerminalViewCtrl* FindActiveTerminal()
{
    auto win = wxWindow::FindFocus();
    if (win == nullptr)
        return nullptr;
    return dynamic_cast<wxTerminalViewCtrl*>(win);
}
} // namespace

#define CHECK_IF_CAN_HANDLE(event)            \
    auto terminal = FindActiveTerminal();     \
    if (!terminal || !terminal->HasFocus()) { \
        event.Skip();                         \
        return;                               \
    }

void clBuiltinTerminalPane::OnTerminalShortcutCharHook(wxKeyEvent& e)
{
    const bool ctrlDown = e.ControlDown() || e.RawControlDown();
    if (ctrlDown && e.GetKeyCode() == WXK_TAB) {
        // "RawCtrl-TAB" is reserved application-wide for the recent tabs dialog; don't let it
        // reach the terminal, which would otherwise send it as a literal Tab keypress.
        wxCommandEvent event(wxEVT_MENU, XRCID("wxEVT_BOOK_NAV_PREV"));
        if (auto* frame = EventNotifier::Get()->TopFrame()) {
            frame->GetEventHandler()->ProcessEvent(event);
        }
        return;
    }

    // The shortcuts of the frame (for example, the one that hides the terminal). Don't let them reach the terminal
    if (HandleTerminalShortcut(e)) {
        return;
    }

#ifndef __WXMAC__
    // Ctrl+Shift+C and Ctrl+Shift+V, as in other terminals. The control only knows Ctrl+V, and would type "V"
    if (e.GetModifiers() == (wxMOD_CONTROL | wxMOD_SHIFT) && (e.GetKeyCode() == 'V' || e.GetKeyCode() == 'C')) {
        if (auto* terminal = dynamic_cast<wxTerminalViewCtrl*>(e.GetEventObject())) {
            e.GetKeyCode() == 'V' ? terminal->Paste() : terminal->Copy();
            return;
        }
    }
#endif

    // On macOS the shortcut is "RawCtrl-§" (0xA7). It has a non-ASCII key, so it is not in the table of the frame
    if (ctrlDown && e.GetKeyCode() == 0xA7) {
        wxCommandEvent event(wxEVT_MENU, XRCID("output_pane"));
        if (auto* frame = EventNotifier::Get()->TopFrame()) {
            frame->GetEventHandler()->ProcessEvent(event);
        }
        return;
    }

    e.Skip();
}

const std::vector<std::pair<int, clKeyboardShortcut>>& clBuiltinTerminalPane::GetFrameActions()
{
    if (!m_frameActions.has_value()) {
        // The actions that can be triggered while a terminal has the focus. Do not add actions whose shortcut is needed
        // by the shell or by the program running in the terminal (Ctrl-C, Ctrl-A, Ctrl-W, ...)
        const std::vector<int> candidates = {
            XRCID("show_terminal_pane"),
            XRCID("build_active_project"),
            // A program that was started with Ctrl-F5 leaves the focus in its terminal
            XRCID("execute_no_debug"),
            XRCID("run_current_file"),
            XRCID("debug_current_file"),
            XRCID("start_debugger"),
            XRCID("stop_debugger"),
            XRCID("restart_debugger"),
            // Only while a debugger is running, see HandleTerminalShortcut()
            XRCID("dbg_next"),
            XRCID("dbg_stepin"),
            XRCID("dbg_stepout"),
            XRCID("pause_debugger"),
            XRCID("insert_breakpoint"),
            XRCID("output_pane"),
            XRCID("problems_pane"),
            XRCID("workspace_pane"),
            XRCID("debugger_pane"),
            XRCID("full_screen"),
            XRCID("next_tab"),
            XRCID("prev_tab"),
            XRCID("new_file"),
            XRCID("find_in_files"),
            XRCID("find_resource"),
            XRCID("find_symbol"),
            XRCID("ID_GOTO_ANYTHING"),
            XRCID("ID_SHOW_DESIGNER"), // Ctrl-Shift-F12
            XRCID("app_zoom_in"),
            XRCID("app_zoom_out"),
            XRCID("app_zoom_reset"),
            wxID_ZOOM_IN,
            wxID_ZOOM_OUT,
            wxID_ZOOM_FIT,
        };

        // Keep only the actions that have a shortcut
        std::vector<std::pair<int, clKeyboardShortcut>> table;
        for (int action : candidates) {
            for (const auto& shortcut : clKeyboardManager::Get()->GetShortcutsForCommand(action)) {
                table.emplace_back(action, shortcut);
            }
        }
        m_frameActions = std::move(table);
    }
    return m_frameActions.value();
}

void clBuiltinTerminalPane::OnKeyboardShortcutsUpdated(clCommandEvent& event)
{
    event.Skip();
    // The table is rebuilt on the next key
    m_frameActions.reset();
}

bool clBuiltinTerminalPane::HandleTerminalShortcut(const wxKeyEvent& event)
{
    auto* frame = EventNotifier::Get()->TopFrame();
    if (frame == nullptr) {
        return false;
    }

    for (const auto& [action, shortcut] : GetFrameActions()) {
        if (!shortcut.IsPressed(event)) {
            continue;
        }

        // Programs like "htop" and "mc" use F9 and F10 themselves
        static const std::set<int> debug_actions = {XRCID("dbg_next"),
                                                    XRCID("dbg_stepin"),
                                                    XRCID("dbg_stepout"),
                                                    XRCID("pause_debugger"),
                                                    XRCID("insert_breakpoint")};
        if (debug_actions.count(action) && !clCommandRunner::GetState(XRCID("stop_debugger")).enabled) {
            continue;
        }

        // Let the frame handle it, as if the user selected the menu item
        clCommandRunner::Run(action);
        return true; // consumed: the terminal must not see this key
    }
    return false;
}

void clBuiltinTerminalPane::OnCtrlR(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlR();
}

void clBuiltinTerminalPane::OnCtrlU(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlU();
}

void clBuiltinTerminalPane::OnCtrlL(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlL();
}

void clBuiltinTerminalPane::OnCtrlD(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlD();
}

void clBuiltinTerminalPane::OnCtrlC(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlC();
}

void clBuiltinTerminalPane::OnCtrlW(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlW();
}

void clBuiltinTerminalPane::OnCtrlZ(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlZ();
}

void clBuiltinTerminalPane::OnAltF(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendAltF();
}

void clBuiltinTerminalPane::OnAltB(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendAltB();
}

void clBuiltinTerminalPane::OnCtrlA(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlA();
}

void clBuiltinTerminalPane::OnCtrlE(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->SendCtrlE();
}

void clBuiltinTerminalPane::OnCtrlLetter(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    char letter = static_cast<char>('A' + (e.GetId() - ID_CTRL_LETTER_BASE));
    char ctrlCode = static_cast<char>(letter - 'A' + 1);
    terminal->SendInput(std::string(1, ctrlCode));
}

void clBuiltinTerminalPane::OnInitDone(wxCommandEvent& e)
{
    e.Skip();

    // The background thread must not touch wx objects (strings, colours, file names, ...) or any other global wx
    // state while the main thread is initializing: it reads the files using plain C++ types only, and the themes
    // are created on the main thread.
    wxFileName themes_path{clStandardPaths::Get().GetDataDir(), wxEmptyString};
    themes_path.AppendDir("terminal_themes");
    themes_path.AppendDir("themes");
    std::string themes_dir = themes_path.GetPath().ToStdString(wxConvUTF8);

    std::thread([this, themes_dir = std::move(themes_dir)]() {
        // An exception that leaves a thread function terminates the whole application
        try {
            namespace fs = std::filesystem;
            constexpr std::uintmax_t kMaxThemeFileSize = 1 << 20; // 1MiB, a theme file is a few hundreds bytes

            // theme name -> file content
            std::vector<std::pair<std::string, std::string>> files;
            std::error_code ec;
            const fs::path dir{reinterpret_cast<const char8_t*>(themes_dir.c_str())};
            for (fs::directory_iterator iter{dir, ec}, end; !ec && iter != end; iter.increment(ec)) {
                const fs::path& path = iter->path();
                if (path.extension() != ".toml" || !iter->is_regular_file(ec) ||
                    fs::file_size(path, ec) > kMaxThemeFileSize) {
                    continue;
                }

                std::ifstream ifs{path, std::ios::binary};
                if (!ifs.is_open()) {
                    continue;
                }
                std::string content{std::istreambuf_iterator<char>{ifs}, std::istreambuf_iterator<char>{}};
                const std::u8string name = path.stem().u8string();
                files.emplace_back(std::string{name.begin(), name.end()}, std::move(content));
            }

            CallAfter(&clBuiltinTerminalPane::OnTOMLFilesLoaded, std::move(files));
        } catch (...) {
            // out of memory, a bad path, etc: keep the default theme. Don't use wx or the logger from this thread
        }
    }).detach();
}

void clBuiltinTerminalPane::OnTOMLFilesLoaded(const std::vector<std::pair<std::string, std::string>>& files)
{
    std::map<wxString, wxTerminalTheme> themes;
    for (const auto& [name, content] : files) {
        const wxString theme_name = wxString::FromUTF8(name);
        auto theme = clBuiltinTerminalPane::FromTOML(theme_name, wxString::FromUTF8(content));
        if (theme.has_value()) {
            theme->isBlockCursor = true;
            themes.insert({theme_name, *theme});
        }
    }
    m_themes.swap(themes);
    ThemesUpdated();
}

#ifdef __WXMAC__
void clBuiltinTerminalPane::OnCopy(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->Copy();
}
#endif

void clBuiltinTerminalPane::OnPaste(wxCommandEvent& e)
{
    CHECK_IF_CAN_HANDLE(e);
    terminal->Paste();
}

void clBuiltinTerminalPane::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    UpdateFont();
    ApplyThemeChanges();
}

std::optional<wxTerminalTheme> clBuiltinTerminalPane::FromTOML(const wxString& name, const wxString& content)
{
    clTRACE() << "   > Importing Alacritty Theme (TOML):" << name << endl;

    clINIParser ini_parser;
    ini_parser.ParseString(content);

    wxTerminalTheme theme;
    theme.bg = ini_parser["colors.primary"]["background"].GetValue();
    theme.fg = ini_parser["colors.primary"]["foreground"].GetValue();

    if (!theme.bg.IsOk() || !theme.fg.IsOk()) {
        clSYSTEM() << "Can not import theme:" << name << endl;
        return std::nullopt;
    }

    bool is_dark = DrawingUtils::IsDark(theme.bg);

    wxString section_name = "colors.normal";
    theme.black = ini_parser[section_name]["black"].GetValue();
    theme.red = ini_parser[section_name]["red"].GetValue();
    theme.green = ini_parser[section_name]["green"].GetValue();
    theme.yellow = ini_parser[section_name]["yellow"].GetValue();
    theme.blue = ini_parser[section_name]["blue"].GetValue();
    theme.magenta = ini_parser[section_name]["magenta"].GetValue();
    theme.cyan = ini_parser[section_name]["cyan"].GetValue();
    theme.white = ini_parser[section_name]["white"].GetValue();

    section_name = "colors.bright";
    theme.brightBlack = ini_parser[section_name]["black"].GetValue();
    theme.brightRed = ini_parser[section_name]["red"].GetValue();
    theme.brightGreen = ini_parser[section_name]["green"].GetValue();
    theme.brightYellow = ini_parser[section_name]["yellow"].GetValue();
    theme.brightBlue = ini_parser[section_name]["blue"].GetValue();
    theme.brightMagenta = ini_parser[section_name]["magenta"].GetValue();
    theme.brightCyan = ini_parser[section_name]["cyan"].GetValue();
    theme.brightWhite = ini_parser[section_name]["white"].GetValue();

    // Optional colours
    theme.cursorColour = ini_parser["colors.cursor"]["cursor"].GetValue();
    theme.selectionBg = ini_parser["colors.selection"]["background"].GetValue();
    theme.selectionFg = ini_parser["colors.selection"]["text"].GetValue();
    theme.highlightBg = ini_parser["colors.search.matches"]["background"].GetValue();
    theme.highlightFg = ini_parser["colors.search.matches"]["foreground"].GetValue();

    if (!theme.cursorColour.IsOk()) {
        theme.cursorColour = is_dark ? *wxYELLOW : *wxBLACK;
    }

    if (!theme.selectionBg.IsOk() || !theme.selectionFg.IsOk()) {
        theme.selectionBg = is_dark ? wxT("#264F78") : wxT("#D1F2EB");
        theme.selectionFg = is_dark ? wxT("#FFFFFF") : wxT("#000000");
    }

    if (!theme.highlightBg.IsOk() || !theme.highlightFg.IsOk()) {
        theme.highlightBg = is_dark ? wxT("#FFF200") : wxT("#8A0885");
        theme.highlightFg = is_dark ? wxT("#1A1917") : wxT("#F7F2F7");
    }

    if (!theme.black.IsOk() || !theme.red.IsOk() || !theme.green.IsOk() || !theme.yellow.IsOk() || !theme.blue.IsOk() ||
        !theme.magenta.IsOk() || !theme.cyan.IsOk() || !theme.white.IsOk() || !theme.brightBlack.IsOk() ||
        !theme.brightRed.IsOk() || !theme.brightGreen.IsOk() || !theme.brightYellow.IsOk() ||
        !theme.brightBlue.IsOk() || !theme.brightMagenta.IsOk() || !theme.brightCyan.IsOk() ||
        !theme.brightWhite.IsOk()) {
        clWARNING() << "failed to read basic colour for theme:" << name << endl;
        return std::nullopt;
    }
    return theme;
}

void clBuiltinTerminalPane::ThemesUpdated()
{
    // Empty: the same colours as the program
    m_themeName = clConfig::Get().Read("terminal/theme", wxString());
    ApplyThemeChanges();
}

void clBuiltinTerminalPane::SelectTheme(const wxString& name)
{
    m_themeName = name;
    clConfig::Get().Write("terminal/theme", m_themeName);
    clConfig::Get().Save();
    ApplyThemeChanges();
}

void clBuiltinTerminalPane::ShowMoreMenu()
{
    wxMenu menu;
    auto* themes_menu = new wxMenu;
    const auto add_theme = [this, &menu, themes_menu](const wxString& label, const wxString& name, bool selected) {
        const int id = wxWindow::NewControlId();
        themes_menu->AppendRadioItem(id, label)->Check(selected);
        menu.Bind(wxEVT_MENU, [this, name](wxCommandEvent&) { SelectTheme(name); }, id);
    };
    const bool same_as_app = !m_themes.contains(m_themeName);
    add_theme(_("Same as app"), wxEmptyString, same_as_app);
    for (const auto& [theme_name, _] : m_themes) {
        add_theme(theme_name, theme_name, theme_name == m_themeName);
    }
    menu.AppendSubMenu(themes_menu, _("Colours"));
    menu.Append(wxID_PREFERENCES, _("Terminal Settings..."));
    menu.Bind(wxEVT_MENU, &clBuiltinTerminalPane::OnSettings, this, wxID_PREFERENCES);
    m_toolbar->PopupMenu(&menu, m_toolbar->GetToolRect(XRCID("terminal_more")).GetBottomLeft());
}

void clBuiltinTerminalPane::OnSettings(wxCommandEvent& event)
{
    auto shells = GetTerminalsOptions();
    TerminalSettingsDlg dlg{EventNotifier::Get()->TopFrame(), shells};
    // Preview the outline colour while the dialog is open
    dlg.SetOutlineColourPreview([this](const wxString& colour) { UpdateTabArt(colour); });
    if (dlg.ShowModal() == wxID_OK) {
        m_terminalSettings = dlg.GetSettings();
        ApplySettings();
    } else {
        // Cancelled: undo the preview
        UpdateTabArt();
    }
}

void clBuiltinTerminalPane::ApplySettings()
{
    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        auto terminal = GetPageTerminal(m_book->GetPage(i));
        if (terminal) {
            terminal->GetCtrl()->EnableSafeDrawing(!m_terminalSettings.m_optimizedDrawings);
            terminal->GetCtrl()->SetBufferSize(m_terminalSettings.m_scrollBackLines);
            terminal->GetCtrl()->ShowProgressBar(m_terminalSettings.m_showProgressBar);
        }
    }
    UpdateTabArt();

    // Terminals outside of this pane (the agents, for example) update themselves
    clCommandEvent settingsChangedEvent{wxEVT_BUILTIN_TERMINAL_SETTINGS_CHANGED};
    EventNotifier::Get()->AddPendingEvent(settingsChangedEvent);
}

void clBuiltinTerminalPane::UpdateTabArt() { UpdateTabArt(m_terminalSettings.m_tabOutlineColour); }

void clBuiltinTerminalPane::OnEditorColoursUpdated(clCommandEvent& event)
{
    event.Skip();
    UpdateTabArt();
}

void clBuiltinTerminalPane::UpdateTabArt(const wxString& outlineColour)
{
    // The outline colour is a colour of the terminal theme that the user selected in the settings
    // This pane updates the art by itself (see OnThemeChanged() and OnEditorColoursUpdated()): the art must not follow
    // the theme, otherwise it would put back an old outline colour
    clAuiBook::ApplyTabArt(m_book, GetTabOutlineColourOf(GetActiveTheme(), outlineColour), false);
    m_book->Layout();
    m_book->Refresh();
    m_book->Update();
}

void clBuiltinTerminalPane::ApplyThemeChanges()
{
    if (m_themes.contains(m_themeName)) {
        m_activeTheme = m_themes[m_themeName];
    } else {
        m_activeTheme = MakeAppTheme();
    }

    m_activeTheme.value().font = m_activeFont;

    for (size_t i = 0; i < m_book->GetPageCount(); ++i) {
        auto terminal = GetPageTerminal(m_book->GetPage(i));
        if (terminal) {
            terminal->GetCtrl()->SetTheme(m_activeTheme.value());
        }
    }
    UpdateTabArt();

    // Notify others as well.
    clCommandEvent themeChangedEvent{wxEVT_BUILTIN_TERMINAL_THEME_CHANGED};
    EventNotifier::Get()->AddPendingEvent(themeChangedEvent);
}

void clBuiltinTerminalPane::UpdateFont()
{
    auto lexer = ColoursAndFontsManager::Get().GetLexer("text");
    if (lexer) {
        m_activeFont = clTheme::CodeFont(lexer->GetFontForStyle(0, this));
    }
}

void clBuiltinTerminalPane::OnAppSelectionChanged(wxTerminalEvent& event)
{
    event.Skip();
    // A terminal in the background must not change the clipboard: a program there could put a command on it without
    // the user seeing it
    if (wxWindow::FindFocus() != event.GetEventObject()) {
        return;
    }

    const wxString& text = event.GetString();
    if (!text.empty() && wxTheClipboard->Open()) {
        wxTheClipboard->SetData(new wxTextDataObject(text));
        wxTheClipboard->Flush();
        wxTheClipboard->Close();
        clGetManager()->SetStatusMessage(
            wxString::Format(_("%d copied to the clipboard via ANSI OSC-52"), static_cast<int>(text.size())));
    }
}

void clBuiltinTerminalPane::OnProgramStatus(wxTerminalEvent& event)
{
    event.Skip();
    if (FindTerminalPage(m_book, GetEventHost(event)) == wxNOT_FOUND) {
        clCommandEvent evt{wxEVT_BUILTIN_TERMINAL_PROGRAM_STATUS};
        evt.SetEventObject(event.GetEventObject());
        // GetInt() is the wxTerminalProgramState. The event object is the terminal: for the other fields (kind,
        // progress, message, ...), call GetProgramStatus() on it from the handler.
        evt.SetInt(static_cast<int>(event.GetProgramState()));
        EventNotifier::Get()->ProcessEvent(evt);
        return;
    }
    UpdateTabIcon(GetEventHost(event), event.GetProgramState());
}

void clBuiltinTerminalPane::UpdateTabIcon(TerminalHost* host, wxTerminalProgramState state)
{
    CHECK_PTR_RET(host);

    // Forget the icons of the tabs that were closed
    std::erase_if(m_tabIcons, [](const auto& item) { return item.second->IsPageGone(); });

    auto& icon = m_tabIcons[host];
    if (!icon) {
        icon = std::make_unique<TabStatusIcon>(clTabIconBook::From(m_book), host);
    }
    icon->SetAttentionEnabled(m_terminalSettings.m_notifyWhenDone);
    icon->SetState(state);
}

void clBuiltinTerminalPane::OnTerminalBell(wxTerminalEvent& event)
{
    event.Skip();
    if (FindTerminalPage(m_book, GetEventHost(event)) == wxNOT_FOUND) {
        clCommandEvent evt{wxEVT_BUILTIN_TERMINAL_BELL};
        evt.SetEventObject(event.GetEventObject());
        EventNotifier::Get()->ProcessEvent(evt);
        return;
    }
    // Handle it here
}

void clBuiltinTerminalPane::OnLinkClicked(wxTerminalEvent& event)
{
    event.Skip();
    if (FindTerminalPage(m_book, GetEventHost(event)) == wxNOT_FOUND) {
        clCommandEvent evt{wxEVT_BUILTIN_TERMINAL_TEXT_LINK_CLICKED};
        evt.SetEventObject(event.GetEventObject());
        evt.SetString(event.GetClickedText());
        EventNotifier::Get()->ProcessEvent(evt);
        return;
    }
    CallAfter(&clBuiltinTerminalPane::DoOpenLink, event.GetClickedText());
}

bool clBuiltinTerminalPane::OpenLink(const wxString& linkText)
{
    clDEBUG() << "Text clicked inside terminal:" << linkText << endl;
    if (linkText.StartsWith("http://") || linkText.StartsWith("https://")) {
        wxString fixedText = linkText;
        // Since "." is included in URLs, trim it.
        while (fixedText.EndsWith("."))
            fixedText.RemoveLast();
        ::wxLaunchDefaultBrowser(fixedText);
        return true;
    }

    if (wxFileName::DirExists(linkText)) {
        CallAfter([linkText]() { FileUtils::OpenFileExplorer(linkText); });
        return true;
    }

    wxFileName fn{linkText};
    if (FileUtils::IsBinaryExecutable(fn)) {
        ::wxLaunchDefaultApplication(fn.GetFullPath());
        return true;
    }

    auto res = FileUtils::ParseTriplet(linkText);
    if (res.has_value()) {
        const auto& triplet = res.value();
        clDEBUG() << "Firing event for file:" << triplet.filename << ", line:" << triplet.line_number
                  << ", column:" << triplet.column << endl;
        clBuildEvent event_clicked(wxEVT_BUILD_OUTPUT_HOTSPOT_CLICKED);
        event_clicked.SetBuildDir(wxEmptyString); // can be empty
        event_clicked.SetFileName(triplet.filename);
        event_clicked.SetLineNumber(triplet.line_number);
        return EventNotifier::Get()->ProcessEvent(event_clicked);
    }
    return false;
}

void clBuiltinTerminalPane::DoOpenLink(const wxString& linkText) { OpenLink(linkText); }

wxTerminalTheme clBuiltinTerminalPane::GetActiveTheme() const
{
    return m_activeTheme.has_value() ? *m_activeTheme : MakeAppTheme();
}
