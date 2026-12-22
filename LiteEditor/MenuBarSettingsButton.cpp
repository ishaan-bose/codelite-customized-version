#include "MenuBarSettingsButton.hpp"

#include "Keyboard/clKeyboardManager.h"
#include "bitmap_loader.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"

#include <wx/frame.h>
#include <wx/menu.h>

#ifdef __WXGTK3__
// We need this ugly hack to workaround a gtk2-wxGTK name-clash
// See http://trac.wxwidgets.org/ticket/10883
#define GSocket GlibGSocket
#include <gtk/gtk.h>
#undef GSocket

namespace
{
GtkWidget* FindMenuBar(GtkWidget* widget)
{
    if (GTK_IS_MENU_BAR(widget)) {
        return widget;
    }
    GtkWidget* menu_bar = nullptr;
    if (GTK_IS_CONTAINER(widget)) {
        GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
        for (GList* child = children; child && !menu_bar; child = child->next) {
            menu_bar = FindMenuBar(GTK_WIDGET(child->data));
        }
        g_list_free(children);
    }
    return menu_bar;
}

/// GTK handles a short click on a menu as "open it and wait". There is nothing to open here, so handle the mouse first
extern "C" gboolean clOnSettingsButtonMouse(GtkWidget* WXUNUSED(widget), GdkEventButton* event, gpointer WXUNUSED(data))
{
    if (event->button != GDK_BUTTON_PRIMARY) {
        return FALSE;
    }
    if (event->type == GDK_BUTTON_RELEASE) {
        EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(
            wxCommandEvent{wxEVT_MENU, wxID_PREFERENCES});
    }
    return TRUE;
}

/// With the keyboard
extern "C" void clOnSettingsButton(GtkMenuItem* WXUNUSED(item), gpointer WXUNUSED(data))
{
    // Not now: the menu bar still has the mouse
    EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(wxCommandEvent{wxEVT_MENU, wxID_PREFERENCES});
}
} // namespace

MenuBarSettingsButton::MenuBarSettingsButton(wxMenuBar* menu_bar)
{
    GtkWidget* gtk_menu_bar = menu_bar ? FindMenuBar(menu_bar->GetHandle()) : nullptr;
    if (!gtk_menu_bar) {
        return;
    }

    GtkWidget* image = gtk_image_new();
    // The image is destroyed together with the menu bar. This sets the pointer to null then
    m_image = image;
    g_object_add_weak_pointer(G_OBJECT(image), &m_image);
    UpdateIcon();

    GtkWidget* item = gtk_menu_item_new();
    gtk_container_add(GTK_CONTAINER(item), image);
    const clKeyboardShortcut shortcut = clKeyboardManager::Get()->GetShortcutForCommand("wxID_PREFERENCES");
    wxString tooltip = _("Settings");
    if (shortcut.IsOk()) {
        tooltip << " (" << shortcut.DisplayString() << ")";
    }
    gtk_widget_set_tooltip_text(item, tooltip.utf8_str());
    // At the right end of the menu bar
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_menu_item_set_right_justified(GTK_MENU_ITEM(item), TRUE);
    G_GNUC_END_IGNORE_DEPRECATIONS
    g_signal_connect(item, "button-press-event", G_CALLBACK(clOnSettingsButtonMouse), nullptr);
    g_signal_connect(item, "button-release-event", G_CALLBACK(clOnSettingsButtonMouse), nullptr);
    g_signal_connect(item, "activate", G_CALLBACK(clOnSettingsButton), nullptr);
    gtk_menu_shell_append(GTK_MENU_SHELL(gtk_menu_bar), item);
    gtk_widget_show_all(item);

    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &MenuBarSettingsButton::OnBitmapsUpdated, this);
}

MenuBarSettingsButton::~MenuBarSettingsButton()
{
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &MenuBarSettingsButton::OnBitmapsUpdated, this);
    if (m_image) {
        g_object_remove_weak_pointer(G_OBJECT(m_image), &m_image);
    }
}

void MenuBarSettingsButton::UpdateIcon()
{
    if (m_image) {
        const wxBitmap bitmap = clGetManager()->GetStdIcons()->LoadBitmap("settings");
        gtk_image_set_from_pixbuf(GTK_IMAGE(m_image), bitmap.IsOk() ? bitmap.GetPixbuf() : nullptr);
    }
}
#else
MenuBarSettingsButton::MenuBarSettingsButton(wxMenuBar* WXUNUSED(menu_bar)) {}
MenuBarSettingsButton::~MenuBarSettingsButton() = default;
void MenuBarSettingsButton::UpdateIcon() {}
#endif

void MenuBarSettingsButton::OnBitmapsUpdated(clCommandEvent& event)
{
    event.Skip();
    UpdateIcon();
}
