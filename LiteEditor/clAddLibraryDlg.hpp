#pragma once

#include "clLibraryCatalog.hpp"
#include "clLibraryInstaller.hpp"
#include "clXmakeFile.hpp"
#include "cl_command_event.h"

#include <optional>
#include <vector>
#include <wx/dialog.h>
#include <wx/stopwatch.h>
#include <wx/timer.h>

class clThemedListCtrl;
class TerminalHost;
class wxBoxSizer;
class wxButton;
class wxChoice;
class wxDataViewEvent;
class wxGauge;
class wxPanel;
class wxScrolledWindow;
class wxSearchCtrl;
class wxSimplebook;
class wxStaticText;
class wxTextCtrl;

/// Build > Add Library: find a C or C++ library, see what will be downloaded, and add it to the open Xmake project.
///
/// The window is not modal: the user can write code while a library is installed. Only one of it exists
class clAddLibraryDlg : public wxDialog
{
public:
    enum class Mode {
        kNormal,
        kSuggestion, ///< the AI proposes this library. It is only selected: the user decides
        kDetails,    ///< show a library of the project
        kStart,      ///< the user clicked on "Add" already: start at once, if nothing is left to decide
    };
    /// Show the window. `header` is the missing header, for example "fmt/core.h", or empty. `library` is the name of
    /// the library to select, or empty
    static void
    Open(wxWindow* parent, const wxString& header, const wxString& library = wxEmptyString, Mode mode = Mode::kNormal);

    /// Is a library installed now?
    static bool IsBusy();

private:
    explicit clAddLibraryDlg(wxWindow* parent);
    ~clAddLibraryDlg() override;

    enum class State { kChoose, kSystemPackages, kInstalling, kDone, kFailed };

    void ShowHeader(const wxString& header, const wxString& library, Mode mode);
    /// See Mode::kStart
    void StartNow();
    wxWindow* CreateChoosePage(wxWindow* parent);
    wxWindow* CreateInstallPage(wxWindow* parent);

    /// Look again which project is open and what is in it
    void ReadProject();
    void UpdateProjectText();
    void WrapProjectText();
    void UpdateList();
    void SelectLibrary(const clCppLibrary* library);
    /// The selected library with the parts that are ticked
    clCppLibrary GetChosen() const { return m_library->WithParts(m_parts); }
    void CheckSystem();
    wxString GetStatus(const clCppLibrary& library) const;

    // The right side: everything about the selected library
    void UpdateDetails();
    void UpdateNewLines();
    void AddText(wxBoxSizer* sizer, const wxString& text, bool is_dim = false);
    void AddTitle(wxBoxSizer* sizer, const wxString& text);
    void AddParts(wxBoxSizer* sizer);
    void AddPlan(wxBoxSizer* sizer);
    void AddAdvanced(wxBoxSizer* sizer);
    bool NeedsSystemCheck() const;
    /// Empty: the library can be added. Or else the reason why not
    wxString GetProblem() const;
    void UpdateButtons();
    clXmakeFile::Options GetOptions() const;
    wxString GetTarget() const;

    // Install
    void Start();
    void InstallSystemPackages();
    void AddAndInstall();
    void SetState(State state, const wxString& message);
    /// The coloured line above the log: it worked, or it did not
    void UpdateResult();
    bool WriteProjectFile(const std::string& text);
    std::optional<std::string> ReadProjectFile() const;
    void CloseTerminal();

    void OnSearch(wxCommandEvent& event);
    void OnSearchTimer(wxTimerEvent& event);
    void OnSearchKey(wxKeyEvent& event);
    void OnSelection(wxDataViewEvent& event);
    void OnMainButton(wxCommandEvent& event);
    void OnBack(wxCommandEvent& event);
    void OnCloseButton(wxCommandEvent& event);
    void OnClose(wxCloseEvent& event);
    void OnActivate(wxActivateEvent& event);
    void OnSystemChecked(clCommandEvent& event);
    void OnSystemTimer(wxTimerEvent& event);
    void OnInstallTimer(wxTimerEvent& event);
    void OnStep(clCommandEvent& event);
    void OnOutput(clCommandEvent& event);
    void OnDone(clCommandEvent& event);
    void OnXmakeReady(clCommandEvent& event);
    void OnThemeChanged(wxCommandEvent& event);

    clLibraryCatalog m_catalog;
    wxString m_catalog_error;
    clLibraryInstaller m_installer;
    State m_state = State::kChoose;

    bool m_start_now = false;
    wxString m_header; ///< the header that is missing. Empty: the window was opened from the menu
    wxString m_project;
    wxString m_xmake;
    std::string m_project_text;
    const clCppLibrary* m_library = nullptr;
    std::vector<size_t> m_parts; ///< the positions of the ticked parts of m_library
    wxBoxSizer* m_tag = nullptr; ///< the place for the size tag, below the name
    bool m_is_checked = false;   ///< the system packages of m_library are known
    bool m_show_advanced = false;
    clXmakeFile::Linking m_linking = clXmakeFile::Linking::kDefault;
    wxStaticText* m_new_lines = nullptr;
    bool m_is_own_copy = false; ///< not the copy that all projects share
    bool m_is_stopped = false;  ///< by the user
    wxString m_version;

    // What is installed now
    clCppLibrary m_job_library;
    std::string m_old_text;
    std::string m_new_text;

    wxTimer m_search_timer;
    wxTimer m_system_timer;
    wxTimer m_install_timer; ///< moves the progress bar and counts the time
    wxStopWatch m_install_watch;

    wxSimplebook* m_book = nullptr;
    wxSearchCtrl* m_search = nullptr;
    wxStaticText* m_project_label = nullptr;
    wxButton* m_setup_button = nullptr;
    clThemedListCtrl* m_list = nullptr;
    wxScrolledWindow* m_details = nullptr;
    wxStaticText* m_target_label = nullptr;
    wxChoice* m_target = nullptr;

    wxStaticText* m_install_title = nullptr;
    wxStaticText* m_install_text = nullptr;
    wxWindow* m_install_page = nullptr;
    wxGauge* m_progress = nullptr;
    wxPanel* m_result = nullptr;
    wxStaticText* m_result_text = nullptr;
    wxTextCtrl* m_log = nullptr;
    TerminalHost* m_terminal = nullptr;

    wxButton* m_back = nullptr;
    wxButton* m_main = nullptr;
    wxButton* m_close = nullptr;
};
