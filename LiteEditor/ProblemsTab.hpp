#pragma once

#include "LSP/LSPEvent.h"
#include "AsyncProcess/processreaderthread.h"
#include "Problems/ProblemsModel.hpp"
#include "clWorkspaceEvent.hpp"
#include "cl_command_event.h"

#include <vector>
#include <wx/panel.h>

class BuildTab;
class IProcess;
class clThemedListCtrl;
class wxAuiToolBar;
class wxSearchCtrl;

/// The "Problems" tab: one list of the errors, the warnings and the hints of the open files, of the last build and of
/// the last program that ran. A click opens the code
class ProblemsTab : public wxPanel
{
public:
    ProblemsTab(wxWindow* parent, BuildTab* build_tab);
    ~ProblemsTab() override;

private:
    void OnSetDiagnostics(LSPEvent& event);
    void OnClearDiagnostics(LSPEvent& event);
    void OnFileClosed(clCommandEvent& event);
    void OnBuildStarted(clBuildEvent& event);
    void OnBuildEnded(clBuildEvent& event);
    void OnRunOutputChanged(clCommandEvent& event);
    void OnActiveEditorChanged(wxCommandEvent& event);
    void OnWorkspaceClosed(clWorkspaceEvent& event);
    void OnShowProblems(wxCommandEvent& event);
    /// Run the slow checks of clang-tidy on the current file
    void OnCheckMyCode(wxCommandEvent& event);
    void OnCheckOutput(clProcessEvent& event);
    void OnCheckEnded(clProcessEvent& event);
    void OnAddLibrary(const wxString& header);
    /// A linker error has no place: look for the class or the template in the files of the project
    void FindPlace(Problem& problem) const;
    void OnThemeChanged(clCommandEvent& event);
    void OnLeftUp(wxMouseEvent& event);

    void CreateToolBar();
    void LoadBitmaps();
    /// Update the list after the current event. Many files can change at the same time
    void ScheduleUpdate();
    void UpdateList();
    void UpdateCounts(const std::vector<Problem>& problems);
    bool IsVisible(const Problem& problem) const;
    /// The problem of the selected row, or nullptr
    const Problem* GetSelectedProblem() const;
    void OpenSelectedProblem();
    void ShowItemMenu();
    wxString FormatProblem(const Problem& problem) const;

    BuildTab* m_buildTab = nullptr;
    wxAuiToolBar* m_toolbar = nullptr;
    wxSearchCtrl* m_filter = nullptr;
    clThemedListCtrl* m_list = nullptr;
    std::vector<wxBitmap> m_bitmaps;

    ProblemsModel m_model;
    std::vector<Problem> m_rows; // the problems in the list
    IProcess* m_checkProcess = nullptr;
    wxString m_checkOutput;
    wxString m_checkFile;
    bool m_updateScheduled = false;
    bool m_showErrors = true;
    bool m_showWarnings = true;
    bool m_showHints = true;
    bool m_onlyCurrentFile = false;
};
