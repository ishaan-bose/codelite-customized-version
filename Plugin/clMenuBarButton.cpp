#include "clMenuBarButton.hpp"

#include "Theme/clTheme.hpp"
#include "bitmap_loader.h"
#include "codelite_events.h"
#include "event_notifier.h"

#include <wx/frame.h>
#include <wx/menu.h>

#if defined(__WXGTK__) && defined(__WXGTK3__)
// We need this ugly hack to workaround a gtk2-wxGTK name-clash
// See http://trac.wxwidgets.org/ticket/10883
#define GSocket GlibGSocket
#include <gtk/gtk.h>
#undef GSocket

struct clMenuBarButton::Native {
    static void SendCommand(const clMenuBarButton* self)
    {
        // An open menu keeps the mouse and the keyboard, so the new window would not react
        gtk_menu_shell_cancel(GTK_MENU_SHELL(self->m_menuBar->GetHandle()));
        if (wxFrame* frame = self->m_menuBar->GetFrame()) {
            wxCommandEvent event{wxEVT_MENU, self->m_command};
            event.SetEventObject(frame);
            // GTK must be done with the click first
            frame->GetEventHandler()->QueueEvent(event.Clone());
        }
    }

    /// The keyboard
    static void OnActivate(GtkMenuItem*, gpointer data) { SendCommand(static_cast<clMenuBarButton*>(data)); }

    /// The menu bar must not see the clicks: it takes a quick click as the start of the choice of a menu entry
    static gboolean OnButtonPress(GtkWidget*, GdkEventButton* event, gpointer data)
    {
        static_cast<clMenuBarButton*>(data)->m_pressed = event->button == GDK_BUTTON_PRIMARY;
        return TRUE;
    }

    static gboolean OnButtonRelease(GtkWidget* item, GdkEventButton* event, gpointer data)
    {
        const auto self = static_cast<clMenuBarButton*>(data);
        const bool inside = event->x >= 0 && event->y >= 0 && event->x < gtk_widget_get_allocated_width(item) &&
                            event->y < gtk_widget_get_allocated_height(item);
        if (self->m_pressed && event->button == GDK_BUTTON_PRIMARY && inside) {
            SendCommand(self);
        }
        self->m_pressed = false;
        return TRUE;
    }

    static void OnDestroy(GtkWidget*, gpointer data) { delete static_cast<clMenuBarButton*>(data); }
};

void clMenuBarButton::Create(wxMenuBar* menu_bar, int command, const wxString& icon, const wxString& label)
{
    if (menu_bar && GTK_IS_MENU_BAR(menu_bar->GetHandle())) {
        // Deletes itself together with the menu bar
        new clMenuBarButton(menu_bar, command, icon, label);
    }
}

clMenuBarButton::clMenuBarButton(wxMenuBar* menu_bar, int command, const wxString& icon, const wxString& label)
    : m_menuBar(menu_bar)
    , m_command(command)
    , m_icon(icon)
{
    GtkWidget* image = gtk_image_new();
    m_image = image;
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, clTheme::Get(clThemeSize::kGap));
    gtk_box_pack_start(GTK_BOX(box), image, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), gtk_label_new(label.utf8_str()), FALSE, FALSE, 0);

    GtkWidget* item = gtk_menu_item_new();
    gtk_container_add(GTK_CONTAINER(item), box);
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_menu_item_set_right_justified(GTK_MENU_ITEM(item), TRUE);
    G_GNUC_END_IGNORE_DEPRECATIONS
    g_signal_connect(item, "activate", G_CALLBACK(Native::OnActivate), this);
    g_signal_connect(item, "button-press-event", G_CALLBACK(Native::OnButtonPress), this);
    g_signal_connect(item, "button-release-event", G_CALLBACK(Native::OnButtonRelease), this);
    g_signal_connect(item, "destroy", G_CALLBACK(Native::OnDestroy), this);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu_bar->GetHandle()), item);
    UpdateIcon();
    gtk_widget_show_all(item);

    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &clMenuBarButton::OnBitmapsUpdated, this);
}

clMenuBarButton::~clMenuBarButton()
{
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &clMenuBarButton::OnBitmapsUpdated, this);
}

void clMenuBarButton::UpdateIcon()
{
    const wxBitmap bitmap = clBitmaps::Get().GetLoader()->LoadBitmap(m_icon);
    if (bitmap.IsOk()) {
        gtk_image_set_from_pixbuf(GTK_IMAGE(m_image), bitmap.GetPixbuf());
    }
}

void clMenuBarButton::OnBitmapsUpdated(clCommandEvent& event)
{
    event.Skip();
    UpdateIcon();
}

#else
void clMenuBarButton::Create(wxMenuBar*, int, const wxString&, const wxString&) {}
#endif
