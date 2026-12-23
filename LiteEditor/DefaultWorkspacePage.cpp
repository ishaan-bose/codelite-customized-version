#include "DefaultWorkspacePage.h"

#include "SelectDropTargetDlg.h"
#include "clFileOrFolderDropTarget.h"
#include "clStartPanel.hpp"
#include "clSystemSettings.h"
#include "clWorkspaceView.h"
#include "cl_config.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/dcbuffer.h>
#include <wx/dirdlg.h>
#include <wx/menu.h>
#include <wx/simplebook.h>
#include <wx/xrc/xmlres.h>

DefaultWorkspacePage::DefaultWorkspacePage(wxWindow* parent)
    : DefaultWorkspacePageBase(parent)
{
    m_colours.InitDefaults();
    // Files and folders that are dropped here are opened by the main frame
    SetDropTarget(new clFileOrFolderDropTarget(this));
    SetBackgroundColour(clSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE));
    // The page of the designer has only a text and an image
    GetSizer()->Clear(true);
    m_staticText523 = nullptr;
    m_staticBitmap521 = nullptr;
    auto* start_panel = new clStartPanel(this);
    start_panel->Bind(wxEVT_CONTEXT_MENU, &DefaultWorkspacePage::OnContextMenu, this);
    GetSizer()->Add(start_panel, wxSizerFlags(1).Expand());
    EventNotifier::Get()->Bind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &DefaultWorkspacePage::OnColoursChanged, this);
}

DefaultWorkspacePage::~DefaultWorkspacePage()
{
    EventNotifier::Get()->Unbind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &DefaultWorkspacePage::OnColoursChanged, this);
}

void DefaultWorkspacePage::OnContextMenu(wxContextMenuEvent& event)
{
    wxUnusedVar(event);
    wxMenu menu;
    menu.Append(XRCID("open_folder"), _("Open Folder..."));
    menu.Append(XRCID("open_folder_in_view"), _("Open Folder in..."));
    menu.Bind(
        wxEVT_MENU,
        [this](wxCommandEvent&) { CallAfter(&DefaultWorkspacePage::OpenFolderInView); },
        XRCID("open_folder_in_view"));
    PopupMenu(&menu);
}

void DefaultWorkspacePage::OpenFolderInView()
{
    const wxString path = ::wxDirSelector(_("Select Folder"));
    if (!path.empty()) {
        wxArrayString folders;
        folders.Add(path);
        DoDropFolders(folders);
    }
}

void DefaultWorkspacePage::DoDropFolders(const wxArrayString& folders)
{
    SelectDropTargetDlg dropTargetDlg(EventNotifier::Get()->TopFrame(), folders);
    dropTargetDlg.ShowModal();
}

void DefaultWorkspacePage::OnColoursChanged(clCommandEvent& event)
{
    event.Skip();
    m_colours.InitDefaults();
}
