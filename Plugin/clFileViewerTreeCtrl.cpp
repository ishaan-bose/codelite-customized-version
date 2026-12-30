#include "clFileViewerTreeCtrl.h"

#include "Theme/clTheme.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>
#include <wx/filename.h>
#include <wx/utils.h>

#ifdef __WXGTK__
#include <gtk/gtk.h>
#endif

wxDEFINE_EVENT(wxEVT_FILE_TREE_CLICKED, wxDataViewEvent);
wxDEFINE_EVENT(wxEVT_FILE_TREE_DROPPED, wxDataViewEvent);
wxDEFINE_EVENT(wxEVT_FILE_TREE_RENAMED, wxDataViewEvent);

#ifdef __WXGTK__
namespace
{
/// The native list takes the press of the left button before wxWidgets can send an event: send the event ourselves
void OnNativePress(GtkGestureMultiPress* gesture, gint count, gdouble x, gdouble y, gpointer data)
{
    auto* tree = static_cast<wxDataViewCtrl*>(data);
    GtkWidget* widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    GdkEventSequence* sequence = gtk_gesture_single_get_current_sequence(GTK_GESTURE_SINGLE(gesture));
    auto* native_event = const_cast<GdkEvent*>(gtk_gesture_get_last_event(GTK_GESTURE(gesture), sequence));
    if (native_event && gtk_get_event_widget(native_event) != widget) {
        // The text box that renames a file
        return;
    }

    int bin_x = 0;
    int bin_y = 0;
    gtk_tree_view_convert_widget_to_bin_window_coords(
        GTK_TREE_VIEW(widget), static_cast<gint>(x), static_cast<gint>(y), &bin_x, &bin_y);

    wxMouseEvent event(count == 2 ? wxEVT_LEFT_DCLICK : wxEVT_LEFT_DOWN);
    event.SetEventObject(tree);
    event.SetId(tree->GetId());
    event.SetPosition(wxPoint(bin_x, bin_y));
    event.SetLeftDown(true);
    GdkModifierType state = static_cast<GdkModifierType>(0);
    if (native_event && gdk_event_get_state(native_event, &state)) {
        event.SetControlDown((state & GDK_CONTROL_MASK) != 0);
        event.SetShiftDown((state & GDK_SHIFT_MASK) != 0);
        event.SetAltDown((state & GDK_MOD1_MASK) != 0);
    }
    if (tree->ProcessWindowEvent(event)) {
        // Not skipped: the native list must not see it
        gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
    }
}
} // namespace
#endif

clFileViewerTreeCtrl::clFileViewerTreeCtrl(
    wxWindow* parent, wxWindowID id, const wxPoint& pos, const wxSize& size, long style)
    : wxDataViewTreeCtrl(parent, id, pos, size, style)
{
    // wxDataViewTreeCtrl::Create() sets up its only column as wxDATAVIEW_CELL_EDITABLE.
    // A slow double click must not rename a file: the cell is editable only during StartRename().
    if (wxDataViewColumn* col = GetColumn(0)) {
        if (wxDataViewRenderer* renderer = col->GetRenderer()) {
            renderer->SetMode(wxDATAVIEW_CELL_INERT);
        }
    }

    Bind(wxEVT_LEFT_DOWN, &clFileViewerTreeCtrl::OnLeftDown, this);
    Bind(wxEVT_LEFT_UP, &clFileViewerTreeCtrl::OnLeftUp, this);
    Bind(wxEVT_LEFT_DCLICK, &clFileViewerTreeCtrl::OnLeftDClick, this);
    Bind(wxEVT_MOTION, &clFileViewerTreeCtrl::OnMotion, this);
#ifdef __WXMSW__
    // The rows are a window inside this one, and the events of the mouse do not come up from it. The events come here
    // only while a drag holds the mouse
    wxWindow* rows = GetMainWindow();
    rows->Bind(wxEVT_LEFT_DOWN, &clFileViewerTreeCtrl::OnLeftDown, this);
    rows->Bind(wxEVT_LEFT_UP, &clFileViewerTreeCtrl::OnLeftUp, this);
    rows->Bind(wxEVT_LEFT_DCLICK, &clFileViewerTreeCtrl::OnLeftDClick, this);
    rows->Bind(wxEVT_MOTION, &clFileViewerTreeCtrl::OnMotion, this);
#endif
    Bind(wxEVT_DATAVIEW_ITEM_EDITING_DONE, &clFileViewerTreeCtrl::OnEditingDone, this);
#ifdef __WXGTK__
    GtkWidget* list = GtkGetTreeView();
    GtkGesture* gesture = gtk_gesture_multi_press_new(list);
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(gesture), GTK_PHASE_CAPTURE);
    g_signal_connect(gesture, "pressed", G_CALLBACK(OnNativePress), this);
    g_object_set_data_full(G_OBJECT(list), "codelite-press", gesture, g_object_unref);
#endif
    m_dragTimer.SetOwner(this);
    Bind(wxEVT_TIMER, &clFileViewerTreeCtrl::OnDragTimer, this, m_dragTimer.GetId());
    // Left/Right arrows collapse/expand the current folder.
    Bind(wxEVT_KEY_DOWN, &clFileViewerTreeCtrl::OnKeyDown, this);
}

clFileViewerTreeCtrl::~clFileViewerTreeCtrl()
{
    m_dragTimer.Stop();
    if (m_dragging) {
        wxEvtHandler::RemoveFilter(this);
    }
    if (HasCapture()) {
        ReleaseMouse();
    }
}

void clFileViewerTreeCtrl::ForgetItems()
{
    ++m_deletions;
    m_pressed = wxDataViewItem();
    m_dropTarget = wxDataViewItem();
    m_hoverFolder = wxDataViewItem();
}

wxDataViewItem clFileViewerTreeCtrl::GetItemAtScreen(const wxPoint& screen_pt) const
{
    wxPoint pt = ScreenToClient(screen_pt);
    if (!GetClientRect().Contains(pt)) {
        return wxDataViewItem();
    }
#ifdef __WXGTK__
    auto* list = GTK_TREE_VIEW(const_cast<clFileViewerTreeCtrl*>(this)->GtkGetTreeView());
    gtk_tree_view_convert_widget_to_bin_window_coords(list, pt.x, pt.y, &pt.x, &pt.y);
#endif
    return GetItemAt(pt);
}

wxDataViewItem clFileViewerTreeCtrl::GetItemAt(const wxPoint& pt) const
{
    wxDataViewItem item;
    wxDataViewColumn* column = nullptr;
    HitTest(pt, item, column);
    return item;
}

wxDataViewItem clFileViewerTreeCtrl::GetFolderOf(const wxDataViewItem& item) const
{
    if (!item.IsOk()) {
        return item;
    }
    const clTreeCtrlData* data = GetItemData(item);
    return data && data->IsFolder() ? item : GetItemParent(item);
}

void clFileViewerTreeCtrl::SendTreeEvent(wxEventType type, const wxDataViewItem& item, const wxString& text)
{
    wxDataViewEvent event(type, this, item);
    event.SetValue(wxVariant(text));
    GetEventHandler()->ProcessEvent(event);
}

void clFileViewerTreeCtrl::SelectOnly(const wxDataViewItem& item)
{
    UnselectAll();
    Select(item);
    SetCurrentItem(item);
    SendTreeEvent(wxEVT_DATAVIEW_SELECTION_CHANGED, item);
    SetFocus();
}

void clFileViewerTreeCtrl::OnLeftDClick(wxMouseEvent& event)
{
    // The first click of the two already opened or closed the folder
    m_pressed = wxDataViewItem();
    const wxDataViewItem item = GetItemAt(event.GetPosition());
    const clTreeCtrlData* data = item.IsOk() ? GetItemData(item) : nullptr;
    if (!data || !data->IsFolder()) {
        event.Skip();
    }
}

void clFileViewerTreeCtrl::OnLeftUp(wxMouseEvent& event)
{
    if (m_dragging) {
        EndDrag(true);
        return;
    }
    event.Skip();

    const wxDataViewItem item = m_pressed;
    m_pressed = wxDataViewItem();
    if (!item.IsOk() || GetItemAt(event.GetPosition()) != item) {
        return;
    }
    if (m_pressedSelection) {
        SelectOnly(item);
    }

    // A click on the arrow is handled by the native control, after this event: look at the result
    const bool was_expanded = m_wasExpanded;
    CallAfter([this, item, was_expanded, deletions = m_deletions]() {
        if (deletions != m_deletions) {
            // The item may be gone
            return;
        }
        const clTreeCtrlData* data = IsSelected(item) ? GetItemData(item) : nullptr;
        if (data && data->IsFile()) {
            SendTreeEvent(wxEVT_FILE_TREE_CLICKED, item);
        } else if (data && data->IsFolder() && IsExpanded(item) == was_expanded) {
            if (was_expanded) {
                Collapse(item);
            } else {
                Expand(item);
            }
        }
    });
}

void clFileViewerTreeCtrl::OnMotion(wxMouseEvent& event)
{
    if (m_dragging) {
        if (event.LeftIsDown()) {
            UpdateDrag();
        } else {
            // The button was released elsewhere
            EndDrag(false);
        }
        return;
    }
    if (!m_pressed.IsOk() || !m_allowMove || !event.LeftIsDown()) {
        event.Skip();
        return;
    }

    // Not the position of the event: it can include the horizontal scroll of the list
    const wxPoint delta = ::wxGetMousePosition() - m_pressedAt;
    const int threshold = clTheme::Scale(5);
    const clTreeCtrlData* data = GetItemData(m_pressed);
    // The top folders stay where they are
    if (std::max(std::abs(delta.x), std::abs(delta.y)) < threshold || !data || !GetItemParent(m_pressed).IsOk()) {
        return;
    }
    if (!IsSelected(m_pressed)) {
        SelectOnly(m_pressed);
    }
    m_draggedPaths.clear();
    wxDataViewItemArray selections;
    GetSelections(selections);
    for (const wxDataViewItem& selection : selections) {
        const clTreeCtrlData* selected = GetItemData(selection);
        if (selected && (selected->IsFile() || selected->IsFolder())) {
            m_draggedPaths.Add(selected->GetPath());
        }
    }
    m_dragging = true;
    m_dragGuard.Reset();
    m_hint = std::make_unique<clDropHint>(this);
    wxEvtHandler::AddFilter(this);
    if (!HasCapture()) {
        CaptureMouse();
    }
    m_dragTimer.Start(100);
    UpdateDrag();
}

wxRect clFileViewerTreeCtrl::GetRowOnScreen(const wxDataViewItem& item) const
{
    wxRect rect = GetItemRect(item);
    if (rect.IsEmpty()) {
        return rect;
    }
    rect.x = 0;
    rect.width = GetClientSize().GetWidth();
    rect.Intersect(wxRect(GetClientSize()));
    return wxRect(ClientToScreen(rect.GetPosition()), rect.GetSize());
}

bool clFileViewerTreeCtrl::CanDropInto(const wxString& folder) const
{
    // Not into itself, and not to the folder where it already is
    const wxString folder_path = folder + wxFileName::GetPathSeparator();
    return std::none_of(
               m_draggedPaths.begin(),
               m_draggedPaths.end(),
               [&](const wxString& path) { return folder_path.StartsWith(path + wxFileName::GetPathSeparator()); }) &&
           std::any_of(m_draggedPaths.begin(), m_draggedPaths.end(), [&](const wxString& path) {
               return wxFileName(path).GetPath() != folder;
           });
}

void clFileViewerTreeCtrl::UpdateDrag()
{
    const wxPoint mouse = ::wxGetMousePosition();
    const wxDataViewItem item = GetItemAtScreen(mouse);
    if (item != m_hoverFolder) {
        m_hoverFolder = item;
        m_hoverSince = ::wxGetLocalTimeMillis();
    }

    m_dropTarget = GetFolderOf(item);
    if (m_dropTarget.IsOk() && !CanDropInto(GetItemData(m_dropTarget)->GetPath())) {
        m_dropTarget = wxDataViewItem();
    }

    const wxRect row = m_dropTarget.IsOk() ? GetRowOnScreen(m_dropTarget) : wxRect();
    if (row.IsEmpty()) {
        m_hint->HideTarget();
    } else {
        m_hint->ShowArea(row);
    }

    wxString label = m_draggedPaths.size() == 1 ? wxFileName(m_draggedPaths[0]).GetFullName()
                                                : wxString::Format(_("%zu items"), m_draggedPaths.size());
    if (m_dropTarget.IsOk()) {
        label << wxString::FromUTF8("  \u2192  ") << GetItemData(m_dropTarget)->GetName();
    }
    m_hint->ShowLabel(mouse, label);
}

void clFileViewerTreeCtrl::OnDragTimer(wxTimerEvent&)
{
    const wxMouseState mouse = ::wxGetMouseState();
    if (!m_dragging) {
        // The native list can keep the moves of the mouse for itself while the button is down: look for them here
        if (mouse.LeftIsDown() && m_pressed.IsOk()) {
            wxMouseEvent event(wxEVT_MOTION);
            event.SetLeftDown(true);
            OnMotion(event);
        } else {
            m_dragTimer.Stop();
        }
        return;
    }
    if (m_dragGuard.IsReleaseLost()) {
        EndDrag(false);
        return;
    }

    // Open a closed folder when the mouse waits on it
    constexpr int kOpenDelay = 700;
    const clTreeCtrlData* data = m_hoverFolder.IsOk() ? GetItemData(m_hoverFolder) : nullptr;
    if (data && data->IsFolder() && !IsExpanded(m_hoverFolder) &&
        ::wxGetLocalTimeMillis() - m_hoverSince > kOpenDelay) {
        const wxDataViewItem folder = m_hoverFolder; // Expand() can reset the saved items
        Expand(folder);
    }

    // Scroll near the top and the bottom
    const wxPoint pt = ScreenToClient(::wxGetMousePosition());
    const int height = GetClientSize().GetHeight();
    const int edge = clTheme::Get(clThemeSize::kRow);
    if (pt.y < edge) {
        ScrollLines(-1);
    } else if (pt.y > height - edge) {
        ScrollLines(1);
    }
    UpdateDrag();
}

int clFileViewerTreeCtrl::FilterEvent(wxEvent& event)
{
    // wxGTK does not send wxEVT_CHAR_HOOK while the mouse is captured
    const wxEventType type = event.GetEventType();
    if (m_dragging && (type == wxEVT_CHAR_HOOK || type == wxEVT_KEY_DOWN) &&
        static_cast<wxKeyEvent&>(event).GetKeyCode() == WXK_ESCAPE) {
        EndDrag(false);
        return Event_Processed;
    }
    return Event_Skip;
}

void clFileViewerTreeCtrl::EndDrag(bool drop)
{
    m_dragging = false;
    m_pressed = wxDataViewItem();
    m_dragTimer.Stop();
    m_hint.reset();
    wxEvtHandler::RemoveFilter(this);
    if (HasCapture()) {
        ReleaseMouse();
    }

    const wxString target = m_dropTarget.IsOk() ? GetItemData(m_dropTarget)->GetPath() : wxString();
    m_dropTarget = wxDataViewItem();
    m_hoverFolder = wxDataViewItem();
    if (drop && !target.empty()) {
        // The owner can show a dialog: let this event end first
        CallAfter([this, target]() { SendTreeEvent(wxEVT_FILE_TREE_DROPPED, wxDataViewItem(), target); });
    }
}

#ifdef __WXGTK__
namespace
{
/// GTK drops the new name when the user clicks elsewhere: keep it
gboolean OnNameFocusOut(GtkWidget* widget, GdkEvent*, gpointer)
{
    g_signal_handlers_disconnect_by_func(widget, reinterpret_cast<gpointer>(OnNameFocusOut), nullptr);
    gtk_cell_editable_editing_done(GTK_CELL_EDITABLE(widget));
    gtk_cell_editable_remove_widget(GTK_CELL_EDITABLE(widget));
    return FALSE;
}

/// Select the name without the extension
gboolean SelectBaseName(gpointer data)
{
    GtkWidget* entry = GTK_WIDGET(data);
    const wxString name = wxString::FromUTF8(gtk_entry_get_text(GTK_ENTRY(entry)));
    const size_t dot = name.rfind('.');
    gtk_editable_select_region(GTK_EDITABLE(entry), 0, dot == wxString::npos || dot == 0 ? -1 : static_cast<gint>(dot));
    g_object_unref(entry);
    return G_SOURCE_REMOVE;
}

void OnNameEditingStarted(GtkCellRenderer* renderer, GtkCellEditable* editable, gchar*, gpointer)
{
    g_signal_handlers_disconnect_by_func(renderer, reinterpret_cast<gpointer>(OnNameEditingStarted), nullptr);
    if (GTK_IS_ENTRY(editable)) {
        g_signal_connect(editable, "focus-out-event", G_CALLBACK(OnNameFocusOut), nullptr);
        g_idle_add(SelectBaseName, g_object_ref(editable));
    }
}
} // namespace
#endif

void clFileViewerTreeCtrl::StartRename(const wxDataViewItem& item)
{
    wxDataViewColumn* column = GetColumn(0);
    if (m_editing || !item.IsOk() || !column) {
        return;
    }
    m_editing = true;
    EnsureVisible(item);
    column->GetRenderer()->SetMode(wxDATAVIEW_CELL_EDITABLE);
#ifdef __WXGTK__
    GtkCellRenderer* renderer = column->GetRenderer()->GetGtkHandle();
    g_signal_connect(renderer, "editing-started", G_CALLBACK(OnNameEditingStarted), nullptr);
    // A click on the icon gives the focus to the icon, and that can not be edited: give it to the name
    gtk_tree_view_column_focus_cell(GTK_TREE_VIEW_COLUMN(column->GetGtkHandle()), renderer);
#endif
    EditItem(item, column);
#ifdef __WXGTK__
    gboolean is_editing = FALSE;
    g_object_get(renderer, "editing", &is_editing, nullptr);
    if (!is_editing) {
        // No event will come: do not wait for the end
        g_signal_handlers_disconnect_by_func(renderer, reinterpret_cast<gpointer>(OnNameEditingStarted), nullptr);
        column->GetRenderer()->SetMode(wxDATAVIEW_CELL_INERT);
        m_editing = false;
    }
#endif
}

void clFileViewerTreeCtrl::OnEditingDone(wxDataViewEvent& event)
{
    // The owner renames the file, and then the item
    event.Veto();
    if (!m_editing) {
        return;
    }
    m_editing = false;

    wxString text;
    if (!event.IsEditCancelled()) {
        wxDataViewIconText value;
        value << event.GetValue();
        text = value.GetText();
    }
    const wxDataViewItem item = event.GetItem();
    CallAfter([this, item, text]() {
        GetColumn(0)->GetRenderer()->SetMode(wxDATAVIEW_CELL_INERT);
        SetFocus();
        if (!text.empty() && text != GetItemText(item)) {
            SendTreeEvent(wxEVT_FILE_TREE_RENAMED, item, text);
        }
    });
}

void clFileViewerTreeCtrl::OnKeyDown(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    if (key != WXK_LEFT && key != WXK_RIGHT) {
        event.Skip();
        return;
    }

    wxDataViewItem item = GetCurrentItem();
    if (!item.IsOk()) {
        event.Skip();
        return;
    }

    if (key == WXK_RIGHT) {
        // Expand when collapsed; if already expanded, let the native control
        // move the cursor to the first child (if any).
        clTreeCtrlData* cd = GetItemData(item);
        if (cd && cd->IsFolder() && !IsExpanded(item)) {
            Expand(item);
            return;
        }
        event.Skip();
        return;
    }

    // WXK_LEFT: collapse when expanded; if already collapsed, let native
    // move the cursor to the parent (standard tree navigation).
    clTreeCtrlData* cd = GetItemData(item);
    if (cd && cd->IsFolder() && IsExpanded(item)) {
        Collapse(item);
        return;
    }
    event.Skip();
}

void clFileViewerTreeCtrl::OnLeftDown(wxMouseEvent& event)
{
    m_pressed = wxDataViewItem();
    m_pressedSelection = false;
    if (event.CmdDown() || event.ShiftDown() || event.AltDown()) {
        // let modifier-driven range/toggle selection go through the native control
        event.Skip();
        return;
    }

    const wxDataViewItem item = GetItemAt(event.GetPosition());
    if (!item.IsOk()) {
        event.Skip();
        return;
    }
    m_pressed = item;
    m_pressedAt = ::wxGetMousePosition();
    m_wasExpanded = IsExpanded(item);
    if (m_allowMove) {
        m_dragTimer.Start(30);
    }

    if (IsSelected(item) && GetSelectedItemsCount() > 1) {
        // This can be the start of a drag of all the selected items. If it is only a click, OnLeftUp() selects this
        // item. The native control does not get this event: it would change the selection now
        m_pressedSelection = true;
        SetFocus();
        return;
    }
    event.Skip();
}

void clFileViewerTreeCtrl::SetBitmaps(std::vector<wxBitmap>* bitmaps)
{
    wxWithImages::Images images;
    if (bitmaps) {
        images.reserve(bitmaps->size());
        for (const auto& bmp : *bitmaps) {
            images.push_back(wxBitmapBundle::FromBitmap(bmp));
        }
    }
    const wxWithImages::Images old_images = std::exchange(m_itemImages, images);
    SetImages(images);
    UpdateItemIcons(wxDataViewItem(), old_images);
}

void clFileViewerTreeCtrl::UpdateItemIcons(const wxDataViewItem& parent, const wxWithImages::Images& old_images)
{
    // The items keep the bitmap, not its index. After a change of the colours, give them the new bitmap
    const auto find_new = [&](const wxBitmapBundle& bundle) -> wxBitmapBundle {
        for (size_t i = 0; bundle.IsOk() && i < old_images.size() && i < m_itemImages.size(); ++i) {
            if (old_images[i].IsSameAs(bundle)) {
                return m_itemImages[i];
            }
        }
        return {};
    };

    const int count = GetStore()->GetChildCount(parent);
    for (int i = 0; i < count; ++i) {
        const wxDataViewItem item = GetStore()->GetNthChild(parent, i);
        if (const auto icon = find_new(GetStore()->FindNode(item)->GetBitmapBundle()); icon.IsOk()) {
            SetItemIcon(item, icon);
        }
        if (GetStore()->IsContainer(item)) {
            if (const auto icon = find_new(GetStore()->FindContainerNode(item)->GetExpandedBitmapBundle());
                icon.IsOk()) {
                SetItemExpandedIcon(item, icon);
            }
            UpdateItemIcons(item, old_images);
        }
    }
}

bool clFileViewerTreeCtrl::ShouldComeBefore(clTreeCtrlData* a, clTreeCtrlData* b) const
{
    auto GetItemScore = [](clTreeCtrlData* item) -> size_t {
        size_t score = 0;
        if (item->IsFolder() || item->IsDummy()) {
            score += 100;
        }

        if (!item->GetName().empty()) {
            auto ch = item->GetName()[0];
            if (ch == '_' || ch == '.') {
                // Hidden file
                score += 10;
            }
        }
        return score;
    };

    size_t scoreA = GetItemScore(a);
    size_t scoreB = GetItemScore(b);
    if (scoreA != scoreB) {
        return scoreA > scoreB;
    }
    return a->GetName().CmpNoCase(b->GetName()) < 0;
}

wxDataViewItem clFileViewerTreeCtrl::InsertSorted(const wxDataViewItem& parent,
                                                  const wxString& text,
                                                  int icon,
                                                  int expandedIcon,
                                                  bool isContainer,
                                                  wxClientData* data)
{
    clTreeCtrlData* newData = static_cast<clTreeCtrlData*>(data);
    int count = GetChildCount(parent);

    // Despite its name, wxDataViewTreeStore::InsertItem(parent, "previous", ...) inserts the new
    // item immediately BEFORE "previous" in the child list. Find the first existing child that
    // should come after the new item and use it as that anchor.
    wxDataViewItem nextItem;
    for (int i = 0; i < count; ++i) {
        wxDataViewItem child = GetNthChild(parent, i);
        clTreeCtrlData* childData = GetItemData(child);
        if (childData && ShouldComeBefore(newData, childData)) {
            nextItem = child;
            break;
        }
    }

    if (!nextItem.IsOk()) {
        // the new item goes at the end (this also covers the "no children yet" case)
        return isContainer ? AppendContainer(parent, text, icon, expandedIcon, data)
                           : AppendItem(parent, text, icon, data);
    }
    return isContainer ? InsertContainer(parent, nextItem, text, icon, expandedIcon, data)
                       : InsertItem(parent, nextItem, text, icon, data);
}

wxDataViewItem clTreeNodeIndex::Find(const wxString& path)
{
#ifdef __WXMSW__
    wxString lcpath = path.Lower();
    if (m_children.count(lcpath)) {
        return m_children.find(lcpath)->second;
    }
#else
    if (m_children.count(path)) {
        return m_children.find(path)->second;
    }
#endif
    return wxDataViewItem();
}

void clTreeNodeIndex::Add(const wxString& path, const wxDataViewItem& item)
{
    m_children.insert({
#ifdef __WXMSW__
        path.Lower()
#else
        path
#endif
            ,
        item});
}

void clTreeNodeIndex::Delete(const wxString& name)
{
    m_children.erase(
#ifdef __WXMSW__
        name.Lower()
#else
        name
#endif
    );
}
