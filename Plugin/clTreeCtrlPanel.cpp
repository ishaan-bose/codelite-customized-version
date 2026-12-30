#include "clTreeCtrlPanel.h"

#include "clAuiToolBarArt.h"
#include "clFileOrFolderDropTarget.h"
#include "clFileSystemEvent.h"
#include "clStartPanel.hpp"
#include "clTreeCtrlPanelDefaultPage.h"
#include "clWorkspaceView.h"
#include "cl_config.h"
#include "codelite_events.h"
#include "drawingutils.h"
#include "editor_config.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "macros.h"
#include "resources/clXmlResource.hpp"

#include <algorithm>
#include <wx/app.h>
#include <wx/dialog.h>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/menu.h>
#include <wx/richmsgdlg.h>
#include <wx/utils.h>
#include <wx/weakref.h>
#include <wx/wupdlock.h>
#include <wx/xrc/xmlres.h>

namespace
{
// How often to look for new and deleted files, in milliseconds
constexpr int kRefreshInterval = 1000;

void collapse_all_children(clFileViewerTreeCtrl* tree, const wxDataViewItem& parent)
{
    int count = tree->GetChildCount(parent);
    for (int i = 0; i < count; ++i) {
        wxDataViewItem child = tree->GetNthChild(parent, i);
        collapse_all_children(tree, child);
        tree->Collapse(child);
    }
}

bool should_colour_item_in_gray(clTreeCtrlData* entry)
{
    if (!entry)
        return false;

    if (FileUtils::IsHidden(entry->GetPath()))
        return true;

    if (entry->IsFolder()) {
        // folders with CMakeCache.txt are build folders and are treated
        // as non interesting folders
        wxFileName cmake_cache(entry->GetPath(), "CMakeCache.txt");
        if (cmake_cache.FileExists()) {
            return true;
        }
    }
    return false;
}
} // namespace

clTreeCtrlPanel::clTreeCtrlPanel(wxWindow* parent)
    : clTreeCtrlPanelBase(parent)
    , m_newfileTemplate("Untitled.txt")
    , m_newfileTemplateHighlightLen(wxStrlen("Untitled"))
{
    int style = DrawingUtils::IsThemeDark() ? wxAUI_TB_DEFAULT_STYLE : wxAUI_TB_PLAIN_BACKGROUND;
    m_toolbar = new wxAuiToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, style);
    m_toolbar->SetArtProvider(new clAuiToolBarArt());
    GetSizer()->Insert(0, m_toolbar, 0, wxEXPAND);
    ::AdjustDataViewAlternateColour(GetTreeCtrl());

    auto images = clGetManager()->GetStdIcons();
    clAuiToolBarArt::AddTool(
        m_toolbar, XRCID("link_editor"), _("Link Editor"), images->LoadBitmap("link_editor"), "", wxITEM_CHECK);
    clAuiToolBarArt::AddTool(
        m_toolbar, XRCID("collapse_folders"), _("Fold Tree"), images->LoadBitmap("fold"), "", wxITEM_NORMAL);

    Bind(
        wxEVT_TOOL,
        [this](wxCommandEvent& e) {
            e.Skip();
            collapse_all_children(m_treeCtrl, m_treeCtrl->GetRootItem());
        },
        XRCID("collapse_folders"));

    m_toolbar->Realize();
    m_toolbar->Bind(wxEVT_TOOL, &clTreeCtrlPanel::OnLinkEditor, this, XRCID("link_editor"));
    m_toolbar->Bind(wxEVT_UPDATE_UI, &clTreeCtrlPanel::OnLinkEditorUI, this, XRCID("link_editor"));

    // Allow DnD
    SetDropTarget(new clFileOrFolderDropTarget(this));
    GetTreeCtrl()->SetDropTarget(new clFileOrFolderDropTarget(this));
    Bind(wxEVT_DND_FOLDER_DROPPED, &clTreeCtrlPanel::OnFolderDropped, this);
    GetTreeCtrl()->AllowMove(true);
    GetTreeCtrl()->Bind(wxEVT_FILE_TREE_CLICKED, &clTreeCtrlPanel::OnFileClicked, this);
    GetTreeCtrl()->Bind(wxEVT_FILE_TREE_DROPPED, &clTreeCtrlPanel::OnItemsDropped, this);
    GetTreeCtrl()->Bind(wxEVT_FILE_TREE_RENAMED, &clTreeCtrlPanel::OnItemRenamed, this);
    GetTreeCtrl()->Bind(wxEVT_CHAR_HOOK, &clTreeCtrlPanel::OnTreeKeyDown, this);
    GetTreeCtrl()->SetBitmaps(clBitmaps::Get().GetLoader()->GetStandardMimeBitmapListPtr());

    // Bind and respond to the bitmaps-updated event
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, [this, self = wxWeakRef<wxWindow>(this)](clCommandEvent& event) {
        event.Skip();
        if (!self) {
            // This window was deleted
            return;
        }
        GetTreeCtrl()->SetBitmaps(clBitmaps::Get().GetLoader()->GetStandardMimeBitmapListPtr());
        GetTreeCtrl()->Refresh();
    });

    EventNotifier::Get()->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &clTreeCtrlPanel::OnActiveEditorChanged, this);
    EventNotifier::Get()->Bind(wxEVT_INIT_DONE, &clTreeCtrlPanel::OnInitDone, this);
    EventNotifier::Get()->Bind(wxEVT_FINDINFILES_DLG_SHOWING, &clTreeCtrlPanel::OnFindInFilesShowing, this);
    EventNotifier::Get()->Bind(wxEVT_FILE_CREATED, &clTreeCtrlPanel::OnFilesCreated, this);
    m_defaultView = new clTreeCtrlPanelDefaultPage(this);
    GetSizer()->Add(m_defaultView, 1, wxEXPAND);
    GetTreeCtrl()->Hide();
#ifdef __WXMSW__
    GetTreeCtrl()->SetIndent(16);
#endif
    m_typeHelper = std::make_unique<DataViewTypeHelper>(GetTreeCtrl());

    m_refreshTimer.SetOwner(this);
    Bind(wxEVT_TIMER, &clTreeCtrlPanel::OnRefreshTimer, this, m_refreshTimer.GetId());
    m_refreshTimer.StartOnce(kRefreshInterval);
}

clTreeCtrlPanel::~clTreeCtrlPanel()
{
    m_refreshTimer.Stop();
    Unbind(wxEVT_TIMER, &clTreeCtrlPanel::OnRefreshTimer, this, m_refreshTimer.GetId());
    Unbind(wxEVT_DND_FOLDER_DROPPED, &clTreeCtrlPanel::OnFolderDropped, this);
    m_toolbar->Unbind(wxEVT_TOOL, &clTreeCtrlPanel::OnLinkEditor, this, XRCID("link_editor"));
    m_toolbar->Unbind(wxEVT_UPDATE_UI, &clTreeCtrlPanel::OnLinkEditorUI, this, XRCID("link_editor"));
    EventNotifier::Get()->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &clTreeCtrlPanel::OnActiveEditorChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_INIT_DONE, &clTreeCtrlPanel::OnInitDone, this);
    EventNotifier::Get()->Unbind(wxEVT_FINDINFILES_DLG_SHOWING, &clTreeCtrlPanel::OnFindInFilesShowing, this);
    EventNotifier::Get()->Unbind(wxEVT_FILE_CREATED, &clTreeCtrlPanel::OnFilesCreated, this);
}

void clTreeCtrlPanel::OnContextMenu(wxDataViewEvent& event)
{
    // Use the DataView context-menu event (not wxEVT_RIGHT_DOWN) so trackpad /
    // gesture context menus also update the selection correctly.
    wxDataViewItem item = event.GetItem();
    CHECK_ITEM_RET(item);

    // If the current item is NOT selected, unselect everything and select it.
    // otherwise, leave it as is.
    if (!GetTreeCtrl()->IsSelected(item)) {
        GetTreeCtrl()->UnselectAll();
        GetTreeCtrl()->Select(item);
    }
    // "New File" and others use the current item. The right button does not change it
    GetTreeCtrl()->SetCurrentItem(item);
    DoContextMenu(item);
}

void clTreeCtrlPanel::DoContextMenu(const wxDataViewItem& item)
{
    CHECK_ITEM_RET(item);

    clTreeCtrlData* cd = GetItemData(item);
    if (cd && cd->IsFolder()) {
        // Prepare a folder context menu
        std::unique_ptr<wxMenu> menu{clXmlResource::Get().LoadMenu("file_explorer_folder_menu")};
        // Handle conditional menu items based on IsTopLevelFolder()
        if (IsTopLevelFolder(item)) {
            // Disable items for top-level folders
            menu->Enable(XRCID("tree_ctrl_delete_folder"), false);
            menu->Enable(XRCID("tree_ctrl_rename_folder"), false);
        } else {
            // Disable items for non top-level folders
            menu->Enable(XRCID("tree_ctrl_close_folder"), false);
        }

        menu->Bind(
            wxEVT_MENU,
            [cd](wxCommandEvent& event) {
                event.Skip();
                CHECK_PTR_RET(cd);
                ::CopyToClipboard(cd->GetPath());
                clGetManager()->SetStatusMessage(_("Path copied to clipboard"));
            },
            XRCID("copy-path"));

        // Now that we added the basic menu, let the plugin
        // adjust it
        wxArrayString files, folders;
        GetSelections(folders, files);

        clContextMenuEvent dirMenuEvent(wxEVT_CONTEXT_MENU_FOLDER);
        dirMenuEvent.SetEventObject(this);
        dirMenuEvent.SetMenu(menu.get());
        dirMenuEvent.SetPath(cd->GetPath());
        EventNotifier::Get()->ProcessEvent(dirMenuEvent);

        // Connect events
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnCloseFolder, this, XRCID("tree_ctrl_close_folder"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnNewFolder, this, XRCID("tree_ctrl_new_folder"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnNewFile, this, XRCID("tree_ctrl_new_file"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnDeleteSelections, this, XRCID("tree_ctrl_delete_folder"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnRenameFolder, this, XRCID("tree_ctrl_rename_folder"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnFindInFilesFolder, this, XRCID("tree_ctrl_find_in_files_folder"));
        menu->Bind(
            wxEVT_MENU, &clTreeCtrlPanel::OnOpenContainingFolder, this, XRCID("tree_ctrl_open_containig_folder"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnOpenShellFolder, this, XRCID("tree_ctrl_open_shell_folder"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnRefresh, this, wxID_REFRESH);
        AddUndoMoveItem(menu.get());
        PopupMenu(menu.get());

    } else if (cd && cd->IsFile()) {
        // File context menu
        // Prepare a folder context menu
        std::unique_ptr<wxMenu> menu{clXmlResource::Get().LoadMenu("file_explorer_file_menu")};

        menu->Bind(
            wxEVT_MENU,
            [cd](wxCommandEvent& event) {
                event.Skip();
                CHECK_PTR_RET(cd);
                ::CopyToClipboard(cd->GetPath());
                clGetManager()->SetStatusMessage(_("Path copied to clipboard"));
            },
            XRCID("copy-path"));

        // Now that we added the basic menu, let the plugin
        // adjust it
        wxArrayString files, folders;
        GetSelections(folders, files);

        clContextMenuEvent fileMenuEvent(wxEVT_CONTEXT_MENU_FILE);
        fileMenuEvent.SetEventObject(this);
        fileMenuEvent.SetMenu(menu.get());
        fileMenuEvent.SetStrings(files);
        EventNotifier::Get()->ProcessEvent(fileMenuEvent);

        // Connect events
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnOpenFile, this, XRCID("tree_ctrl_open_file"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnRenameFile, this, XRCID("tree_ctrl_rename_file"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnDeleteSelections, this, XRCID("tree_ctrl_delete_file"));
        menu->Bind(
            wxEVT_MENU, &clTreeCtrlPanel::OnOpenWithDefaultApplication, this, XRCID("tree_ctrl_open_with_default_app"));
        menu->Bind(
            wxEVT_MENU, &clTreeCtrlPanel::OnOpenContainingFolder, this, XRCID("tree_ctrl_open_containig_folder"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnOpenShellFolder, this, XRCID("tree_ctrl_open_shell_folder"));
        AddUndoMoveItem(menu.get());
        PopupMenu(menu.get());

    } else {
        // context menu elsewhere
        wxMenu menu;
        menu.Append(XRCID("open_folder_default_page"), _("Open Folder..."));
        menu.Bind(wxEVT_MENU, &clTreeCtrlPanel::OnOpenFolder, this, XRCID("open_folder_default_page"));
        PopupMenu(&menu);
    }
}

void clTreeCtrlPanel::OnItemActivated(wxDataViewEvent& event)
{
    event.Skip();

    // Folders: expand/collapse is handled by a click and by the Left/Right keys on
    // the tree itself. Activation only opens files.
    clTreeCtrlData* cd = GetItemData(event.GetItem());
    if (cd && cd->IsFolder()) {
        return;
    }

    wxCommandEvent dummy;
    OnOpenFile(dummy);
}

void clTreeCtrlPanel::OnItemExpanding(wxDataViewEvent& event)
{
    event.Skip();
    wxDataViewItem item = event.GetItem();
    CHECK_ITEM_RET(item);
    DoExpandItem(item, true, /*isNativeExpandEvent=*/true);
}

void clTreeCtrlPanel::OnFolderDropped(clCommandEvent& event)
{
    const wxArrayString& folders = event.GetStrings();
    for (size_t i = 0; i < folders.size(); ++i) {
        AddFolder(folders.Item(i));
        clStartPanel::AddRecentFolder(folders.Item(i));
    }
    ::clGetManager()->GetWorkspaceView()->SelectPage(GetViewName());
}

void clTreeCtrlPanel::DoExpandItem(const wxDataViewItem& parent, bool expand, bool isNativeExpandEvent)
{
    clTreeCtrlData* cd = GetItemData(parent);
    CHECK_PTR_RET(cd);

    // we only know how to expand folders...
    if (!cd->IsFolder())
        return;
    wxString folderPath = cd->GetPath();

    if (!m_treeCtrl->ItemHasChildren(parent))
        return;
    // Test the first item for dummy

    wxDataViewItem child = m_treeCtrl->GetNthChild(parent, 0);
    CHECK_ITEM_RET(child);

    cd = GetItemData(child);
    CHECK_PTR_RET(cd);

    // If not dummy - already expanded do nothing here
    if (!cd->IsDummy())
        return;

    m_treeCtrl->DeleteItem(child);
    cd = nullptr;

    // Get the top level folders
    wxDir dir(folderPath);
    if (!dir.IsOpened())
        return;
    wxBusyCursor bc;
    wxString filename;
    bool cont = dir.GetFirst(&filename, wxEmptyString);
    while (cont) {
        wxFileName fullpath(folderPath, filename);
        const bool is_folder = wxFileName::DirExists(fullpath.GetFullPath());
        if (IsPathVisible(fullpath, is_folder)) {
            // These functions do not add the same item twice
            if (is_folder) {
                DoAddFolder(parent, fullpath.GetFullPath());
            } else {
                DoAddFile(parent, fullpath.GetFullPath());
            }
        }
        cont = dir.GetNext(&filename);
    }

    // Sort the parent
    if (GetTreeCtrl()->ItemHasChildren(parent)) {
        if (expand && !isNativeExpandEvent) {
            // When called from OnItemExpanding(), the native control is already in the process of
            // expanding "parent" for us; calling Expand() again here would re-enter its expand
            // logic for the same node (see the comment on the declaration for details).
            GetTreeCtrl()->Expand(parent);
        }
        if (!GetTreeCtrl()->IsBusy()) {
            // During a drag, a folder opens when the mouse waits on it: keep the selection
            SelectItem(parent);
        }
    }
}

bool clTreeCtrlPanel::IsPathVisible(const wxFileName& path, bool is_folder) const
{
    if (!(m_options & (is_folder ? kShowHiddenFolders : kShowHiddenFiles)) && FileUtils::IsHidden(path)) {
        return false;
    }
    return is_folder || m_excludeFilePatterns.empty() || !FileUtils::WildMatch(m_excludeFilePatterns, path);
}

void clTreeCtrlPanel::OnRefreshTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    // Do not change the tree while a dialog is open: the code that opened it can hold items of the tree
    const bool has_dialog = std::any_of(wxTopLevelWindows.begin(), wxTopLevelWindows.end(), [](wxWindow* window) {
        auto dialog = dynamic_cast<wxDialog*>(window);
        return dialog && dialog->IsModal();
    });
    if (!has_dialog && !wxGetMouseState().LeftIsDown() && !GetTreeCtrl()->IsBusy() &&
        GetTreeCtrl()->IsShownOnScreen()) {
        UpdateChangedFolders(GetTreeCtrl()->GetRootItem());
    }
    m_refreshTimer.StartOnce(kRefreshInterval);
}

void clTreeCtrlPanel::UpdateChangedFolders(const wxDataViewItem& parent)
{
    // The folders are before the files. Take a copy: the loop below changes the tree
    wxDataViewItemArray folders;
    const int count = GetTreeCtrl()->GetChildCount(parent);
    for (int i = 0; i < count; ++i) {
        wxDataViewItem child = GetTreeCtrl()->GetNthChild(parent, i);
        clTreeCtrlData* data = GetItemData(child);
        if (!data || !data->IsFolder()) {
            break;
        }
        folders.Add(child);
    }

    for (const wxDataViewItem& folder : folders) {
        if (GetTreeCtrl()->GetChildCount(folder) > 0) {
            clTreeCtrlData* first_child = GetItemData(GetTreeCtrl()->GetNthChild(folder, 0));
            if (first_child && first_child->IsDummy()) {
                // Never expanded: the content is read when the user expands it
                continue;
            }
        }

        const wxString path = GetItemData(folder)->GetPath();
        std::error_code error;
        const auto time = std::filesystem::last_write_time(path.ToStdWstring(), error);
        if (error) {
            // Deleted: the update of its parent removed it, unless it is a top level folder
            continue;
        }
        auto [iter, is_new] = m_folderTimes.try_emplace(path, time);
        if (is_new || iter->second != time) {
            iter->second = time;
            SyncFolder(folder);
        }
        UpdateChangedFolders(folder);
    }
}

void clTreeCtrlPanel::SyncFolder(const wxDataViewItem& item)
{
    const wxString folder_path = GetItemData(item)->GetPath();
    wxDir dir(folder_path);
    if (!dir.IsOpened()) {
        return;
    }

    std::unordered_map<wxString, bool> entries; // name -> is a folder
    wxString filename;
    for (bool cont = dir.GetFirst(&filename); cont; cont = dir.GetNext(&filename)) {
        wxFileName path(folder_path, filename);
        const bool is_folder = wxFileName::DirExists(path.GetFullPath());
        if (IsPathVisible(path, is_folder)) {
            entries.insert({filename, is_folder});
        }
    }

    // Remove what is not there anymore (or changed from a file to a folder), and keep the rest
    for (int i = GetTreeCtrl()->GetChildCount(item) - 1; i >= 0; --i) {
        wxDataViewItem child = GetTreeCtrl()->GetNthChild(item, i);
        clTreeCtrlData* data = GetItemData(child);
        if (!data) {
            continue;
        }
        auto iter = entries.find(data->GetName());
        if (iter != entries.end() && iter->second == data->IsFolder()) {
            entries.erase(iter);
        } else {
            UpdateItemDeleted(child);
            GetTreeCtrl()->DeleteItem(child);
        }
    }

    // What is left is new
    for (const auto& [name, is_folder] : entries) {
        const wxString path = wxFileName(folder_path, name).GetFullPath();
        if (is_folder) {
            DoAddFolder(item, path);
        } else {
            DoAddFile(item, path);
        }
    }
}

clTreeCtrlData* clTreeCtrlPanel::GetItemData(const wxDataViewItem& item) const { return m_treeCtrl->GetItemData(item); }

void clTreeCtrlPanel::AddFolder(const wxString& path)
{
    wxDataViewItem itemFolder = DoAddFolder(GetTreeCtrl()->GetRootItem(), path);
    DoExpandItem(itemFolder, false);
    ToggleView();
}

wxDataViewItem clTreeCtrlPanel::DoAddFile(const wxDataViewItem& parent, const wxString& path)
{
    wxFileName filename(path);
    clTreeCtrlData* parentData = GetItemData(parent);
    if (!parentData) {
        return wxDataViewItem();
    }
    if (parentData->GetIndex()) {
        wxDataViewItem cachedItem = parentData->GetIndex()->Find(filename.GetFullName());
        if (cachedItem.IsOk()) {
            // the item already exists, return it
            return cachedItem;
        }
    }

    clTreeCtrlData* cd = new clTreeCtrlData(clTreeCtrlData::kFile);
    cd->SetPath(filename.GetFullPath());

    bool isHidden = should_colour_item_in_gray(cd);
    int imgIdx = clBitmaps::Get().GetLoader()->GetMimeImageId(filename.GetFullName(), isHidden);
    if (imgIdx == wxNOT_FOUND) {
        imgIdx = clBitmaps::Get().GetLoader()->GetMimeImageId(FileExtManager::TypeText, isHidden);
    }

    wxString fullname = filename.GetFullName();
    wxDataViewItem fileItem = GetTreeCtrl()->InsertFileSorted(parent, fullname, imgIdx, cd);

    // Add this entry to the index
    if (parentData->GetIndex()) {
        parentData->GetIndex()->Add(filename.GetFullName(), fileItem);
    }

    return fileItem;
}

wxDataViewItem clTreeCtrlPanel::DoAddFolder(const wxDataViewItem& parent, const wxString& path)
{
    // If we already have this folder opened, don't re-add it
    wxArrayString topFolders;
    wxDataViewItemArray topFoldersItems;
    GetTopLevelFolders(topFolders, topFoldersItems);
    int where = topFolders.Index(path);
    if (where != wxNOT_FOUND) {
        return topFoldersItems.Item(where);
    }

    wxFileName filename(path, "");
    clTreeCtrlData* cd = new clTreeCtrlData(clTreeCtrlData::kFolder);
    cd->SetPath(path);
    wxString displayName = (m_options & kShowRootFullPath) ? cd->GetPath() : cd->GetName();

    clTreeCtrlData* parentData = GetItemData(parent);
    if (!parentData) {
        wxDELETE(cd);
        return wxDataViewItem();
    }

    // Check the index before adding new folder
    if (parentData->GetIndex()) {
        wxDataViewItem cachedItem = parentData->GetIndex()->Find(displayName);
        if (cachedItem.IsOk()) {
            // the item already exists, return it
            wxDELETE(cd);
            return cachedItem;
        }
    }

    bool isHiddenFolder = should_colour_item_in_gray(cd);
    int imgIdx = clBitmaps::Get().GetLoader()->GetMimeImageId(FileExtManager::TypeFolder, isHiddenFolder);
    int imgOpenedIDx = clBitmaps::Get().GetLoader()->GetMimeImageId(FileExtManager::TypeFolderExpanded, isHiddenFolder);

    wxDataViewItem itemFolder = GetTreeCtrl()->InsertFolderSorted(parent, displayName, imgIdx, imgOpenedIDx, cd);

    // Add this entry to the index
    if (parentData->GetIndex()) {
        parentData->GetIndex()->Add(displayName, itemFolder);
    }

    // Append the dummy item
    GetTreeCtrl()->AppendItem(itemFolder, "Dummy", -1, new clTreeCtrlData(clTreeCtrlData::kDummy));

    // Pin this folder
    if (GetConfig() && IsTopLevelFolder(itemFolder)) {
        wxArrayString pinnedFolders;
        pinnedFolders = GetConfig()->Read("ExplorerFolders", pinnedFolders);
        if (pinnedFolders.Index(cd->GetPath()) == wxNOT_FOUND) {
            pinnedFolders.Add(cd->GetPath());
        }
        GetConfig()->Write("ExplorerFolders", pinnedFolders);
    }
    return itemFolder;
}

void clTreeCtrlPanel::GetSelections(wxArrayString& folders, wxArrayString& files)
{
    wxDataViewItemArray d1, d2;
    GetSelections(folders, d1, files, d2);
}

TreeItemInfo clTreeCtrlPanel::GetSelectedItemInfo()
{
    TreeItemInfo info;
    wxArrayString folders, files;
    GetSelections(folders, files);

    folders.insert(folders.end(), files.begin(), files.end());
    if (folders.empty())
        return info;

    info.m_paths = folders;
    info.m_item = wxTreeItemId();
    return info;
}

void clTreeCtrlPanel::OnCloseFolder(wxCommandEvent& event)
{
    wxArrayString paths, files;
    wxDataViewItemArray items, fileItems;
    GetSelections(paths, items, files, fileItems);

    if (items.IsEmpty())
        return;
    for (size_t i = 0; i < items.GetCount(); ++i) {
        DoCloseFolder(items.Item(i));
    }
}

bool clTreeCtrlPanel::IsTopLevelFolder(const wxDataViewItem& item)
{
    clTreeCtrlData* cd = GetItemData(item);
    return (cd && cd->IsFolder() && GetTreeCtrl()->GetItemParent(item) == GetTreeCtrl()->GetRootItem());
}

void clTreeCtrlPanel::OnNewFile(wxCommandEvent& event)
{
    wxDataViewItem item = GetTreeCtrl()->GetCurrentItem();
    clTreeCtrlData* cd = GetItemData(item);
    CHECK_PTR_RET(cd);
    CHECK_COND_RET(cd->IsFolder());

    wxString filename = ::clGetTextFromUser(_("New File"), _("Set the file name:"), m_newfileTemplate);
    if (filename.IsEmpty())
        return; // user cancelled

    wxFileName file(cd->GetPath(), filename);

    // Write the file content
    if (!FileUtils::WriteFileContent(file, ""))
        return;
    wxDataViewItem newFile = DoAddFile(item, file.GetFullPath());
    // Open the file in the editor
    clGetManager()->OpenFile(file.GetFullPath());
    SelectItem(newFile);

    // Notify about file creation
    clFileSystemEvent fsEvent(wxEVT_FILE_CREATED);
    fsEvent.SetPath(file.GetFullPath());
    fsEvent.SetFileName(file.GetFullName());
    fsEvent.GetPaths().Add(file.GetFullPath());
    EventNotifier::Get()->AddPendingEvent(fsEvent);
}

void clTreeCtrlPanel::OnNewFolder(wxCommandEvent& event)
{
    wxDataViewItem item = GetTreeCtrl()->GetCurrentItem();
    clTreeCtrlData* cd = GetItemData(item);
    CHECK_PTR_RET(cd);
    CHECK_COND_RET(cd->IsFolder());

    wxString foldername = ::clGetTextFromUser(_("New Folder"), _("Set the folder name:"), "New Folder");
    if (foldername.IsEmpty())
        return; // user cancelled

    wxFileName file(cd->GetPath(), "");
    file.AppendDir(foldername);

    // Create the folder
    wxFileName::Mkdir(file.GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);

    // Add it to the tree view
    wxDataViewItem newFile = DoAddFolder(item, file.GetPath());
    SelectItem(newFile);

    // Notify about folder creation
    clFileSystemEvent fsEvent(wxEVT_FOLDER_CREATED);
    fsEvent.SetPath(file.GetPath());
    EventNotifier::Get()->AddPendingEvent(fsEvent);
}

void clTreeCtrlPanel::GetSelections(wxArrayString& folders,
                                    wxDataViewItemArray& folderItems,
                                    wxArrayString& files,
                                    wxDataViewItemArray& fileItems)
{
    folders.clear();
    files.clear();
    folderItems.clear();
    fileItems.clear();

    wxDataViewItemArray items;
    if (GetTreeCtrl()->GetSelections(items) > 0) {
        for (size_t i = 0; i < items.size(); ++i) {
            clTreeCtrlData* cd = GetItemData(items.Item(i));
            if (cd) {
                if (cd->IsFile()) {
                    files.Add(cd->GetPath());
                    fileItems.Add(items.Item(i));
                } else if (cd->IsFolder()) {
                    folders.Add(cd->GetPath());
                    folderItems.Add(items.Item(i));
                }
            }
        }
    }
}

void clTreeCtrlPanel::SelectItem(const wxDataViewItem& item)
{
    CHECK_ITEM_RET(item);
    wxDataViewItemArray items;
    if (GetTreeCtrl()->GetSelections(items) > 0) {
        for (size_t i = 0; i < items.size(); ++i) {
            GetTreeCtrl()->Unselect(items.Item(i));
        }
    }

    GetTreeCtrl()->Select(item);
    GetTreeCtrl()->SetCurrentItem(item);
    GetTreeCtrl()->EnsureVisible(item);
}

struct FileOrFolder {
    wxDataViewItem item;
    bool folder;
    wxString path;
};

namespace
{
struct wxDataViewItemCompare {
    bool operator()(const wxDataViewItem& a, const wxDataViewItem& b) const { return a.GetID() < b.GetID(); }
};
} // namespace

void clTreeCtrlPanel::OnDeleteSelections(wxCommandEvent& event)
{
    wxArrayString folders, files;
    wxDataViewItemArray folderItems, fileItems;
    GetSelections(folders, folderItems, files, fileItems);
    if (files.empty() && folders.empty())
        return;

    std::set<wxDataViewItem, wxDataViewItemCompare> selectedItems;
    std::vector<FileOrFolder> v;

    selectedItems.insert(folderItems.begin(), folderItems.end());
    selectedItems.insert(fileItems.begin(), fileItems.end());

    // loop over the selections and remove all items that their parents
    // also exists in the selected items list
    for (size_t i = 0; i < folderItems.size(); ++i) {
        wxDataViewItem item = folderItems.Item(i);
        bool foundParent = false;
        wxDataViewItem itemParent = GetTreeCtrl()->GetItemParent(item);
        while (itemParent.IsOk()) {
            if (selectedItems.count(itemParent)) {
                // item's parent is in the list, don't delete it as it will get deleted
                // by its parent
                foundParent = true;
                break;
            }
            itemParent = GetTreeCtrl()->GetItemParent(itemParent);
        }

        if (!foundParent) {
            FileOrFolder fof;
            fof.folder = true;
            fof.item = item;
            fof.path = folders.Item(i);
            v.push_back(fof);
        }
    }

    for (size_t i = 0; i < fileItems.size(); ++i) {
        wxDataViewItem item = fileItems.Item(i);
        bool foundParent = false;
        wxDataViewItem itemParent = GetTreeCtrl()->GetItemParent(item);
        while (itemParent.IsOk()) {
            if (selectedItems.count(itemParent)) {
                // item's parent is in the list, don't delete it as it will get deleted
                // by its parent
                foundParent = true;
                break;
            }
            itemParent = GetTreeCtrl()->GetItemParent(itemParent);
        }

        if (!foundParent) {
            FileOrFolder fof;
            fof.folder = false;
            fof.item = item;
            fof.path = files.Item(i);
            v.push_back(fof);
        }
    }

    // At this point "v" contains a unique list of items to delete
    // the items in "v" have no common parent
    wxString message;
#ifdef __WXMSW__
    message << _("Move the selected items to the Recycle Bin?");
#else
    message << _("Are you sure you want to delete the selected items? They are deleted for good.");
#endif

    bool delete_items =
        ::clMessageBox(message, _("Confirm"), wxYES_NO | wxCANCEL | wxNO_DEFAULT | wxCENTER | wxICON_WARNING) == wxYES;

    wxWindowUpdateLocker locker(GetTreeCtrl());
    std::vector<wxDataViewItem> deletedItems;
    wxArrayString deletedFiles, deletedFolders;
    if (delete_items) {
        wxLogNull nl;
        for (const auto& entry : v) {
#ifdef __WXMSW__
            const bool removed = FileUtils::MoveToRecycleBin(entry.path);
#else
            const bool removed = entry.folder ? wxFileName::Rmdir(entry.path, wxPATH_RMDIR_RECURSIVE)
                                              : FileUtils::RemoveFile(entry.path);
#endif
            if (entry.folder) {
                if (removed) {
                    deletedItems.push_back(entry.item);
                    deletedFolders.push_back(entry.path);
                }
            } else {
                if (removed) {
                    deletedItems.push_back(entry.item);
                    deletedFiles.push_back(entry.path);
                }
            }
        }

        // Notify about the folder/files deletion
        if (!deletedFiles.empty()) {
            clFileSystemEvent files_deleted(wxEVT_FILE_DELETED);
            files_deleted.SetPaths(deletedFiles);
            files_deleted.SetEventObject(this);
            EventNotifier::Get()->AddPendingEvent(files_deleted);
        }

        if (!deletedFolders.empty()) {
            clFileSystemEvent folders_deleted(wxEVT_FOLDER_DELETED);
            folders_deleted.SetPaths(deletedFolders);
            folders_deleted.SetEventObject(this);
            EventNotifier::Get()->AddPendingEvent(folders_deleted);
        }
    }

    // Update the UI
    for (const wxDataViewItem& item : deletedItems) {
        // Before we delete the item from the tree, update the parent cache
        UpdateItemDeleted(item);
        // And now remove the item from the tree
        GetTreeCtrl()->DeleteItem(item);
    }
}

void clTreeCtrlPanel::OnOpenFile(wxCommandEvent& event)
{
    wxArrayString folders, files;
    GetSelections(folders, files);

    for (size_t i = 0; i < files.size(); ++i) {
        // Fire an event before resolving to the default action
        clCommandEvent fileEvent(wxEVT_TREE_ITEM_FILE_ACTIVATED);
        fileEvent.SetEventObject(this);
        fileEvent.SetFileName(files.Item(i));
        if (!EventNotifier::Get()->ProcessEvent(fileEvent)) {
            clGetManager()->OpenFile(files.Item(i));
        }
    }
}

void clTreeCtrlPanel::OnRenameFile(wxCommandEvent& event)
{
    wxArrayString files, folders;
    wxDataViewItemArray fileItems, folderItems;
    GetSelections(folders, folderItems, files, fileItems);

    if (files.empty())
        return;

    if (files.size() == 1) {
        GetTreeCtrl()->StartRename(fileItems.Item(0));
        return;
    }

    // Prompt and rename each file
    for (size_t i = 0; i < files.size(); ++i) {
        wxFileName oldname(files.Item(i));
        wxString newname =
            ::clGetTextFromUser(_("Rename File"), _("New Name:"), oldname.GetFullName(), wxStrlen(oldname.GetName()));
        if (!newname.IsEmpty()) {
            RenameItem(fileItems.Item(i), newname);
        }
    }
}

wxString clTreeCtrlPanel::MovePath(const wxString& from, const wxString& to)
{
    if (wxFileName::Exists(to)) {
        return wxString::Format(_("'%s' already exists"), to);
    }

    const bool is_folder = wxFileName::DirExists(from);
    bool done = false;
    if (!is_folder) {
        // Let plugins do the rename (for example, a source control plugin)
        clFileSystemEvent rename_event(wxEVT_FILE_RENAMED);
        rename_event.SetPath(from);
        rename_event.SetNewpath(to);
        rename_event.SetIsRemoteFile(false);
        done = EventNotifier::Get()->ProcessEvent(rename_event);
    }
    if (!done) {
        wxLogNull no_log;
        std::error_code error;
        std::filesystem::rename(from.ToStdWstring(), to.ToStdWstring(), error);
        if (error) {
            return wxString::Format(_("Could not move '%s': %s"), from, wxString::FromUTF8(error.message()));
        }
    }

    clFileSystemEvent moved_event(wxEVT_PATH_MOVED);
    moved_event.SetPath(from);
    moved_event.SetNewpath(to);
    EventNotifier::Get()->ProcessEvent(moved_event);
    return wxEmptyString;
}

bool clTreeCtrlPanel::RenameItem(const wxDataViewItem& item, const wxString& new_name)
{
    clTreeCtrlData* data = GetItemData(item);
    if (!data || new_name == data->GetName()) {
        return false;
    }
    if (new_name.find_first_of(wxFileName::GetPathSeparators()) != wxString::npos) {
        ::clMessageBox(_("A name can not contain a slash"), _("Rename"), wxOK | wxCENTER | wxICON_WARNING);
        return false;
    }

    const wxString old_path = data->GetPath();
    const wxString new_path = wxFileName(wxFileName(old_path).GetPath(), new_name).GetFullPath();
    const wxString error = MovePath(old_path, new_path);
    if (!error.empty()) {
        ::clMessageBox(error, _("Rename"), wxOK | wxCENTER | wxICON_WARNING);
        return false;
    }

    const wxString folder = wxFileName(old_path).GetPath();
    SyncPath(folder);
    CallAfter(&clTreeCtrlPanel::ExpandToFileVoid, wxFileName(new_path));
    return true;
}

void clTreeCtrlPanel::SyncPath(const wxString& folder)
{
    wxDataViewItemArray items;
    wxArrayString paths;
    GetTopLevelFolders(paths, items);
    // The list grows while it is searched
    for (size_t i = 0; i < items.size(); ++i) {
        const wxDataViewItem item = items[i];
        clTreeCtrlData* data = GetItemData(item);
        if (!data || !data->IsFolder()) {
            continue;
        }
        const wxString path = data->GetPath();
        const bool found = wxFileName::DirName(path) == wxFileName::DirName(folder);
        if (!found && !wxFileName::DirName(folder).GetFullPath().StartsWith(wxFileName::DirName(path).GetFullPath())) {
            continue;
        }
        const int count = GetTreeCtrl()->GetChildCount(item);
        if (count == 1 && GetItemData(GetTreeCtrl()->GetNthChild(item, 0))->IsDummy()) {
            // Its content is read when the user opens it
            continue;
        }
        if (found) {
            SyncFolder(item);
            continue;
        }
        for (int child = 0; child < count; ++child) {
            items.Add(GetTreeCtrl()->GetNthChild(item, child));
        }
    }
}

void clTreeCtrlPanel::OnItemRenamed(wxDataViewEvent& event)
{
    RenameItem(event.GetItem(), event.GetValue().GetString());
}

void clTreeCtrlPanel::OnFileClicked(wxDataViewEvent& event)
{
    if (!EditorConfigST::Get()->GetOptions()->IsOpenFilesWithSingleClick()) {
        return;
    }
    const wxString path = GetItemData(event.GetItem())->GetPath();
    const auto type = FileExtManager::GetType(path);
    // These have their own editor window
    const bool has_designer = type == FileExtManager::TypeWxCrafter || type == FileExtManager::TypeFormbuilder ||
                              type == FileExtManager::TypeErd;
    if (has_designer || (type != FileExtManager::TypeBmp && !FileUtils::IsSmallTextFile(path))) {
        clGetManager()->SetStatusMessage(_("Double click the file to open it"), 3);
        return;
    }
    clGetManager()->OpenFile(path, wxEmptyString, wxNOT_FOUND, OF_Preview);
}

void clTreeCtrlPanel::OnItemsDropped(wxDataViewEvent& event)
{
    const wxString target = event.GetValue().GetString();
    // Not the selection: it can have changed during the drag
    const wxArrayString dragged = GetTreeCtrl()->GetDraggedPaths();
    wxArrayString paths = dragged;
    // The content of a dragged folder moves with the folder
    std::erase_if(paths, [&dragged](const wxString& path) {
        return std::any_of(dragged.begin(), dragged.end(), [&path](const wxString& folder) {
            return path.StartsWith(folder + wxFileName::GetPathSeparator());
        });
    });
    if (paths.empty()) {
        return;
    }

    const wxString what = paths.size() == 1 ? "'" + wxFileName(paths[0]).GetFullName() + "'"
                                            : wxString::Format(_("%zu items"), paths.size());
    if (::PromptForYesNoDialogWithCheckbox(
            wxString::Format(_("Move %s to '%s'?"), what, target), "ExplorerMoveFiles", _("Move"), _("Cancel")) !=
        wxID_YES) {
        return;
    }

    std::vector<std::pair<wxString, wxString>> moves;
    wxString errors;
    for (const wxString& from : paths) {
        const wxString to = wxFileName(target, wxFileName(from).GetFullName()).GetFullPath();
        if (from == to) {
            continue;
        }
        const wxString error = MovePath(from, to);
        if (error.empty()) {
            moves.push_back({from, to});
        } else {
            errors << error << "\n";
        }
    }
    for (const auto& [from, to] : moves) {
        SyncPath(wxFileName(from).GetPath());
    }
    SyncPath(target);
    if (!moves.empty()) {
        m_lastMoves = moves;
        clGetManager()->SetStatusMessage(_("Moved. Ctrl+Z or the right click menu of the file list undoes it"), 10);
    }
    if (!errors.empty()) {
        ::clMessageBox(errors, _("Move"), wxOK | wxCENTER | wxICON_WARNING);
    }
}

void clTreeCtrlPanel::AddUndoMoveItem(wxMenu* menu)
{
    if (!m_lastMoves.empty()) {
        menu->AppendSeparator();
        menu->Append(XRCID("tree_ctrl_undo_move"), _("Undo Move"));
        menu->Bind(wxEVT_MENU, &clTreeCtrlPanel::OnUndoMove, this, XRCID("tree_ctrl_undo_move"));
    }
}

void clTreeCtrlPanel::OnUndoMove(wxCommandEvent& event)
{
    wxUnusedVar(event);
    const auto moves = std::exchange(m_lastMoves, {});
    wxString errors;
    for (const auto& [from, to] : moves) {
        const wxString error = MovePath(to, from);
        if (!error.empty()) {
            errors << error << "\n";
        }
        SyncPath(wxFileName(from).GetPath());
        SyncPath(wxFileName(to).GetPath());
    }
    if (!errors.empty()) {
        ::clMessageBox(errors, _("Undo Move"), wxOK | wxCENTER | wxICON_WARNING);
    }
}

void clTreeCtrlPanel::OnTreeKeyDown(wxKeyEvent& event)
{
    // This comes before the shortcuts of the menus: F2 and Ctrl+Z also belong to the editor
    if (GetTreeCtrl()->IsRenaming()) {
        event.Skip();
        return;
    }
    const wxDataViewItem item = GetTreeCtrl()->GetCurrentItem();
    if (event.GetKeyCode() == WXK_F2 && !event.HasAnyModifiers() && item.IsOk() && !IsTopLevelFolder(item)) {
        GetTreeCtrl()->StartRename(item);
        return;
    }
    if (event.GetKeyCode() == 'Z' && event.GetModifiers() == wxMOD_CONTROL && !m_lastMoves.empty()) {
        wxCommandEvent dummy;
        OnUndoMove(dummy);
        return;
    }
    event.Skip();
}

void clTreeCtrlPanel::ExpandToFileVoid(const wxFileName& filename) { ExpandToFile(filename); }

bool clTreeCtrlPanel::ExpandToFile(const wxFileName& file_to_search)
{
#ifdef __WXMSW__
    wxFileName filename{file_to_search.GetFullPath().Lower()};
#else
    wxFileName filename{file_to_search};
#endif

    wxArrayString topFolders;
    wxDataViewItemArray topFoldersItems;
    GetTopLevelFolders(topFolders, topFoldersItems);

#ifdef __WXMSW__
    for (auto& top_folder : topFolders) {
        top_folder.MakeLower();
    }
#endif

    int where = wxNOT_FOUND;
    wxString fullpath = filename.GetFullPath();

    for (size_t i = 0; i < topFolders.size(); ++i) {
        auto& top_folder = topFolders[i];
        if (fullpath.StartsWith(top_folder)) {
            where = i;
            break;
        }
    }

    // Could not find a folder that matches the filename
    if (where == wxNOT_FOUND)
        return false;

    wxString topFolder = topFolders.Item(where);
    wxDataViewItem closestItem = topFoldersItems.Item(where);
    fullpath.Remove(0, topFolder.length());
    wxFileName left(fullpath);
    wxArrayString parts = left.GetDirs();
    parts.Add(filename.GetFullName());
    clTreeCtrlData* d = GetItemData(closestItem);
    while (!parts.IsEmpty()) {
        if (!d->GetIndex())
            return false; // ??
        wxDataViewItem child = d->GetIndex()->Find(parts.Item(0));
        if (!child.IsOk()) {
            // Probably the this folder was not expanded just yet...
            if (d->IsFolder()) {
                DoExpandItem(closestItem, true);
                // Try again
                child = d->GetIndex()->Find(parts.Item(0));
                if (!child.IsOk()) {
                    return false;
                }
            }
        }
        closestItem = child;
        d = GetItemData(closestItem);
        parts.RemoveAt(0);
    }

    if (parts.IsEmpty()) {
        // we found our file!
        if (GetTreeCtrl()->IsSelected(closestItem)) {
            GetTreeCtrl()->EnsureVisible(closestItem);
        } else {
            SelectItem(closestItem);
        }
        return true;
    }
    return false;
}

void clTreeCtrlPanel::GetTopLevelFolders(wxArrayString& paths, wxDataViewItemArray& items) const
{
    const clFileViewerTreeCtrl* tree = m_treeCtrl;
    wxDataViewItem root = tree->GetRootItem();
    int count = tree->GetChildCount(root);
    for (int i = 0; i < count; ++i) {
        wxDataViewItem child = tree->GetNthChild(root, i);
        clTreeCtrlData* clientData = GetItemData(child);
        paths.Add(clientData->GetPath());
        items.Add(child);
    }
}

void clTreeCtrlPanel::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    auto editor = clGetManager()->GetActiveEditor();
    if (editor && (m_options & kLinkToEditor)) {
        CallAfter(&clTreeCtrlPanel::ExpandToFileVoid, editor->GetFileName());
    }
}

void clTreeCtrlPanel::UpdateItemDeleted(const wxDataViewItem& item)
{
    wxDataViewItem parent = GetTreeCtrl()->GetItemParent(item);
    CHECK_ITEM_RET(parent);

    clTreeCtrlData* parentData = GetItemData(parent);
    wxString text = GetTreeCtrl()->GetItemText(item);

    // Update the parent cache
    if (parentData->GetIndex()) {
        parentData->GetIndex()->Delete(text);
    }
}

void clTreeCtrlPanel::OnFindInFilesFolder(wxCommandEvent& event)
{
    wxArrayString folders, files;
    GetSelections(folders, files);

    if (folders.IsEmpty())
        return;
    clGetManager()->OpenFindInFileForPaths(folders);
}

void clTreeCtrlPanel::OnOpenContainingFolder(wxCommandEvent& event)
{
    wxDataViewItem item = GetTreeCtrl()->GetCurrentItem();
    clTreeCtrlData* cd = GetItemData(item);

    if (cd && cd->IsFolder()) {
        FileUtils::OpenFileExplorer(cd->GetPath());
    } else if (cd && cd->IsFile()) {
        wxFileName fn(cd->GetPath());
        FileUtils::OpenFileExplorerAndSelect(fn);
    }
}

void clTreeCtrlPanel::OnOpenShellFolder(wxCommandEvent& event)
{
    wxDataViewItem item = GetTreeCtrl()->GetCurrentItem();
    clTreeCtrlData* cd = GetItemData(item);

    if (cd && cd->IsFolder()) {
        FileUtils::OpenTerminal(cd->GetPath());
    } else if (cd && cd->IsFile()) {
        wxFileName fn(cd->GetPath());
        FileUtils::OpenTerminal(fn.GetPath());
    }
}

void clTreeCtrlPanel::OnInitDone(wxCommandEvent& event)
{
    event.Skip();
    if (GetConfig()) {
        wxArrayString pinnedFolders;
        m_options = GetConfig()->Read("FileExplorer/Options", m_options);
        m_options |= kShowHiddenFiles;
        m_options |= kShowHiddenFolders;

        if (LoadPersistentFolders()) {
            pinnedFolders = GetConfig()->Read("ExplorerFolders", pinnedFolders);
            for (size_t i = 0; i < pinnedFolders.size(); ++i) {
                AddFolder(pinnedFolders.Item(i));
            }
        }
    }
}

void clTreeCtrlPanel::Clear()
{
    wxDataViewItem root = GetTreeCtrl()->GetRootItem();
    // DoCloseFolder() removes the item from the tree, so always take the first remaining child
    while (GetTreeCtrl()->GetChildCount(root) > 0) {
        DoCloseFolder(GetTreeCtrl()->GetNthChild(root, 0));
    }
}

void clTreeCtrlPanel::DoCloseFolder(const wxDataViewItem& item)
{
    CHECK_ITEM_RET(item);
    if (!IsTopLevelFolder(item))
        return;

    if (GetConfig()) {
        // If this folder is a pinned one, remove it
        wxArrayString pinnedFolders;
        pinnedFolders = GetConfig()->Read("ExplorerFolders", pinnedFolders);
        clTreeCtrlData* d = GetItemData(item);
        int where = pinnedFolders.Index(d->GetPath());
        if (where != wxNOT_FOUND) {
            pinnedFolders.RemoveAt(where);
        }
        GetConfig()->Write("ExplorerFolders", pinnedFolders);
    }
    // Now, delete the item
    GetTreeCtrl()->DeleteItem(item);

    ToggleView();
}

void clTreeCtrlPanel::ToggleView()
{
    wxArrayString paths;
    wxDataViewItemArray items;
    GetTopLevelFolders(paths, items);

    if (paths.IsEmpty()) {
        GetTreeCtrl()->Hide();
        m_defaultView->Show();
    } else {
        GetTreeCtrl()->Show();
        m_defaultView->Hide();
    }
    GetSizer()->Layout();
}

void clTreeCtrlPanel::RefreshSelections()
{
    wxArrayString paths, files;
    wxDataViewItemArray items, fileItems;
    GetSelections(paths, items, files, fileItems);
    if (items.IsEmpty()) {
        return;
    }

    // If we have a top level folder, ignore any non top level folder
    bool hasTopLevelFolder = false;
    for (size_t i = 0; i < items.GetCount(); ++i) {
        if (IsTopLevelFolder(items.Item(i))) {
            hasTopLevelFolder = true;
            break;
        }
    }

    if (!hasTopLevelFolder) {
        // Non top level folders
        for (size_t i = 0; i < items.GetCount(); ++i) {
            RefreshNonTopLevelFolder(items.Item(i));
        }
    } else {
        // Close the selected folders
        std::vector<std::pair<wxString, bool>> topFolders;
        for (size_t i = 0; i < items.GetCount(); ++i) {
            topFolders.push_back(std::make_pair(paths.Item(i), GetTreeCtrl()->IsExpanded(items.Item(i))));
            DoCloseFolder(items.Item(i));
        }

        // Re-add them
        for (size_t i = 0; i < topFolders.size(); ++i) {
            wxDataViewItem itemFolder = DoAddFolder(GetTreeCtrl()->GetRootItem(), topFolders.at(i).first);
            DoExpandItem(itemFolder, topFolders.at(i).second);
        }
        ToggleView();
    }
}

void clTreeCtrlPanel::OnRefresh(wxCommandEvent& event)
{
    wxUnusedVar(event);
    RefreshSelections();

    if (clGetManager()->GetActiveEditor() && (m_options & kLinkToEditor)) {
        CallAfter(&clTreeCtrlPanel::ExpandToFileVoid, clGetManager()->GetActiveEditor()->GetFileName());
    }
}

void clTreeCtrlPanel::SetNewFileTemplate(const wxString& newfile, size_t charsToHighlight)
{
    m_newfileTemplate = newfile;
    m_newfileTemplateHighlightLen = charsToHighlight;
}

void clTreeCtrlPanel::OnOpenFolder(wxCommandEvent& event)
{
    wxCommandEvent eventOpenFolder(wxEVT_MENU, XRCID("open_folder"));
    wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(eventOpenFolder);
}

void clTreeCtrlPanel::OnOpenWithDefaultApplication(wxCommandEvent& event)
{
    wxArrayString folders, files;
    GetSelections(folders, files);

    for (size_t i = 0; i < files.size(); ++i) {
        ::wxLaunchDefaultApplication(files.Item(i));
    }
}

void clTreeCtrlPanel::OnFindInFilesShowing(clFindInFilesEvent& event)
{
    event.Skip();
    if (IsShownOnScreen() && GetTreeCtrl()->HasFocus()) {
        wxArrayString folders, files;
        GetSelections(folders, files);

        wxString paths = event.GetTransientPaths();
        paths.Trim().Trim(false);
        if (!paths.IsEmpty()) {
            paths << "\n";
        }
        for (size_t i = 0; i < folders.size(); ++i) {
            paths << folders.Item(i) << "\n";
        }
        paths.Trim();
        event.SetTransientPaths(paths);
    }
}

void clTreeCtrlPanel::OnLinkEditor(wxCommandEvent& event)
{
    if (event.IsChecked()) {
        m_options |= kLinkToEditor;
    } else {
        m_options &= ~kLinkToEditor;
    }
    if (GetConfig()) {
        GetConfig()->Write("FileExplorer/Options", m_options);
    }

    auto editor = clGetManager()->GetActiveEditor();
    if ((m_options & kLinkToEditor) && editor) {
        // show the active editor's item
        CallAfter(&clTreeCtrlPanel::ExpandToFileVoid, clGetManager()->GetActiveEditor()->GetFileName());
    }
}

void clTreeCtrlPanel::OnLinkEditorUI(wxUpdateUIEvent& event)
{
    auto editor = clGetManager()->GetActiveEditor();
    if (editor && IsFolderOpened()) {
        event.Enable(true);
        event.Check(m_options & kLinkToEditor);
    } else {
        event.Enable(false);
    }
}

bool clTreeCtrlPanel::IsFolderOpened() const
{
    wxArrayString paths;
    wxDataViewItemArray items;
    GetTopLevelFolders(paths, items);
    return !paths.IsEmpty();
}

void clTreeCtrlPanel::RefreshNonTopLevelFolder(const wxDataViewItem& item)
{
    CHECK_ITEM_RET(item);
    clTreeCtrlData* cd = GetItemData(item);
    CHECK_PTR_RET(cd);
    CHECK_COND_RET(cd->IsFolder());

    // Collapse the item if needed
    bool expandItem = GetTreeCtrl()->IsExpanded(item);
    if (expandItem) {
        GetTreeCtrl()->Collapse(item);
    }

    // Clear the item children
    GetTreeCtrl()->DeleteChildren(item);

    // Append the dummy item
    GetTreeCtrl()->AppendItem(item, "Dummy", -1, new clTreeCtrlData(clTreeCtrlData::kDummy));

    // Clear the folder index
    if (cd->GetIndex()) {
        cd->GetIndex()->Clear();
    }

    // Re-expand the item
    if (expandItem) {
        CallAfter([this, item]() { DoExpandItem(item, true, false); });
    }
}

void clTreeCtrlPanel::OnRenameFolder(wxCommandEvent& event)
{
    wxArrayString files, folders;
    wxDataViewItemArray fileItems, folderItems;
    GetSelections(folders, folderItems, files, fileItems);

    if (folderItems.size() != 1) {
        return;
    }
    wxDataViewItem item = folderItems.Item(0);
    if (IsTopLevelFolder(item)) {
        clWARNING() << "Renaming of top level folder is not supported";
        return;
    }

    GetTreeCtrl()->StartRename(item);
}

void clTreeCtrlPanel::RefreshTree()
{
    // Close the selected folders
    wxArrayString paths;
    wxDataViewItemArray items;
    GetTopLevelFolders(paths, items);

    for (size_t i = 0; i < items.size(); ++i) {
        bool isExpanded = GetTreeCtrl()->IsExpanded(items.Item(i));
        DoCloseFolder(items.Item(i));
        wxDataViewItem itemFolder = DoAddFolder(GetTreeCtrl()->GetRootItem(), paths.Item(i));
        DoExpandItem(itemFolder, isExpanded);
    }

    ToggleView();

    if (clGetManager()->GetActiveEditor() && (m_options & kLinkToEditor)) {
        CallAfter(&clTreeCtrlPanel::ExpandToFileVoid, clGetManager()->GetActiveEditor()->GetFileName());
    }
}

void clTreeCtrlPanel::OnFilesCreated(clFileSystemEvent& event)
{
    event.Skip();
    if (GetTreeCtrl()->IsBusy()) {
        // Do not change the tree now. The refresh timer finds the new files later
        return;
    }
    wxArrayString files, folders;
    wxDataViewItemArray fileItems, folderItems;
    GetSelections(folders, folderItems, files, fileItems);
    for (const auto& item : folderItems) {
        RefreshNonTopLevelFolder(item);
    }
}
