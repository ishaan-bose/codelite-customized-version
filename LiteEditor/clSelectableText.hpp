#pragma once

// Makes the texts of a window selectable, so that the user can copy them.
// GTK labels can do this by themselves. A Windows label can not, there the right click offers "Copy".

#include <wx/clipbrd.h>
#include <wx/menu.h>
#include <wx/stattext.h>

#ifdef __WXGTK__
#include <gtk/gtk.h>
#endif

/// Do this for all texts inside `window`. Call it again after new texts were made
inline void clMakeTextSelectable(wxWindow* window)
{
    if (auto* label = dynamic_cast<wxStaticText*>(window); label && label->GetName() != "selectable") {
        label->SetName("selectable");
#ifdef __WXGTK__
        if (GTK_IS_LABEL(label->GetHandle())) {
            gtk_label_set_selectable(GTK_LABEL(label->GetHandle()), TRUE);
        }
#else
        label->Bind(wxEVT_CONTEXT_MENU, [label](wxContextMenuEvent&) {
            wxMenu menu;
            menu.Append(wxID_COPY);
            menu.Bind(
                wxEVT_MENU,
                [label](wxCommandEvent&) {
                    if (wxTheClipboard->Open()) {
                        wxTheClipboard->SetData(new wxTextDataObject(label->GetLabelText()));
                        wxTheClipboard->Close();
                    }
                },
                wxID_COPY);
            label->PopupMenu(&menu);
        });
#endif
    }
    for (auto* child : window->GetChildren()) {
        clMakeTextSelectable(child);
    }
}

/// Is a part of this text marked? Then a click on a link was a drag to select it
inline bool clHasSelectedText(wxWindow* label)
{
#ifdef __WXGTK__
    int start = 0;
    int end = 0;
    return GTK_IS_LABEL(label->GetHandle()) &&
           gtk_label_get_selection_bounds(GTK_LABEL(label->GetHandle()), &start, &end);
#else
    wxUnusedVar(label);
    return false;
#endif
}
