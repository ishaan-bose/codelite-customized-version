//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// Copyright            : (C) 2015 Eran Ifrah
// File name            : clTreeCtrlPanel.h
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

#include "DataViewTypeHelper.h"
#include "bitmap_loader.h"
#include "clEnhancedToolBar.hpp"
#include "clFileSystemEvent.h"
#include "clFileViewerTreeCtrl.h"
#include "clToolBar.h"
#include "cl_command_event.h"
#include "cl_config.h"
#include "imanager.h"
#include "wxcrafter_plugin.hpp"

#include <filesystem>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>
#include <wx/timer.h>

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverloaded-virtual"
#endif

class clTreeCtrlPanelDefaultPage;
class WXDLLIMPEXP_SDK clTreeCtrlPanel : public clTreeCtrlPanelBase
{
public:
    enum {
        kShowHiddenFiles = (1 << 0),
        kShowHiddenFolders = (1 << 1),
        kLinkToEditor = (1 << 2),
        kShowRootFullPath = (1 << 3),
    };

    clTreeCtrlPanel(wxWindow* parent);
    ~clTreeCtrlPanel() override;

    /**
     * @brief getter for the toolbar
     */
    wxAuiToolBar* GetToolBar() { return m_toolbar; }

    /**
     * @brief set the tree options
     */
    void SetOptions(int options) { m_options = options; }

    /**
     * @brief set the new file template (default is "Untitled.txt")
     */
    void SetNewFileTemplate(const wxString& newfile, size_t charsToHighlight);

    void SetViewName(const wxString& viewName) { this->m_viewName = viewName; }
    const wxString& GetViewName() const { return m_viewName; }

    clConfig* GetConfig() { return m_config; }

    /**
     * @brief clear the view (i.e. close all top level folders)
     */
    void Clear();

    /**
     * @brief set exclude file pattern. Excluded files will not be shown in the tree
     * @param excludeFilePatterns
     */
    void SetExcludeFilePatterns(const wxString& excludeFilePatterns)
    {
        this->m_excludeFilePatterns = excludeFilePatterns;
    }

    const wxString& GetExcludeFilePatterns() const { return m_excludeFilePatterns; }

    /**
     * @brief return the configuration tool used for storing information about
     * this tree. Override it to provide a custom configuration tool
     */
    void SetConfig(clConfig* config) { this->m_config = config; }

    /**
     * @brief add top level folder
     */
    void AddFolder(const wxString& path);

    /**
     * @brief return an info about the selected items in the tree
     * @return
     */
    TreeItemInfo GetSelectedItemInfo();

    /**
     * @brief return 2 arrays of the selected items
     * @param folders [output]
     * @param files [output]
     */
    void GetSelections(wxArrayString& folders, wxArrayString& files);

    /**
     * @brief select a given filename in the tree. Expand the tree if needed
     */
    bool ExpandToFile(const wxFileName& filename);

    /**
     * @brief return true if a folder is opened in this view
     */
    bool IsFolderOpened() const;

    /**
     * @brief refresh the entire tree, unconditionally
     */
    void RefreshTree();

    /**
     * @brief refresh the selected nodes in the tree
     */
    void RefreshSelections();

protected:
    void ToggleView();
    void RefreshNonTopLevelFolder(const wxDataViewItem& item);
    virtual void OnLinkEditor(wxCommandEvent& event);
    virtual void OnLinkEditorUI(wxUpdateUIEvent& event);
    void OnFilesCreated(clFileSystemEvent& event);

    /// Update the tree when files were created or deleted outside of CodeLite. The selection and the expanded folders
    /// stay as they are
    void OnRefreshTimer(wxTimerEvent& event);
    void UpdateChangedFolders(const wxDataViewItem& parent);
    void SyncFolder(const wxDataViewItem& item);
    bool IsPathVisible(const wxFileName& path, bool is_folder) const;

    void UpdateItemDeleted(const wxDataViewItem& item);
    void GetTopLevelFolders(wxArrayString& paths, wxDataViewItemArray& items) const;

    /**
     * @brief ensure that item is selected (single selection)
     */
    void SelectItem(const wxDataViewItem& item);
    /**
     * @brief return list of selected files and folders. In addition return the
     * tree ctrl items. You can always assume that the folders and the folderItems are of the same
     * size. Same for the file arrays
     */
    void GetSelections(wxArrayString& folders,
                       wxDataViewItemArray& folderItems,
                       wxArrayString& files,
                       wxDataViewItemArray& fileItems);

    // void version of the expandToFile, so it can be called with CallAfter
    void ExpandToFileVoid(const wxFileName& fn);

    // Make the event handler functions virtual
    // so any subclass could override them
    virtual void OnActiveEditorChanged(wxCommandEvent& event);
    virtual void OnFindInFilesShowing(clFindInFilesEvent& event);
    virtual void OnInitDone(wxCommandEvent& event);
    void OnContextMenu(wxDataViewEvent& event) override;
    void DoContextMenu(const wxDataViewItem& item);
    void OnItemActivated(wxDataViewEvent& event) override;
    void OnItemExpanding(wxDataViewEvent& event) override;
    void OnFileClicked(wxDataViewEvent& event);
    void OnItemsDropped(wxDataViewEvent& event);
    void OnItemRenamed(wxDataViewEvent& event);
    void OnTreeKeyDown(wxKeyEvent& event);
    void OnUndoMove(wxCommandEvent& event);
    void AddUndoMoveItem(wxMenu* menu);
    virtual void OnCloseFolder(wxCommandEvent& event);
    virtual void OnNewFolder(wxCommandEvent& event);
    virtual void OnNewFile(wxCommandEvent& event);
    virtual void OnOpenFile(wxCommandEvent& event);
    virtual void OnOpenWithDefaultApplication(wxCommandEvent& event);
    virtual void OnRenameFile(wxCommandEvent& event);
    virtual void OnDeleteSelections(wxCommandEvent& event);
    virtual void OnRenameFolder(wxCommandEvent& event);
    virtual void OnFindInFilesFolder(wxCommandEvent& event);
    virtual void OnOpenContainingFolder(wxCommandEvent& event);
    virtual void OnOpenShellFolder(wxCommandEvent& event);
    virtual void OnFolderDropped(clCommandEvent& event);
    virtual void OnRefresh(wxCommandEvent& event);
    virtual bool LoadPersistentFolders() const { return true; }

    void OnOpenFolder(wxCommandEvent& event);
    // Helpers
    // isNativeExpandEvent must be true only when called from OnItemExpanding(): in that case the
    // native control is already in the middle of expanding "parent", so we must not call
    // GetTreeCtrl()->Expand() again on it - doing so re-enters the control's expand logic for the
    // same node and corrupts its internal open/closed bookkeeping (the node ends up reporting as
    // expanded while still rendered collapsed, or vice versa).
    void DoExpandItem(const wxDataViewItem& parent, bool expand, bool isNativeExpandEvent = false);

    bool IsTopLevelFolder(const wxDataViewItem& item);

    clTreeCtrlData* GetItemData(const wxDataViewItem& item) const;
    wxDataViewItem DoAddFolder(const wxDataViewItem& parent, const wxString& path);
    wxDataViewItem DoAddFile(const wxDataViewItem& parent, const wxString& path);
    void DoCloseFolder(const wxDataViewItem& item);

    /// Rename the file or the folder on the disk and in the tree. Tells the user when it is not possible
    bool RenameItem(const wxDataViewItem& item, const wxString& new_name);
    /// Move a file or a folder on the disk, and tell the others. Returns an error, or an empty string
    wxString MovePath(const wxString& from, const wxString& to);
    /// Read the folder again, if it is visible in the tree
    void SyncPath(const wxString& folder);

    std::vector<std::pair<wxString, wxString>> m_lastMoves; // from -> to
    clConfig* m_config = nullptr;
    wxString m_viewName;
    clTreeCtrlPanelDefaultPage* m_defaultView = nullptr;
    wxString m_newfileTemplate;
    size_t m_newfileTemplateHighlightLen = 0;
    int m_options = (kShowHiddenFiles | kShowHiddenFolders | kLinkToEditor);
    wxAuiToolBar* m_toolbar = nullptr;
    wxString m_excludeFilePatterns;
    std::unique_ptr<DataViewTypeHelper> m_typeHelper;
    /// When each folder of the tree was changed on the disk, as of the last check
    std::unordered_map<wxString, std::filesystem::file_time_type> m_folderTimes;
    wxTimer m_refreshTimer;
};

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
