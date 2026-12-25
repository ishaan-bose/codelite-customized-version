#include "OpenMenus.hpp"

#ifdef __WXGTK__
#include <gtk/gtk.h>

namespace
{
constexpr guint kCheckIntervalMs = 150;

bool g_isWatching = false;
/// Some window managers do not tell which window is active. Then nothing is closed
bool g_wasActive = false;

bool IsThisProgramActive()
{
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    GdkWindow* window = gdk_screen_get_active_window(gdk_screen_get_default());
    G_GNUC_END_IGNORE_DEPRECATIONS
    if (window == nullptr) {
        return false;
    }
    const bool is_own = gdk_window_get_window_type(window) != GDK_WINDOW_FOREIGN;
    g_object_unref(window);
    return is_own;
}

void CloseOpenMenu(GtkWidget* grab)
{
    if (GTK_IS_MENU_SHELL(grab)) {
        // Of a sub-menu, go to the first one: it closes the others
        while (GTK_IS_MENU(grab)) {
            GtkWidget* attached = gtk_menu_get_attach_widget(GTK_MENU(grab));
            GtkWidget* parent = attached ? gtk_widget_get_parent(attached) : nullptr;
            if (parent == nullptr || !GTK_IS_MENU_SHELL(parent)) {
                break;
            }
            grab = parent;
        }
        gtk_menu_shell_cancel(GTK_MENU_SHELL(grab));
        return;
    }
    // The list of a drop-down box is a small window of its own
    GtkWidget* window = gtk_widget_get_toplevel(grab);
    if (GTK_IS_WINDOW(window)) {
        GtkWidget* owner = gtk_window_get_attached_to(GTK_WINDOW(window));
        if (owner && GTK_IS_COMBO_BOX(owner)) {
            gtk_combo_box_popdown(GTK_COMBO_BOX(owner));
        }
    }
}

gboolean OnCheck(gpointer)
{
    GtkWidget* grab = gtk_grab_get_current();
    if (grab == nullptr) {
        g_isWatching = false;
        return G_SOURCE_REMOVE;
    }
    const bool is_active = IsThisProgramActive();
    if (g_wasActive && !is_active) {
        CloseOpenMenu(grab);
    }
    g_wasActive = is_active;
    return G_SOURCE_CONTINUE;
}

/// Something of GTK is shown
gboolean OnShow(GSignalInvocationHint*, guint, const GValue* values, gpointer)
{
    auto* widget = static_cast<GtkWidget*>(g_value_get_object(values));
    const bool is_popup = GTK_IS_MENU(widget) ||
                          (GTK_IS_WINDOW(widget) && gtk_window_get_window_type(GTK_WINDOW(widget)) == GTK_WINDOW_POPUP);
    if (is_popup && !g_isWatching) {
        g_isWatching = true;
        g_wasActive = IsThisProgramActive();
        g_timeout_add(kCheckIntervalMs, OnCheck, nullptr);
    }
    return TRUE; // keep the hook
}
} // namespace
#endif

void CloseMenusWithTheirProgram()
{
#ifdef __WXGTK__
    g_signal_add_emission_hook(g_signal_lookup("show", GTK_TYPE_WIDGET), 0, OnShow, nullptr, nullptr);
#endif
}
