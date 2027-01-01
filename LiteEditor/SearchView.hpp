#pragma once

#include "clWorkspaceEvent.hpp"
#include "cl_command_event.h"
#include "search_thread.h"
#include "sessionmanager.h"

#include <atomic>
#include <memory>
#include <vector>
#include <wx/panel.h>
#include <wx/timer.h>

class clThemedTreeCtrl;
class wxAuiToolBar;
class wxBoxSizer;
class wxButton;
class wxCheckBox;
class wxChoice;
class wxComboBox;
class wxStaticText;
class wxTextCtrl;
class wxTreeEvent;

/// The "Search" view of the side bar: search in many files. The results appear while the user types.
///
/// It uses the same saved choices as the "Find in Files" window. The less used ones are shown with the "..." button.
class SearchView : public wxPanel
{
public:
    explicit SearchView(wxWindow* parent);
    ~SearchView() override;

    static wxString GetViewName();

    /// Put the cursor into the box for the text to find
    void FocusFindBox();

    /// Get ready for a new search: called when the user chooses "Find in Files".
    /// @param find_what the text to find. Empty: the selected text of the editor
    /// @param paths search only in these folders, this time. Empty: in the places that the user chose
    void Start(const wxString& find_what, const wxString& replace_with, const wxArrayString& paths, bool show_replace);

private:
    void CreateControls();
    void AddTools();
    void UpdateTools();
    void ShowReplaceRow(bool show);
    void ShowOptions(bool show);

    /// Copy the saved choices to the controls
    void LoadChoices();
    /// Copy the choices from the controls, and save them
    void SaveChoices();
    /// The request, or false (with a message) when there is nothing to search
    bool MakeRequest(SearchData& data);
    void ScheduleSearch();
    void Search();
    void StopSearch();
    void RequestStop();
    void ClearResults();
    void SetMessage(const wxString& message, bool is_error = false);
    void OpenResult(const wxTreeItemId& item);
    void SearchInTab();
    void ReplaceInFiles();

    void OnTool(wxCommandEvent& event);
    void OnCharHook(wxKeyEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnAddPlace(wxCommandEvent& event);
    void OnPreset(wxCommandEvent& event);
    void OnResultClicked(wxMouseEvent& event);
    void OnSearchStart(wxCommandEvent& event);
    void OnSearchMatch(wxCommandEvent& event);
    void OnSearchEnded(wxCommandEvent& event);
    void OnInitDone(wxCommandEvent& event);
    void OnWorkspaceChanged(clWorkspaceEvent& event);
    void OnThemeChanged(clCommandEvent& event);

    FindInFilesSession m_choices;
    wxString m_onlyIn; // search here instead of the saved places

    wxComboBox* m_findWhat = nullptr;
    wxComboBox* m_replaceWith = nullptr;
    wxAuiToolBar* m_expander = nullptr;
    wxAuiToolBar* m_toolbar = nullptr;
    wxButton* m_replaceButton = nullptr;
    wxBoxSizer* m_replaceRow = nullptr;
    wxPanel* m_optionsPanel = nullptr;
    wxComboBox* m_files = nullptr;
    wxComboBox* m_where = nullptr;
    wxChoice* m_encoding = nullptr;
    wxCheckBox* m_followLinks = nullptr;
    wxCheckBox* m_hiddenFolders = nullptr;
    wxCheckBox* m_pipeFilter = nullptr;
    wxCheckBox* m_saveFirst = nullptr;
    std::vector<wxCheckBox*> m_presets;
    wxStaticText* m_message = nullptr;
    clThemedTreeCtrl* m_results = nullptr;

    wxTimer m_timer;
    bool m_isRunning = false;   // a search was given to the search thread, and it did not end yet
    bool m_isOutdated = false;  // its results are not wanted any more
    bool m_searchAgain = false; // start a new search when it ends
    bool m_isTooMany = false;   // it was stopped because there are too many results
    // Stops the search of this view, and not the one of the Search tab: both use the same thread
    std::shared_ptr<std::atomic_bool> m_stopRequest;
    size_t m_matchCount = 0;
    size_t m_fileCount = 0;
    wxString m_lastFile;
    wxTreeItemId m_lastFileItem;
};
