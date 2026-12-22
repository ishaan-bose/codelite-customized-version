#include "Keyboard/clMenuShortcutText.hpp"

#ifdef __WXGTK3__
// We need this ugly hack to workaround a gtk2-wxGTK name-clash
// See http://trac.wxwidgets.org/ticket/10883
#define GSocket GlibGSocket
#include <gtk/gtk.h>
#undef GSocket

namespace
{
constexpr const char* TEXT_KEY = "codelite-shortcut";
constexpr int GAP = 24;

/// The label is a child of the menu item, or it is in a box together with the icon
GtkWidget* FindLabel(GtkWidget* widget)
{
    if (GTK_IS_ACCEL_LABEL(widget)) {
        return widget;
    }
    GtkWidget* label = nullptr;
    if (GTK_IS_CONTAINER(widget)) {
        GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
        for (GList* child = children; child && !label; child = child->next) {
            label = FindLabel(GTK_WIDGET(child->data));
        }
        g_list_free(children);
    }
    return label;
}

extern "C" gboolean clOnDrawMenuShortcut(GtkWidget* widget, cairo_t* cr, gpointer WXUNUSED(data))
{
    const auto text = static_cast<const char*>(g_object_get_data(G_OBJECT(widget), TEXT_KEY));
    GtkWidget* label = FindLabel(widget);
    if (!text || !*text || !label) {
        return FALSE;
    }

    PangoLayout* layout = gtk_widget_create_pango_layout(widget, text);
    int width = 0;
    int height = 0;
    pango_layout_get_pixel_size(layout, &width, &height);

    // The margin of the label is the place of the shortcut
    GtkAllocation area;
    GtkAllocation item_area;
    gtk_widget_get_allocation(label, &area);
    gtk_widget_get_allocation(widget, &item_area);
    const int x = area.x - item_area.x + area.width + gtk_widget_get_margin_end(label) - width;
    const int y = (item_area.height - height) / 2;

    GtkStyleContext* context = gtk_widget_get_style_context(widget);
    GdkRGBA colour;
    gtk_style_context_get_color(context, gtk_style_context_get_state(context), &colour);
    colour.alpha *= 0.7;
    gdk_cairo_set_source_rgba(cr, &colour);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    return FALSE;
}
} // namespace

void clMenuShortcutText::Set(wxMenuItem* item, const wxString& text)
{
    GtkWidget* widget = item->GetMenuItem();
    GtkWidget* label = widget ? FindLabel(widget) : nullptr;
    if (!label) {
        return;
    }

    // Hide the text of GTK. The accelerator belongs to the menu item, not to the label: it still works
    gtk_accel_label_set_accel_widget(GTK_ACCEL_LABEL(label), nullptr);

    if (!g_object_get_data(G_OBJECT(widget), TEXT_KEY)) {
        if (text.empty()) {
            return;
        }
        g_signal_connect_after(widget, "draw", G_CALLBACK(clOnDrawMenuShortcut), nullptr);
    }
    g_object_set_data_full(G_OBJECT(widget), TEXT_KEY, g_strdup(text.utf8_str()), g_free);

    int width = 0;
    if (!text.empty()) {
        PangoLayout* layout = gtk_widget_create_pango_layout(widget, text.utf8_str());
        pango_layout_get_pixel_size(layout, &width, nullptr);
        g_object_unref(layout);
        width += GAP;
    }
    gtk_widget_set_margin_end(label, width);
    gtk_widget_queue_draw(widget);
}
#else
void clMenuShortcutText::Set(wxMenuItem* item, const wxString& text)
{
    wxUnusedVar(item);
    wxUnusedVar(text);
}
#endif
