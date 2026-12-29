#include "Theme/clDialogStyle.hpp"

#include "Theme/clTheme.hpp"
#include "cl_config.h"

#include <algorithm>
#include <vector>
#include <wx/bookctrl.h>
#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/display.h>
#include <wx/eventfilter.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/splitter.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/weakref.h>

#ifdef __WXGTK__
#include <gtk/gtk.h>
#endif

namespace
{
/// The dialogs that are done, and still exist: some are only hidden, and shown again later
struct StyledDialog {
    wxWeakRef<wxDialog> dialog;
    int size_zoom;                      // the zoom of the program when the dialog got its size
    int last_zoom;                      // the zoom that UpdateSizes() saw last
    wxSize zoomed_size = wxDefaultSize; // the size when the zoom was changed while the dialog was open

    /// The zoom that the current size belongs to
    int GetSizeZoom() const
    {
        const bool resized = zoomed_size != wxDefaultSize && zoomed_size != dialog->GetSize();
        return resized ? last_zoom : size_zoom;
    }
};
std::vector<StyledDialog> styled_dialogs;

StyledDialog* FindStyled(const wxDialog* dialog)
{
    const auto where =
        std::ranges::find_if(styled_dialogs, [dialog](const auto& entry) { return entry.dialog.get() == dialog; });
    return where == styled_dialogs.end() ? nullptr : &*where;
}

bool IsStyled(const wxDialog* dialog) { return FindStyled(dialog) != nullptr; }

enum class Role {
    kNone,   // not a button of the dialog itself
    kOther,  // an extra button: stays at the left side
    kApply,  // save, and stay open
    kCancel, // close without saving
    kMain,   // do it
};

Role GetRole(const wxButton* button)
{
    switch (button->GetId()) {
    case wxID_OK:
    case wxID_YES:
    case wxID_SAVE:
        return Role::kMain;
    case wxID_CANCEL:
    case wxID_CLOSE:
    case wxID_NO:
        return Role::kCancel;
    case wxID_APPLY:
        return Role::kApply;
    default:
        break;
    }
    // Many dialogs do not use the standard numbers
    const wxString label = button->GetLabelText().Lower();
    if (label == "ok" || label == _("OK").Lower() || label == _("Save").Lower()) {
        return Role::kMain;
    }
    if (label == _("Cancel").Lower() || label == _("Close").Lower()) {
        return Role::kCancel;
    }
    return label == _("Apply").Lower() ? Role::kApply : Role::kOther;
}

/// The place of a button, from left to right
int GetOrder(Role role)
{
#ifdef __WXMSW__
    static const std::vector<Role> order = {Role::kOther, Role::kMain, Role::kCancel, Role::kApply};
#else
    // The same as the message boxes and the file dialogs of the desktop
    static const std::vector<Role> order = {Role::kOther, Role::kApply, Role::kCancel, Role::kMain};
#endif
    return static_cast<int>(std::ranges::find(order, role) - order.begin());
}

/// A row with only buttons, and at least one of them closes the dialog
bool IsButtonRow(const wxSizer* sizer)
{
    const auto box = dynamic_cast<const wxBoxSizer*>(sizer);
    if (!box || box->GetOrientation() != wxHORIZONTAL || dynamic_cast<const wxStaticBoxSizer*>(sizer)) {
        return false;
    }
    bool closes = false;
    for (const wxSizerItem* item : sizer->GetChildren()) {
        if (item->IsSpacer()) {
            continue;
        }
        const auto button = item->IsWindow() ? dynamic_cast<const wxButton*>(item->GetWindow()) : nullptr;
        if (!button) {
            return false;
        }
        const Role role = GetRole(button);
        closes |= role == Role::kMain || role == Role::kCancel;
    }
    return closes;
}

/// The sizer of an item: the item itself, or what is inside its panel
wxSizer* GetInnerSizer(const wxSizerItem* item)
{
    const auto panel = item->IsWindow() ? dynamic_cast<const wxPanel*>(item->GetWindow()) : nullptr;
    return panel ? panel->GetSizer() : item->GetSizer();
}

/// Find the row with the main buttons. `items` gets the places of the row, and of the sizers around it, from the inside
/// to the outside
wxSizer* FindButtonRow(wxSizer* sizer, std::vector<wxSizerItem*>* items)
{
    // It is at the bottom: start there
    const auto& children = sizer->GetChildren();
    for (auto node = children.GetLast(); node; node = node->GetPrevious()) {
        wxSizerItem* item = node->GetData();
        wxSizer* inner = GetInnerSizer(item);
        if (!inner) {
            continue;
        }
        wxSizer* row = IsButtonRow(inner) ? inner : FindButtonRow(inner, items);
        if (row) {
            items->push_back(item);
            return row;
        }
    }
    return nullptr;
}

/// Is there nothing else than `item` in the sizer?
bool IsAlone(const wxSizer* sizer, const wxSizerItem* item)
{
    return std::ranges::all_of(
        sizer->GetChildren(), [item](const wxSizerItem* other) { return other == item || other->IsSpacer(); });
}

/// Make the row with the main buttons as wide as the dialog
void ExpandRow(const std::vector<wxSizerItem*>& items)
{
    for (size_t i = 0; i < items.size(); ++i) {
        wxSizerItem* item = items[i];
        constexpr int ALIGNMENT = wxALIGN_CENTRE_HORIZONTAL | wxALIGN_CENTRE_VERTICAL | wxALIGN_RIGHT | wxALIGN_BOTTOM;
        item->SetFlag((item->GetFlag() & ~ALIGNMENT) | wxEXPAND);
        const wxSizer* around = i + 1 < items.size() ? GetInnerSizer(items[i + 1]) : nullptr;
        if (!around || !IsAlone(around, item)) {
            break;
        }
        const auto box = dynamic_cast<const wxBoxSizer*>(around);
        if (box && box->GetOrientation() == wxHORIZONTAL) {
            item->SetProportion(1);
        }
    }
}

wxButton* FindMainButton(const wxSizer* row)
{
    for (const wxSizerItem* item : row->GetChildren()) {
        const auto button = dynamic_cast<wxButton*>(item->GetWindow());
        if (button && GetRole(button) == Role::kMain) {
            return button;
        }
    }
    return nullptr;
}

/// Extra buttons at the left, and the main buttons at the right, always in the same order
void ArrangeButtons(wxSizer* row)
{
    std::vector<wxButton*> buttons;
    for (const wxSizerItem* item : row->GetChildren()) {
        if (const auto button = dynamic_cast<wxButton*>(item->GetWindow())) {
            buttons.push_back(button);
        }
    }
    std::ranges::stable_sort(buttons, {}, [](const wxButton* button) { return GetOrder(GetRole(button)); });

    // Does not delete the buttons
    row->Clear(false);
    const int gap = clTheme::Get(clThemeSize::kPadding);
    bool stretched = false;
    wxWindow* previous = nullptr;
    for (wxButton* button : buttons) {
        if (!stretched && GetRole(button) != Role::kOther) {
            row->AddStretchSpacer();
            stretched = true;
        }
        row->Add(button, wxSizerFlags().CentreVertical().Border(wxLEFT, previous ? gap : 0));
        // The Tab key follows what you see
        if (previous) {
            button->MoveAfterInTabOrder(previous);
        }
        previous = button;
    }
}

/// Even spaces that follow the zoom, and labels that start at the same place
void ArrangeSizer(wxSizer* sizer, bool outer)
{
    constexpr int SMALLEST_BORDER = 6;
    constexpr int DEFAULT_BORDER = 5; // what wxCrafter uses everywhere

    const auto grid = dynamic_cast<const wxFlexGridSizer*>(sizer);
    int index = 0;
    for (wxSizerItem* item : sizer->GetChildren()) {
        if (const int border = item->GetBorder(); border > 0) {
            // Many borders were made with FromDIP(), which is larger than the number on a scaled Windows screen
            // A larger one has the screen scaling already, so it only needs the zoom
            item->SetBorder(border <= wxWindow::FromDIP(DEFAULT_BORDER, nullptr)
                                ? clTheme::Scale(outer ? SMALLEST_BORDER + 2 : SMALLEST_BORDER)
                                : clTheme::ScaleDIP(border));
        }
        if (grid && grid->GetCols() == 2 && index % 2 == 0 && dynamic_cast<wxStaticText*>(item->GetWindow())) {
            item->SetFlag((item->GetFlag() & ~(wxALIGN_RIGHT | wxALIGN_CENTRE_HORIZONTAL | wxEXPAND)) |
                          wxALIGN_CENTRE_VERTICAL);
        }
        if (item->IsSizer()) {
            ArrangeSizer(item->GetSizer(), false);
        }
        ++index;
    }
}

/// The pages of a dialog have their own sizers
void ArrangeChildren(wxWindow* window)
{
    for (wxWindow* child : window->GetChildren()) {
        if (child->IsTopLevel()) {
            continue;
        }
        const bool is_container = dynamic_cast<wxPanel*>(child) || dynamic_cast<wxBookCtrlBase*>(child) ||
                                  dynamic_cast<wxSplitterWindow*>(child) || dynamic_cast<wxStaticBox*>(child);
        if (!is_container) {
            continue;
        }
        if (child->GetSizer()) {
            ArrangeSizer(child->GetSizer(), false);
        }
        ArrangeChildren(child);
    }
}

bool HasButton(const wxWindow* window, int id)
{
    return id != wxID_NONE && dynamic_cast<wxButton*>(window->FindWindow(id)) != nullptr;
}

/// Esc closes the dialog. wxWidgets does it only when there is a button with one of the standard numbers
void OnCharHook(wxKeyEvent& event)
{
    const auto dialog = dynamic_cast<wxDialog*>(event.GetEventObject());
    wxWindow* window = dynamic_cast<wxWindow*>(event.GetEventObject());
    wxDialog* top = dialog ? dialog : dynamic_cast<wxDialog*>(wxGetTopLevelParent(window));
    if (event.GetKeyCode() != WXK_ESCAPE || event.HasAnyModifiers() || !top || top->GetEscapeId() == wxID_NONE ||
        HasButton(top, wxID_CANCEL) || HasButton(top, top->GetAffirmativeId()) || HasButton(top, top->GetEscapeId())) {
        event.Skip();
        return;
    }
    top->Close();
}

wxString GetSizeKey(const wxDialog* dialog)
{
    // The dialogs made with wxCrafter have the name of their class
    const wxString name = dialog->GetName();
    if (name.empty() || name == wxASCII_STR(wxDialogNameStr) || !dialog->HasFlag(wxRESIZE_BORDER)) {
        return {};
    }
    return "dialog-size/" + name;
}

wxRect GetScreen(const wxWindow* window)
{
    const int index = wxDisplay::GetFromWindow(window);
    return wxDisplay(index == wxNOT_FOUND ? 0u : static_cast<unsigned>(index)).GetClientArea();
}

/// On some desktops (GNOME) the size of the title bar is not known before the dialog is on the screen. wxWidgets then
/// keeps the size of the whole window, so the content gets smaller and the lower part is cut. Make it large enough
/// again
void KeepContentVisible(wxDialog* dialog)
{
    if (!dialog->GetSizer() || dialog->IsMaximized()) {
        return;
    }
    const wxWindow* parent = dialog->GetParent() ? wxGetTopLevelParent(dialog->GetParent()) : nullptr;
    wxSize needed = dialog->GetSizer()->GetMinSize();
    needed.DecTo(GetScreen(parent ? parent : dialog).GetSize() - wxSize(clTheme::Scale(40), clTheme::Scale(100)));

    wxSize client = dialog->GetClientSize();
    if (client.x >= needed.x && client.y >= needed.y) {
        return;
    }
    client.IncTo(needed);

    // wxTextEntryDialog also sets a maximum height, too early in the same way. It would stop the change
    const wxSize needed_window = dialog->ClientToWindowSize(needed);
    wxSize maximum = dialog->GetMaxSize();
    if (maximum.x != wxDefaultCoord) {
        maximum.x = std::max(maximum.x, needed_window.x);
    }
    if (maximum.y != wxDefaultCoord) {
        maximum.y = std::max(maximum.y, needed_window.y);
    }
    dialog->SetMaxSize(maximum);
    dialog->SetMinSize(needed_window);
    dialog->SetClientSize(client);
    dialog->Layout();
}

/// Large enough for everything in the dialog, but not larger than the screen. In the middle of the main window
void ArrangeDialog(wxDialog* dialog)
{
    const wxWindow* parent = dialog->GetParent() ? wxGetTopLevelParent(dialog->GetParent()) : nullptr;
    const wxRect screen = GetScreen(parent ? parent : dialog);
    const wxSize largest = screen.GetSize() - wxSize(clTheme::Scale(40), clTheme::Scale(60));

    wxSize best = dialog->GetSizer()->ComputeFittingWindowSize(dialog);
    best.DecTo(largest);
    wxSize size = dialog->GetSize();
    if (const wxString key = GetSizeKey(dialog); !key.empty()) {
        const wxString saved = clConfig::Get().Read(key, wxString());
        long width = 0;
        long height = 0;
        if (saved.BeforeFirst('x').ToCLong(&width) && saved.AfterFirst('x').ToCLong(&height)) {
            size = wxSize(clTheme::Scale(width), clTheme::Scale(height));
        }
    }
    size.IncTo(best);
    size.DecTo(largest);

    dialog->SetMinSize(best);
    dialog->SetSize(size);
    dialog->Layout();
    KeepContentVisible(dialog);
    if (!parent) {
        dialog->CentreOnScreen();
        return;
    }

    dialog->CentreOnParent();
    wxPoint position = dialog->GetPosition();
    position.x = std::max(screen.x, std::min(position.x, screen.GetRight() - size.x));
    position.y = std::max(screen.y, std::min(position.y, screen.GetBottom() - size.y));
    dialog->Move(position);
}

void SaveSize(const wxDialog* dialog)
{
    const wxString key = GetSizeKey(dialog);
    const StyledDialog* styled = FindStyled(dialog);
    if (key.empty() || !styled || dialog->IsMaximized()) {
        return;
    }
    // Without the zoom. The zoom can be changed while the dialog is open, for example in the Settings window: use the
    // one that the size belongs to
    const wxSize size = dialog->GetSize() * 100 / std::max(1, styled->GetSizeZoom());
    clConfig::Get().Write(key, wxString::Format("%dx%d", size.x, size.y));
}

#ifdef __WXGTK__
/// GNOME ties a modal dialog to its window: dragging the dialog drags the whole program. It does this only with windows
/// of the type "dialog". A normal window with a parent still stays above it, and gets no entry in the window list
void DetachFromParent(GtkWindow* window)
{
    if (gtk_window_get_type_hint(window) == GDK_WINDOW_TYPE_HINT_DIALOG) {
        gtk_window_set_skip_taskbar_hint(window, TRUE);
        gtk_window_set_type_hint(window, GDK_WINDOW_TYPE_HINT_NORMAL);
        if (GdkWindow* gdk_window = gtk_widget_get_window(GTK_WIDGET(window))) {
            gdk_window_set_type_hint(gdk_window, GDK_WINDOW_TYPE_HINT_NORMAL);
        }
    }
}

/// Called for each widget, just before it becomes visible. This also finds the message boxes and the file dialogs,
/// which are made by GTK
gboolean OnRealize(GSignalInvocationHint*, guint, const GValue* values, gpointer)
{
    auto* widget = static_cast<GtkWidget*>(g_value_get_object(values));
    if (GTK_IS_DIALOG(widget)) {
        DetachFromParent(GTK_WINDOW(widget));
    }
    return TRUE; // stay connected
}
#endif

/// The control that has the focus inside the dialog, or gets it when the dialog becomes active. Null when there is none
wxWindow* GetFocusOf(wxDialog* dialog)
{
    wxWindow* focus = wxWindow::FindFocus();
#ifdef __WXGTK__
    if (!focus || wxGetTopLevelParent(focus) != dialog) {
        // The desktop did not activate the dialog yet: GTK knows which control the dialog chose
        focus = nullptr;
        GtkWidget* widget = gtk_window_get_focus(GTK_WINDOW(dialog->GetHandle()));
        std::vector<wxWindow*> windows{dialog};
        while (widget && !windows.empty()) {
            wxWindow* window = windows.back();
            windows.pop_back();
            if (window->GetHandle() == widget || gtk_widget_is_ancestor(widget, window->GetHandle())) {
                // Maybe one of its children is a better answer
                focus = window;
                windows.assign(window->GetChildren().begin(), window->GetChildren().end());
            }
        }
    }
#endif
    // A panel with fields, the pages of a book and a field on a hidden page can have the focus by mistake, but get
    // no keys
    const auto is_only_a_box = [](const wxWindow* window) {
        const bool is_box = window->IsKindOf(wxCLASSINFO(wxPanel)) || window->IsKindOf(wxCLASSINFO(wxBookCtrlBase));
        return window->GetClassInfo() == wxCLASSINFO(wxPanel) || (is_box && !window->GetChildren().empty());
    };
    if (!focus || focus == dialog || is_only_a_box(focus) || !focus->IsShownOnScreen() || !focus->IsEnabled() ||
        wxGetTopLevelParent(focus) != dialog) {
        return nullptr;
    }
    return focus;
}

/// The first field where the user can type
wxWindow* FindTextField(wxWindow* parent)
{
    for (wxWindow* child : parent->GetChildren()) {
        if (!child->IsShown() || !child->IsEnabled() || child->IsTopLevel()) {
            continue;
        }
        const auto text = dynamic_cast<wxTextCtrl*>(child);
        if ((text && text->IsEditable()) || dynamic_cast<wxSpinCtrl*>(child)) {
            return child;
        }
        if (wxWindow* field = FindTextField(child)) {
            return field;
        }
    }
    return nullptr;
}

/// Sees the events of all the windows of the program
class DialogFilter : public wxEventFilter
{
public:
    int FilterEvent(wxEvent& event) override
    {
        const wxEventType type = event.GetEventType();
        if (type != wxEVT_INIT_DIALOG && type != wxEVT_SHOW) {
            return Event_Skip;
        }
        if (const auto dialog = dynamic_cast<wxDialog*>(event.GetEventObject())) {
            if (type == wxEVT_INIT_DIALOG) {
                clDialogStyle::Apply(dialog);
            } else if (static_cast<wxShowEvent&>(event).IsShown()) {
                // A dialog with its own InitDialog() function never sends wxEVT_INIT_DIALOG
                if (!IsStyled(dialog)) {
                    clDialogStyle::Apply(dialog);
                }
            } else if (IsStyled(dialog)) {
                SaveSize(dialog);
            }
        }
        return Event_Skip;
    }
};
} // namespace

void clDialogStyle::Initialise()
{
    // Never deleted: it is used until the program ends
    static DialogFilter* filter = nullptr;
    if (!filter) {
        filter = new DialogFilter;
        wxEvtHandler::AddFilter(filter);
#ifdef __WXGTK__
        g_type_class_unref(g_type_class_ref(GTK_TYPE_WIDGET)); // the signal exists only after this
        g_signal_add_emission_hook(g_signal_lookup("realize", GTK_TYPE_WIDGET), 0, &OnRealize, nullptr, nullptr);
#endif
    }
}

void clDialogStyle::UpdateSizes()
{
    for (StyledDialog& styled : styled_dialogs) {
        wxDialog* dialog = styled.dialog.get();
        if (!dialog || !dialog->IsShown() || !dialog->GetSizer()) {
            continue;
        }
        if (const int zoom = clTheme::Scale(100); zoom != styled.last_zoom) {
            styled.size_zoom = styled.GetSizeZoom();
            styled.zoomed_size = dialog->GetSize();
            styled.last_zoom = zoom;
        }
        wxSize best = dialog->GetSizer()->ComputeFittingWindowSize(dialog);
        best.DecTo(GetScreen(dialog).GetSize() - wxSize(clTheme::Scale(40), clTheme::Scale(60)));
        dialog->SetMinSize(best);
        KeepContentVisible(dialog);
    }
}

void clDialogStyle::Apply(wxDialog* dialog)
{
    // The dialogs of the desktop have no sizer, and popups have no title
    if (!dialog || !dialog->GetSizer() || !dialog->HasFlag(wxCAPTION) || IsStyled(dialog)) {
        return;
    }
    std::erase_if(styled_dialogs, [](const auto& entry) { return entry.dialog.get() == nullptr; });
    styled_dialogs.push_back({dialog, clTheme::Scale(100), clTheme::Scale(100)});

#ifdef __WXGTK__
    DetachFromParent(GTK_WINDOW(dialog->GetHandle()));
#endif

    // Before the rows of buttons get their own spaces
    ArrangeSizer(dialog->GetSizer(), true);
    ArrangeChildren(dialog);

    std::vector<wxSizerItem*> items;
    if (wxSizer* row = FindButtonRow(dialog->GetSizer(), &items)) {
        ArrangeButtons(row);
        ExpandRow(items);
        // The accent colour, and the Enter key. A dialog may choose another one of its main buttons
        wxButton* main_button = FindMainButton(row);
        wxWindow* default_item = dialog->GetDefaultItem();
        if (main_button && !(default_item && row->GetItem(default_item))) {
            main_button->SetDefault();
        }
        // "Apply" is disabled after it is used, and a disabled button gets no keys: Esc and Enter would do nothing
        for (const wxSizerItem* item : row->GetChildren()) {
            const auto button = dynamic_cast<wxButton*>(item->GetWindow());
            if (button && main_button && GetRole(button) == Role::kApply) {
                button->Bind(wxEVT_BUTTON, [main_button](wxCommandEvent& event) {
                    event.Skip();
                    main_button->CallAfter(&wxButton::SetFocus);
                });
            }
        }
    }
    dialog->Bind(wxEVT_CHAR_HOOK, &OnCharHook);
    ArrangeDialog(dialog);
    dialog->Bind(wxEVT_SIZE, [dialog, count = 0](wxSizeEvent& event) mutable {
        event.Skip();
        // Only when the dialog opens. Later changes are made by the user
        constexpr int MAX_CHECKS = 5;
        if (dialog->IsShown() && count < MAX_CHECKS) {
            ++count;
            dialog->CallAfter([dialog]() { KeepContentVisible(dialog); });
        }
    });

    // The keyboard, so also Esc, only works when something in the dialog has the focus
    dialog->CallAfter([dialog]() {
        if (!dialog->IsShown()) {
            return;
        }
        const wxWindow* focus = GetFocusOf(dialog);
        wxWindow* main_button = dialog->GetDefaultItem();
        // An extra button must not be the one that Enter presses
        const bool on_extra_button = dynamic_cast<const wxButton*>(focus) && main_button && focus != main_button;
        if (focus && !on_extra_button) {
            return;
        }
        // The user wants to type at once
        wxWindow* target = focus ? nullptr : FindTextField(dialog);
        if (!target) {
            target = main_button ? main_button : dialog;
        }
        target->SetFocus();
    });
}
