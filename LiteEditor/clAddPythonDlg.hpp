#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "cl_command_event.h"

#include <string>
#include <vector>
#include <wx/dialog.h>
#include <wx/timer.h>

class clThemedListCtrl;
class wxBoxSizer;
class wxButton;
class wxChoice;
class wxDataViewEvent;
class wxScrolledWindow;
class wxSearchCtrl;
class wxStaticText;
class wxTextCtrl;

/// Build > Add Library in a Python project: search pypi.org, choose a version, and add the library to the environment
/// of the project with uv. Like the windows of the other languages, it is not modal, and only one of it exists
class clAddPythonDlg : public wxDialog
{
public:
    /// Show the window. `name`: a module or a library that is missing, or empty
    static void Open(wxWindow* parent, const wxString& name);
    static bool IsBusy();
    /// Does "Add Library" mean a Python library now? It depends on the open file and on the open project
    static bool IsForPython();
    /// The folder of the Python project of the active file. Empty: there is none
    static wxString GetProject();
    /// The library of `import <module>`, for example "opencv-python" for "cv2"
    static wxString GetLibraryOfImport(const wxString& module);

private:
    explicit clAddPythonDlg(wxWindow* parent);
    ~clAddPythonDlg() override;

    void ShowName(const wxString& name);
    void ReadProject();
    void ReadNames();
    void RefreshNames();
    void UpdateList();
    void Select(const wxString& name);
    void AskPyPI(const wxString& name);
    void UpdateDetails();
    void Add();
    void RunNextStep();
    void Finish();
    /// Is the selected library in the pyproject.toml of the project?
    bool IsListed() const;
    void Log(const wxString& text);

    void OnSearch(wxCommandEvent& event);
    void OnSelection(wxDataViewEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnOutput(clProcessEvent& event);
    void OnTerminated(clProcessEvent& event);

    wxSearchCtrl* m_search = nullptr;
    clThemedListCtrl* m_list = nullptr;
    wxScrolledWindow* m_details = nullptr;
    wxChoice* m_version = nullptr;
    wxStaticText* m_project_label = nullptr;
    wxStaticText* m_status = nullptr;
    wxTextCtrl* m_log = nullptr;
    wxButton* m_add = nullptr;
    wxTimer m_search_timer;

    wxString m_project;
    std::vector<std::string> m_popular; // the most used libraries first
    std::vector<std::string> m_all;     // all names of pypi.org, when they were downloaded
    std::vector<std::string> m_rows;    // the names in the list
    std::string m_selected;
    std::string m_wanted; // the version that must be there after adding, or empty for any

    // What pypi.org said about m_selected
    std::string m_info_of;
    std::string m_summary;
    std::string m_license;
    std::string m_home;
    std::string m_python;
    std::vector<std::string> m_versions; // the newest first
    double m_size_mb = -1;
    bool m_is_known = true; // false: pypi.org has no library of this name

    // One program at a time
    enum class Job { kNone, kNames, kInfo, kAdd };
    Job m_job = Job::kNone;
    bool m_names_are_old = false;
    IProcess* m_process = nullptr;
    std::string m_output;
    std::vector<std::vector<wxString>> m_steps; // of an "add" that did not run yet
    std::string m_waiting;                      // ask about it when the program that runs ends
};
