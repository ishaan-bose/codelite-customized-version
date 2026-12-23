#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "Diff/clLineDiff.hpp"
#include "cl_command_event.h"

#include <map>
#include <string>
#include <vector>
#include <wx/event.h>
#include <wx/stc/stc.h>
#include <wx/timer.h>
#include <wx/weakref.h>

class GitChangePopup;
class GitPlugin;
class IEditor;

/// Shows the changes since the last commit (HEAD) in the margin of the editors. A click on a marker shows the old text,
/// and can restore it.
///
/// It compares the text of the editor with the file in HEAD, so the markers are correct before the file is saved.
/// It does not need a workspace: git finds the repository of the file.
class GitChangeMarkers : public wxEvtHandler
{
public:
    explicit GitChangeMarkers(GitPlugin* plugin);
    ~GitChangeMarkers() override;

private:
    struct FileState {
        wxStyledTextCtrl* ctrl = nullptr;
        wxString path;
        /// false: the file is not in HEAD, or we do not know yet
        bool has_base = false;
        /// The text of the file in HEAD, in UTF-8
        std::string base;
        std::vector<LineDiff::Hunk> hunks;
        bool dirty = false;
        wxLongLong last_request_ms = 0;
    };

    struct Request {
        wxStyledTextCtrl* ctrl = nullptr;
        wxString path;
        std::string output;
        bool has_error = false;
    };

    void OnActiveEditorChanged(wxCommandEvent& event);
    void OnFileEvent(clCommandEvent& event);
    void OnEditorFocus(clCommandEvent& event);
    void OnAppActivated(wxCommandEvent& event);
    void OnGitActionDone(clSourceControlEvent& event);
    void OnConfigChanged(wxCommandEvent& event);
    void OnMarginClicked(clEditorEvent& event);
    void OnTextModified(wxStyledTextEvent& event);
    void OnEditorDestroyed(wxWindowDestroyEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnProcessOutput(clProcessEvent& event);
    void OnProcessStderr(clProcessEvent& event);
    void OnProcessTerminated(clProcessEvent& event);
    void OnPopupButton(wxCommandEvent& event);

    void OnNextChange(wxCommandEvent& event);
    void OnPreviousChange(wxCommandEvent& event);
    void OnShowChange(wxCommandEvent& event);
    void OnRevertChange(wxCommandEvent& event);

    /// Read the file from HEAD. Does nothing if we did it less than `min_interval_ms` ago
    void LoadBase(IEditor* editor, int min_interval_ms = 0);
    void Update(FileState& state);
    /// Return the state of the active editor with the changes up to date, or nullptr if it has no changes
    FileState* GetActiveState();
    void Forget(wxStyledTextCtrl* ctrl);
    void GotoChange(bool next);
    void Select(FileState& state, int hunk_index);
    void ShowPopup(FileState& state, int hunk_index);
    void Revert(FileState& state, int hunk_index);
    void ClosePopup();
    wxString GetOldText(const FileState& state, const LineDiff::Hunk& hunk) const;

    GitPlugin* m_plugin = nullptr;
    bool m_enabled = true;
    std::map<wxStyledTextCtrl*, FileState> m_files;
    std::map<IProcess*, Request> m_requests;
    wxTimer m_timer;
    wxWeakRef<GitChangePopup> m_popup;
    /// The change that the popup shows
    LineDiff::Hunk m_popupHunk;
};
