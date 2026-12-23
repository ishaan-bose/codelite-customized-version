#pragma once

#include "LSP/CallHierarchyItem.hpp"
#include "LSP/LSPEvent.h"
#include "clWorkspaceEvent.hpp"
#include "codelite_exports.h"

#include <unordered_map>
#include <vector>
#include <wx/panel.h>
#include <wx/timer.h>
#include <wx/treebase.h>

class clThemedTreeCtrl;

/// The "Call Hierarchy" tab: a tree with a function, the functions that call it, and the functions that it calls. The
/// calls of a function are requested from the language server when the user expands it
class WXDLLIMPEXP_SDK CallHierarchyPane : public wxPanel
{
public:
    explicit CallHierarchyPane(wxWindow* parent);
    ~CallHierarchyPane() override;

    static wxString GetTabLabel();

private:
    struct Pending {
        wxTreeItemId tree_item;
        wxLongLong time = 0;
    };

    void OnShowCallHierarchy(wxCommandEvent& event);
    void OnItems(LSPEvent& event);
    void OnWorkspaceClosed(clWorkspaceEvent& event);
    void OnItemExpanding(wxTreeEvent& event);
    void OnItemActivated(wxTreeEvent& event);
    void OnContextMenu(wxTreeEvent& event);
    void OnTimer(wxTimerEvent& event);
    /// The request failed: show why, and allow another try
    void ShowError(const wxTreeItemId& tree_item, const wxString& message);

    /// Remove everything, and show only this message
    void ShowMessage(const wxString& message);
    void ShowFunction(const LSP::CallHierarchyItem& item);
    void RequestCalls(const wxTreeItemId& tree_item);
    void AddCalls(const wxTreeItemId& tree_item, const std::vector<LSP::CallHierarchyItem>& calls);
    void GoToCall(const wxTreeItemId& tree_item);
    void GoToFunction(const wxTreeItemId& tree_item);

    clThemedTreeCtrl* m_tree = nullptr;
    /// The server that gave the items
    wxString m_serverName;
    size_t m_lastToken = 0;
    /// The request for the function at the caret, or 0
    size_t m_prepareToken = 0;
    /// The requests for calls: token -> the item of the tree that waits for them
    std::unordered_map<size_t, Pending> m_pending;
    /// Runs while we wait for a reply
    wxTimer m_timer;
    wxLongLong m_prepareTime = 0;
};
