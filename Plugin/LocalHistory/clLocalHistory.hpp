#pragma once

#include "clFileSystemEvent.h"
#include "clLocalHistoryStore.hpp"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <wx/event.h>

/// Copies each local file that is saved in the editor to the user data folder, and lets the user compare and restore
/// the copies. See clLocalHistoryStore for the limits
class WXDLLIMPEXP_SDK clLocalHistory : public wxEvtHandler
{
public:
    clLocalHistory();
    ~clLocalHistory() override;

    /// Keep what was typed and not saved, before the editor takes the text of the disk. False: it was not kept
    bool KeepUnsaved(const wxString& path, const wxString& text);

private:
    void OnInitDone(wxCommandEvent& event);
    void OnBeforeSave(clCommandEvent& event);
    void OnFileSaved(clCommandEvent& event);
    void OnFileSavedAs(clFileSystemEvent& event);
    void OnFileRenamed(clFileSystemEvent& event);
    void OnPathMoved(clFileSystemEvent& event);
    void OnEditorContextMenu(clContextMenuEvent& event);
    void OnFolderContextMenu(clContextMenuEvent& event);
    void OnShowHistory(wxCommandEvent& event);
    void OnRestoreDeleted(wxCommandEvent& event);
    void OnRestoreDeletedInFolder(wxCommandEvent& event);

    void Add(const wxString& path, clLocalHistoryStore::Kind kind);
    void ShowHistory(const wxString& path);
    /// Let the user pick a deleted file. `folder` can be empty: show all of them
    void RestoreDeleted(const wxString& folder);
    void Restore(const clLocalHistoryStore::Version& version, const wxString& path);
    void Compare(const clLocalHistoryStore::Version& version, const wxString& path);

    clLocalHistoryStore m_store;
    /// The folder of the last context menu
    wxString m_folder;
};
