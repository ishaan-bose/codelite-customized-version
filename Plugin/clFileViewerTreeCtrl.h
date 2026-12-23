//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// Copyright            : (C) 2015 Eran Ifrah
// File name            : clFileViewerTreeCtrl.h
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

#include "aui/clDropHint.hpp"
#include "clDragGuard.hpp"
#include "codelite_exports.h"

#include <memory>
#include <unordered_map>
#include <vector>
#include <wx/dataview.h>
#include <wx/eventfilter.h>
#include <wx/filename.h>
#include <wx/timer.h>

/**
 * @class clTreeNodeIndex
 * @brief a helper class for fast searching a folder in the tree view
 */
class WXDLLIMPEXP_SDK clTreeNodeIndex
{
    std::unordered_map<wxString, wxDataViewItem> m_children;

public:
    clTreeNodeIndex() = default;
    virtual ~clTreeNodeIndex() = default;

    wxDataViewItem Find(const wxString& path);
    void Add(const wxString& path, const wxDataViewItem& item);
    void Delete(const wxString& name);

    /**
     * @brief clear the index content
     */
    void Clear() { m_children.clear(); }
};

// Item data class
class WXDLLIMPEXP_SDK clTreeCtrlData : public wxClientData
{
public:
    enum eKind {
        kDummy = -1,
        kRoot,   // the hidden root folder
        kFile,   // a file
        kFolder, // a folder
    };
    eKind m_kind;
    // If file, contains the fullpath otherwise, contains the path
    wxString m_path;
    wxString m_name;
    std::unique_ptr<clTreeNodeIndex> m_index;

public:
    clTreeCtrlData(eKind kind)
        : m_kind(kind)
    {
        if (IsFolder()) {
            m_index = std::make_unique<clTreeNodeIndex>();
        }
    }
    ~clTreeCtrlData() override = default;

    clTreeNodeIndex* GetIndex() { return m_index.get(); }

    void SetKind(const eKind& kind) { this->m_kind = kind; }
    const eKind& GetKind() const { return m_kind; }

    /**
     * @brief set the path and update the display name
     */
    void SetPath(const wxString& path)
    {
        this->m_path = path;
        if (IsFolder()) {
            wxFileName fn(m_path, "");
            if (fn.GetDirCount()) {
                m_name = fn.GetDirs().Last();
            } else {
                m_name = m_path;
            }
        } else if (IsFile()) {
            wxFileName fn(m_path);
            m_name = fn.GetFullName();
        } else {
            m_name = wxEmptyString;
        }
    }

    /**
     * @brief return the item's path. if it is a folder, return the folder path. If it is a file
     * return the file's fullpath
     */
    const wxString& GetPath() const { return m_path; }

    /**
     * @brief return the display name
     */
    const wxString& GetName() const { return m_name; }

    // Aliases
    bool IsFolder() const { return m_kind == kFolder; }
    bool IsFile() const { return m_kind == kFile; }
    bool IsDummy() const { return m_kind == kDummy; }
    bool IsRoot() const { return m_kind == kRoot; }
};

/// The tree of files and folders. A click anywhere on a folder opens or closes it. The rest is up to the owner:
/// - wxEVT_FILE_TREE_CLICKED: a file was clicked, without Ctrl or Shift
/// - wxEVT_FILE_TREE_DROPPED: GetDraggedPaths() were dragged to the folder event.GetValue() (a path), see AllowMove()
/// - wxEVT_FILE_TREE_RENAMED: the user typed a new name (event.GetValue()) for event.GetItem(), see StartRename()
class WXDLLIMPEXP_SDK clFileViewerTreeCtrl : public wxDataViewTreeCtrl, public wxEventFilter
{
    // Client data for the (invisible) root item, which has no wxDataViewItem of its own.
    // Holds the index used for locating top level folders.
    clTreeCtrlData m_rootData{clTreeCtrlData::kRoot};

    bool ShouldComeBefore(clTreeCtrlData* a, clTreeCtrlData* b) const;
    /// Replace the bitmaps of the items below `parent`: each bitmap of `old_images` by the new one at the same index
    void UpdateItemIcons(const wxDataViewItem& parent, const wxWithImages::Images& old_images);
    /// The images of SetBitmaps()
    wxWithImages::Images m_itemImages;
    wxDataViewItem InsertSorted(const wxDataViewItem& parent,
                                const wxString& text,
                                int icon,
                                int expandedIcon,
                                bool isContainer,
                                wxClientData* data);
    void OnLeftDown(wxMouseEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    void OnLeftDClick(wxMouseEvent& event);
    void OnMotion(wxMouseEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnDragTimer(wxTimerEvent& event);
    void OnEditingDone(wxDataViewEvent& event);
    /// Esc cancels a drag, wherever the keyboard focus is
    int FilterEvent(wxEvent& event) override;

    /// `pt` is a position in the content of the list, as in the mouse events. It includes the horizontal scroll
    wxDataViewItem GetItemAt(const wxPoint& pt) const;
    /// The item at a position on the screen
    wxDataViewItem GetItemAtScreen(const wxPoint& screen_pt) const;
    bool CanDropInto(const wxString& folder) const;
    /// An item is deleted: do not use the saved ones anymore
    void ForgetItems();
    void SendTreeEvent(wxEventType type, const wxDataViewItem& item, const wxString& text = wxEmptyString);
    void SelectOnly(const wxDataViewItem& item);
    void UpdateDrag();
    void EndDrag(bool drop);
    wxRect GetRowOnScreen(const wxDataViewItem& item) const;

    wxDataViewItem m_pressed;        // the item under the mouse when the button went down
    wxPoint m_pressedAt;             // on the screen
    bool m_pressedSelection = false; // the pressed item is a part of a larger selection
    bool m_wasExpanded = false;
    bool m_dragging = false;
    bool m_allowMove = false;
    bool m_editing = false;
    wxDataViewItem m_dropTarget;
    wxDataViewItem m_hoverFolder; // it opens when the mouse waits on it
    wxLongLong m_hoverSince;
    std::unique_ptr<clDropHint> m_hint;
    wxTimer m_dragTimer;
    clDragGuard m_dragGuard;
    wxArrayString m_draggedPaths; // saved when the drag starts: the selection can change later
    size_t m_deletions = 0;

public:
    clFileViewerTreeCtrl(wxWindow* parent,
                         wxWindowID id = wxID_ANY,
                         const wxPoint& pos = wxDefaultPosition,
                         const wxSize& size = wxDefaultSize,
                         long style = wxDV_MULTIPLE | wxDV_ROW_LINES | wxDV_NO_HEADER | wxBORDER_STATIC);
    ~clFileViewerTreeCtrl() override;

    /// Can the user drag the files to another folder?
    void AllowMove(bool allow) { m_allowMove = allow; }

    /// Edit the name of the item in its place. Enter or a click elsewhere keeps the new name, Esc cancels
    void StartRename(const wxDataViewItem& item);
    bool IsRenaming() const { return m_editing; }

    /// Is the user busy with the tree? (Do not change it then)
    bool IsBusy() const { return m_dragging || m_editing; }

    /// The files and folders of the last drag
    const wxArrayString& GetDraggedPaths() const { return m_draggedPaths; }

    void DeleteItem(const wxDataViewItem& item)
    {
        ForgetItems();
        wxDataViewTreeCtrl::DeleteItem(item);
    }
    void DeleteChildren(const wxDataViewItem& item)
    {
        ForgetItems();
        wxDataViewTreeCtrl::DeleteChildren(item);
    }
    void DeleteAllItems()
    {
        ForgetItems();
        wxDataViewTreeCtrl::DeleteAllItems();
    }

    /// The folder of `item`: the item itself, or the parent of a file
    wxDataViewItem GetFolderOf(const wxDataViewItem& item) const;

    /**
     * @brief the (invisible) root item. Top level folders are direct children of this item
     */
    wxDataViewItem GetRootItem() const { return wxDataViewItem(); }

    /**
     * @brief return the client data associated with an item. If item is the (invisible) root item,
     * return the synthetic root data instead (used for the top-level folders index)
     */
    clTreeCtrlData* GetItemData(const wxDataViewItem& item) const
    {
        return item.IsOk() ? static_cast<clTreeCtrlData*>(wxDataViewTreeCtrl::GetItemData(item))
                           : const_cast<clTreeCtrlData*>(&m_rootData);
    }

    bool ItemHasChildren(const wxDataViewItem& item) const { return GetChildCount(item) > 0; }

    /**
     * @brief associate bitmap vector with this tree, used as the source for icon indices
     */
    void SetBitmaps(std::vector<wxBitmap>* bitmaps);

    /**
     * @brief append a new file item, keeping the folders/hidden/case-insensitive sort order
     */
    wxDataViewItem InsertFileSorted(const wxDataViewItem& parent, const wxString& text, int icon, wxClientData* data)
    {
        return InsertSorted(parent, text, icon, wxWithImages::NO_IMAGE, false, data);
    }

    /**
     * @brief append a new folder item, keeping the folders/hidden/case-insensitive sort order
     */
    wxDataViewItem InsertFolderSorted(
        const wxDataViewItem& parent, const wxString& text, int icon, int expandedIcon, wxClientData* data)
    {
        return InsertSorted(parent, text, icon, expandedIcon, true, data);
    }
};

wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_FILE_TREE_CLICKED, wxDataViewEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_FILE_TREE_DROPPED, wxDataViewEvent);
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_FILE_TREE_RENAMED, wxDataViewEvent);
