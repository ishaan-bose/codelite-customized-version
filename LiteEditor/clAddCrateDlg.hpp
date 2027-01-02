#pragma once

#include "Rust/clCrateInstaller.hpp"
#include "clCratesIo.hpp"
#include "clLibraryInstaller.hpp"
#include "cl_command_event.h"

#include <map>
#include <vector>
#include <wx/dialog.h>
#include <wx/timer.h>

class clThemedListCtrl;
class TerminalHost;
class wxBoxSizer;
class wxButton;
class wxCheckBox;
class wxCheckListBox;
class wxChoice;
class wxDataViewEvent;
class wxGauge;
class wxPanel;
class wxScrolledWindow;
class wxSearchCtrl;
class wxSimplebook;
class wxStaticText;
class wxTextCtrl;

/// Build > Add Library in a Rust project: search crates.io, choose a version and features, and add the library.
///
/// It works like clAddLibraryDlg, but there is no list of CodeLite: everything comes from crates.io. The window is not
/// modal, and only one of it exists
class clAddCrateDlg : public wxDialog
{
public:
    enum class Mode {
        kNormal,
        kSuggestion, ///< the AI proposes this library. It is only selected: the user decides
        kDetails,    ///< show a library of the project
        kStart,      ///< the user clicked on "Add" already: start at once, if nothing is left to decide
    };
    /// Show the window. `name` is a library that is missing in the code, or see `mode`. It can be empty
    static void Open(wxWindow* parent, const wxString& name, Mode mode = Mode::kNormal);

    /// Is a library added now?
    static bool IsBusy();

    /// Does "Add Library" mean a Rust library now? It depends on the open file and on the open project
    static bool IsForRust();

private:
    explicit clAddCrateDlg(wxWindow* parent);
    ~clAddCrateDlg() override;

    enum class State { kChoose, kDownload, kSystemPackages, kAdd, kDone, kFailed };

    void ShowCrate(const wxString& name, Mode mode);
    /// See Mode::kStart
    void StartNow();
    /// Is the chosen version on this computer already?
    bool IsOnComputer() const;
    wxWindow* CreateChoosePage(wxWindow* parent);
    wxWindow* CreateInstallPage(wxWindow* parent);

    // The project
    void ReadProject();
    void UpdateProjectText();
    void WrapProjectText();
    const clCrates::Package* GetPackage() const;
    /// The library is in the Cargo.toml already
    const clCrates::Dependency* FindInProject(const std::string& name) const;

    // The list
    void Search();
    void UpdateList();
    void SelectCrate(const std::string& name);

    // The right side: everything about the selected library
    void UpdateDetails();
    void UpdateNewLine();
    void UpdateSize();
    void AddText(wxBoxSizer* sizer, const wxString& text, bool is_dim = false);
    void AddTitle(wxBoxSizer* sizer, const wxString& text);
    void AddWarning(wxBoxSizer* sizer, const wxString& text);
    void AddLinks(wxBoxSizer* sizer, const clCrates::Crate& crate);
    void AddChoices(wxBoxSizer* sizer, const clCrates::Crate& crate);
    void FillFeatures();
    void ReadFeatures();
    const clCrates::Crate* GetCrate() const;
    const clCrates::Version* GetVersion() const;
    clCrateInstaller::Change GetChange() const;
    /// Empty: the library can be added. Or else the reason why not
    wxString GetProblem() const;
    void UpdateButtons();

    // Install
    void Start();
    void CheckSystemPackages();
    void AddToProject();
    void SetState(State state, const wxString& message);
    void UpdateResult();
    void CloseTerminal();

    void OnSearchTimer(wxTimerEvent& event);
    void OnSearchKey(wxKeyEvent& event);
    void OnSelection(wxDataViewEvent& event);
    void OnSearchAnswer(clCommandEvent& event);
    void OnCrateAnswer(clCommandEvent& event);
    void OnChecked(clCommandEvent& event);
    void OnMeasured(clCommandEvent& event);
    void OnSizeTimer(wxTimerEvent& event);
    void OnMainButton(wxCommandEvent& event);
    void OnBack(wxCommandEvent& event);
    void OnClose(wxCloseEvent& event);
    void OnActivate(wxActivateEvent& event);
    void OnSystemChecked(clCommandEvent& event);
    void OnSystemTimer(wxTimerEvent& event);
    void OnOutput(clCommandEvent& event);
    void OnDone(clCommandEvent& event);
    void OnCargoReady(clCommandEvent& event);
    void OnThemeChanged(wxCommandEvent& event);

    clCratesIo m_crates_io;
    clCrateInstaller m_installer;
    clLibraryInstaller m_system; ///< only for the packages of Ubuntu
    State m_state = State::kChoose;

    bool m_start_now = false;
    wxString m_missing; ///< the library that the code uses. Empty: the window was opened from the menu
    wxString m_project; ///< the folder with Cargo.toml
    time_t m_project_time = 0;
    std::vector<clCrates::Crate> m_found;
    std::map<std::string, clCrates::Crate> m_known; ///< the complete answers
    std::string m_selected;
    wxString m_search_error;
    wxString m_crate_error;
    bool m_is_searching = false;

    // The choices for m_selected
    std::string m_version; ///< empty: keep the one of the project
    bool m_use_default_features = true;
    std::vector<std::string> m_features;

    // How much is downloaded for them
    enum class Size { kAsking, kKnown, kUnknown };
    Size m_size = Size::kAsking;
    wxString m_size_line; ///< the text of m_new_line that it belongs to

    // What is installed now
    clCrateInstaller::Change m_job;
    wxString m_job_manifest;
    std::vector<std::string> m_job_system;
    bool m_is_stopped = false; ///< by the user

    wxTimer m_search_timer;
    wxTimer m_system_timer;
    wxTimer m_size_timer;

    wxSimplebook* m_book = nullptr;
    wxSearchCtrl* m_search = nullptr;
    wxStaticText* m_project_label = nullptr;
    wxButton* m_setup_button = nullptr;
    clThemedListCtrl* m_list = nullptr;
    wxStaticText* m_list_text = nullptr;
    wxScrolledWindow* m_details = nullptr;
    wxCheckBox* m_default_features = nullptr;
    wxCheckListBox* m_feature_list = nullptr;
    wxStaticText* m_new_line = nullptr;
    wxBoxSizer* m_tag = nullptr;
    wxStaticText* m_size_text = nullptr;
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
