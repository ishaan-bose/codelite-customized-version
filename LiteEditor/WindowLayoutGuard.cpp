#include "WindowLayoutGuard.hpp"

#include <wx/window.h>

#ifdef __WXGTK__
#include <cstring>
#include <gtk/gtk.h>

namespace
{
/// Did GTK not give this control the size that wxWidgets wants?
bool IsLayoutMissing(GtkWidget* widget, const wxSize& size)
{
    if (size.x <= 1 || size.y <= 1) {
        return false;
    }

    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);
    if (allocation.x == -1 && allocation.y == -1 && allocation.width == 1 && allocation.height == 1) {
        // it never got a place
        return true;
    }
    // GTK can make a native control larger than asked, so compare only the panels of wxWidgets
    return std::strcmp(G_OBJECT_TYPE_NAME(widget), "wxPizza") == 0 &&
           (allocation.width != size.x || allocation.height != size.y);
}

void RequestLayout(GtkWidget* container)
{
    // Reading the preferred size removes the old mark
    for (GtkWidget* widget = container; widget; widget = gtk_widget_get_parent(widget)) {
        gtk_widget_get_preferred_size(widget, nullptr, nullptr);
    }
    gtk_widget_queue_resize(container);
}
} // namespace
#endif

bool WindowLayoutGuard::Check(wxWindow* root)
{
    m_found_missing = false;
    const bool check_again = CheckChildren(root);
    if (!m_found_missing) {
        m_last_repaired = {nullptr, wxDefaultSize};
    }

    if (!check_again) {
        m_repeat_count = 0;
        return false;
    }
    // do not keep the program busy for a window that is never shown
    constexpr int MAX_REPEAT = 3;
    return ++m_repeat_count <= MAX_REPEAT;
}

bool WindowLayoutGuard::CheckChildren(wxWindow* parent)
{
    bool check_again = false;
#ifdef __WXGTK__
    for (wxWindow* child : parent->GetChildren()) {
        GtkWidget* widget = child->GetHandle();
        if (!widget || child->IsTopLevel() || !child->IsShown()) {
            continue;
        }

        if (!gtk_widget_get_visible(widget)) {
            // wxWidgets shows a new window in idle time
            check_again = true;
            continue;
        }

        GtkWidget* container = gtk_widget_get_parent(widget);
        if (!container || !gtk_widget_get_mapped(widget)) {
            continue;
        }

        const wxSize size = child->GetSize();
        if (IsLayoutMissing(widget, size)) {
            m_found_missing = true;
            if (m_last_repaired != std::pair<void*, wxSize>{widget, size}) {
                m_last_repaired = {widget, size};
                RequestLayout(container);
            }
            // The children get their place together with this one
            continue;
        }
        check_again |= CheckChildren(child);
    }
#else
    wxUnusedVar(parent);
#endif
    return check_again;
}
