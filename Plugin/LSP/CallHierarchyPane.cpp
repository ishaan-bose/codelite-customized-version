#include "CallHierarchyPane.hpp"

#include "LSP/LSPManager.hpp"
#include "clThemedTreeCtrl.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "macros.h"

#include <optional>
#include <wx/app.h>
#include <wx/menu.h>
#include <wx/sizer.h>
#include <wx/xrc/xmlres.h>

namespace
{
class NodeData : public wxTreeItemData
{
public:
    enum class Type {
        /// The function that the user asked for
        Root,
        /// "Callers of..." and "Functions called by..."
        Group,
        /// A function that calls, or is called
        Call,
    };

    NodeData(Type type, const LSP::CallHierarchyItem& item, LSP::CallHierarchyDirection direction)
        : type(type)
        , item(item)
        , direction(direction)
    {
    }

    Type type;
    LSP::CallHierarchyItem item;
    LSP::CallHierarchyDirection direction;
    /// Were the calls requested?
    bool requested = false;
};

// In milliseconds
constexpr int kTimeout = 30000;
constexpr int kTimerInterval = 2000;

NodeData* GetNodeData(const clThemedTreeCtrl* tree, const wxTreeItemId& item)
{
    return item.IsOk() ? dynamic_cast<NodeData*>(tree->GetItemData(item)) : nullptr;
}

int GetImage(LSP::eSymbolKind kind)
{
    switch (kind) {
    case LSP::kSK_Class:
        return clGetManager()->GetStdIcons()->GetMimeImageId(BitmapLoader::kClass);
    case LSP::kSK_Struct:
        return clGetManager()->GetStdIcons()->GetMimeImageId(BitmapLoader::kStruct);
    default:
        return clGetManager()->GetStdIcons()->GetMimeImageId(BitmapLoader::kFunctionPublic);
    }
}

/// clangd sends the full name (for example "Shop::Total") as the detail
const wxString& GetDisplayName(const LSP::CallHierarchyItem& item)
{
    return item.GetDetail().EndsWith(item.GetName()) ? item.GetDetail() : item.GetName();
}

wxString FormatPlace(const wxString& path, const LSP::Range& range)
{
    return wxString::Format("%s:%d", path.AfterLast('/').AfterLast('\\'), range.GetStart().GetLine() + 1);
}
} // namespace

CallHierarchyPane::CallHierarchyPane(wxWindow* parent)
    : wxPanel(parent)
{
    SetSizer(new wxBoxSizer(wxVERTICAL));
    m_tree = new clThemedTreeCtrl(
        this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTR_HIDE_ROOT | wxTR_HAS_BUTTONS | wxTR_SINGLE);
    m_tree->SetBitmaps(clGetManager()->GetStdIcons()->GetStandardMimeBitmapListPtr());
    // Keep the order of the server, and the callers before the callees
    m_tree->SetSortFunction(nullptr);
    GetSizer()->Add(m_tree, 1, wxEXPAND);

    m_tree->Bind(wxEVT_TREE_ITEM_EXPANDING, &CallHierarchyPane::OnItemExpanding, this);
    m_tree->Bind(wxEVT_TREE_ITEM_ACTIVATED, &CallHierarchyPane::OnItemActivated, this);
    m_tree->Bind(wxEVT_TREE_ITEM_MENU, &CallHierarchyPane::OnContextMenu, this);
    wxTheApp->Bind(wxEVT_MENU, &CallHierarchyPane::OnShowCallHierarchy, this, XRCID("call_hierarchy"));
    EventNotifier::Get()->Bind(wxEVT_LSP_CALL_HIERARCHY_ITEMS, &CallHierarchyPane::OnItems, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_CLOSED, &CallHierarchyPane::OnWorkspaceClosed, this);
    m_timer.SetOwner(this);
    Bind(wxEVT_TIMER, &CallHierarchyPane::OnTimer, this, m_timer.GetId());
    ShowMessage(_("Put the caret on the name of a function, and choose Go > Show Call Hierarchy"));
}

CallHierarchyPane::~CallHierarchyPane()
{
    wxTheApp->Unbind(wxEVT_MENU, &CallHierarchyPane::OnShowCallHierarchy, this, XRCID("call_hierarchy"));
    EventNotifier::Get()->Unbind(wxEVT_LSP_CALL_HIERARCHY_ITEMS, &CallHierarchyPane::OnItems, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_CLOSED, &CallHierarchyPane::OnWorkspaceClosed, this);
}

wxString CallHierarchyPane::GetTabLabel() { return _("Call Hierarchy"); }

void CallHierarchyPane::ShowMessage(const wxString& message)
{
    m_pending.clear();
    m_tree->DeleteAllItems();
    m_tree->AppendItem(m_tree->AddRoot(wxEmptyString), message);
}

void CallHierarchyPane::OnWorkspaceClosed(clWorkspaceEvent& event)
{
    event.Skip();
    m_prepareToken = 0;
    m_pending.clear();
    m_tree->DeleteAllItems();
}

void CallHierarchyPane::OnShowCallHierarchy(wxCommandEvent& event)
{
    wxUnusedVar(event);
    IEditor* editor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(editor);

    clGetManager()->ShowOutputPane(GetTabLabel());
    auto server = LSP::Manager::GetInstance().GetServerForEditor(*editor);
    m_prepareToken = ++m_lastToken;
    if (!server || !server->SendPrepareCallHierarchyRequest(*editor, m_prepareToken)) {
        m_prepareToken = 0;
        ShowMessage(_("There is no language server for this file that can show the call hierarchy"));
        return;
    }
    ShowMessage(_("Loading..."));
    m_prepareTime = wxGetUTCTimeMillis();
    m_timer.Start(kTimerInterval);
}

void CallHierarchyPane::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    // A server that was stopped or restarted never answers
    const wxLongLong oldest = wxGetUTCTimeMillis() - kTimeout;
    if (m_prepareToken != 0 && m_prepareTime < oldest) {
        m_prepareToken = 0;
        ShowMessage(_("The language server did not answer. Choose Go > Show Call Hierarchy to try again"));
    }

    std::vector<wxTreeItemId> expired;
    std::erase_if(m_pending, [&](const auto& entry) {
        const bool is_expired = entry.second.time < oldest;
        if (is_expired) {
            expired.push_back(entry.second.tree_item);
        }
        return is_expired;
    });
    for (const auto& tree_item : expired) {
        ShowError(tree_item, _("The language server did not answer"));
    }

    if (m_prepareToken == 0 && m_pending.empty()) {
        m_timer.Stop();
    }
}

void CallHierarchyPane::ShowError(const wxTreeItemId& tree_item, const wxString& message)
{
    m_tree->DeleteChildren(tree_item);
    m_tree->AppendItem(tree_item, message + ". " + _("Close and open this item to try again"));
    // Expand it first: this asks for the calls if they were not requested
    m_tree->Expand(tree_item);
    if (auto data = GetNodeData(m_tree, tree_item)) {
        data->requested = false;
    }
}

void CallHierarchyPane::OnItems(LSPEvent& event)
{
    event.Skip();
    const size_t token = event.GetRequestId().value_or(0);
    if (token == 0) {
        return;
    }

    if (token == m_prepareToken) {
        m_prepareToken = 0;
        m_serverName = event.GetServerName();
        if (!event.GetMessage().empty()) {
            ShowMessage(event.GetMessage());
        } else if (event.GetCallHierarchyItems().empty()) {
            ShowMessage(_("There is no function at the caret. Put the caret on the name of a function"));
        } else {
            ShowFunction(event.GetCallHierarchyItems()[0]);
        }
        return;
    }

    auto iter = m_pending.find(token);
    if (iter == m_pending.end()) {
        // An old reply: the tree shows another function now
        return;
    }
    const wxTreeItemId tree_item = iter->second.tree_item;
    m_pending.erase(iter);
    if (!event.GetMessage().empty()) {
        ShowError(tree_item, event.GetMessage());
    } else {
        AddCalls(tree_item, event.GetCallHierarchyItems());
    }
}

void CallHierarchyPane::ShowFunction(const LSP::CallHierarchyItem& item)
{
    m_pending.clear();
    m_tree->DeleteAllItems();
    wxTreeItemId hidden_root = m_tree->AddRoot(wxEmptyString);

    const int image = GetImage(item.GetKind());
    const wxString label =
        GetDisplayName(item) + "  " + FormatPlace(item.GetLocation().GetPath(), item.GetLocation().GetRange());
    wxTreeItemId root =
        m_tree->AppendItem(hidden_root,
                           label,
                           image,
                           image,
                           new NodeData(NodeData::Type::Root, item, LSP::CallHierarchyDirection::Incoming));
    m_tree->SetItemBold(root, true);

    auto add_group = [&](const wxString& format, LSP::CallHierarchyDirection direction) {
        return m_tree->AppendItem(root,
                                  wxString::Format(format, GetDisplayName(item)),
                                  wxNOT_FOUND,
                                  wxNOT_FOUND,
                                  new NodeData(NodeData::Type::Group, item, direction));
    };
    wxTreeItemId callers = add_group(_("Functions that call %s"), LSP::CallHierarchyDirection::Incoming);
    wxTreeItemId callees = add_group(_("Functions that %s calls"), LSP::CallHierarchyDirection::Outgoing);
    m_tree->Expand(root);
    RequestCalls(callers);
    RequestCalls(callees);
    m_tree->SelectItem(root);
    m_tree->SetFocus();
}

void CallHierarchyPane::RequestCalls(const wxTreeItemId& tree_item)
{
    auto data = GetNodeData(m_tree, tree_item);
    if (!data || data->type == NodeData::Type::Root || data->requested) {
        return;
    }

    data->requested = true;
    const size_t token = ++m_lastToken;
    m_pending[token] = {tree_item, wxGetUTCTimeMillis()};
    m_timer.Start(kTimerInterval);

    m_tree->DeleteChildren(tree_item);
    auto server = LSP::Manager::GetInstance().GetServerByName(m_serverName);
    if (server && server->SendCallHierarchyCallsRequest(data->item, data->direction, token)) {
        m_tree->AppendItem(tree_item, _("Loading..."));
    } else {
        m_pending.erase(token);
        m_tree->AppendItem(
            tree_item, _("The language server is not running") + ". " + _("Close and open this item to try again"));
        data->requested = false;
    }
}

void CallHierarchyPane::AddCalls(const wxTreeItemId& tree_item, const std::vector<LSP::CallHierarchyItem>& calls)
{
    auto data = GetNodeData(m_tree, tree_item);
    CHECK_PTR_RET(data);
    const bool is_incoming = data->direction == LSP::CallHierarchyDirection::Incoming;

    m_tree->DeleteChildren(tree_item);
    for (const auto& call : calls) {
        // The place that a double click opens
        const auto& ranges = call.GetCalls();
        const auto& range = is_incoming && !ranges.empty() ? ranges[0] : call.GetLocation().GetRange();
        wxString label = GetDisplayName(call) + "  " + FormatPlace(call.GetLocation().GetPath(), range);
        if (ranges.size() > 1) {
            label << "  " << wxString::Format(_("(%d calls)"), static_cast<int>(ranges.size()));
        }
        const int image = GetImage(call.GetKind());
        wxTreeItemId child = m_tree->AppendItem(
            tree_item, label, image, image, new NodeData(NodeData::Type::Call, call, data->direction));
        // Something to expand. It is replaced when the user expands the item
        m_tree->AppendItem(child, _("Loading..."));
    }
    if (calls.empty()) {
        m_tree->AppendItem(tree_item, is_incoming ? _("No callers were found") : _("No calls were found"));
    }
    m_tree->Expand(tree_item);
}

void CallHierarchyPane::OnItemExpanding(wxTreeEvent& event)
{
    event.Skip();
    RequestCalls(event.GetItem());
}

void CallHierarchyPane::OnItemActivated(wxTreeEvent& event)
{
    auto data = GetNodeData(m_tree, event.GetItem());
    if (!data || data->type == NodeData::Type::Group) {
        event.Skip();
        return;
    }
    if (data->type == NodeData::Type::Call && data->direction == LSP::CallHierarchyDirection::Incoming) {
        GoToCall(event.GetItem());
    } else {
        GoToFunction(event.GetItem());
    }
}

void CallHierarchyPane::GoToFunction(const wxTreeItemId& tree_item)
{
    auto data = GetNodeData(m_tree, tree_item);
    CHECK_PTR_RET(data);
    LSP::Manager::GetInstance().OpenLocation(data->item.GetLocation());
}

void CallHierarchyPane::GoToCall(const wxTreeItemId& tree_item)
{
    auto data = GetNodeData(m_tree, tree_item);
    CHECK_PTR_RET(data);
    if (data->item.GetCalls().empty()) {
        GoToFunction(tree_item);
        return;
    }

    // The call is in the file of the function that calls: this function, or the one above it in the tree
    LSP::Location location = data->item.GetLocation();
    if (data->direction == LSP::CallHierarchyDirection::Outgoing) {
        auto caller = GetNodeData(m_tree, m_tree->GetItemParent(tree_item));
        CHECK_PTR_RET(caller);
        location = caller->item.GetLocation();
    }
    location.SetRange(data->item.GetCalls()[0]);
    LSP::Manager::GetInstance().OpenLocation(location);
}

void CallHierarchyPane::OnContextMenu(wxTreeEvent& event)
{
    const wxTreeItemId tree_item = event.GetItem();
    auto data = GetNodeData(m_tree, tree_item);
    if (!data || data->type == NodeData::Type::Group) {
        return;
    }

    enum { ID_GO_TO_CALL = 1, ID_GO_TO_FUNCTION, ID_SHOW_HIERARCHY };
    wxMenu menu;
    if (data->type == NodeData::Type::Call) {
        menu.Append(ID_GO_TO_CALL, _("Go to Call"));
    }
    menu.Append(ID_GO_TO_FUNCTION, _("Go to Function"));
    menu.AppendSeparator();
    menu.Append(ID_SHOW_HIERARCHY,
                data->type == NodeData::Type::Root ? _("Refresh") : _("Show Call Hierarchy of This Function"));

    switch (m_tree->GetPopupMenuSelectionFromUser(menu)) {
    case ID_GO_TO_CALL:
        GoToCall(tree_item);
        break;
    case ID_GO_TO_FUNCTION:
        GoToFunction(tree_item);
        break;
    case ID_SHOW_HIERARCHY: {
        // A copy: the data is deleted with the tree item
        const LSP::CallHierarchyItem item = data->item;
        ShowFunction(item);
        break;
    }
    default:
        break;
    }
}
