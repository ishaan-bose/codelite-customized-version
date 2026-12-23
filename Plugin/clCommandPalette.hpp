#pragma once

#include "clGotoEntry.h"
#include "codelite_exports.h"

#include <vector>
#include <wx/dialog.h>
#include <wx/weakref.h>

class wxTextCtrl;
class clCommandPaletteList;

/// The Command Palette: a list of all the commands at the top centre of the main window, filtered while the user types.
///
/// It sends wxEVT_GOTO_ANYTHING_SELECTED for the chosen command. Esc, or a click outside, closes it. It is not modal,
/// and it deletes itself.
class WXDLLIMPEXP_SDK clCommandPalette : public wxDialog
{
public:
    struct Entry {
        clGotoEntry entry;
        wxString name;         // "Zoom In"
        wxString path;         // "View > Appearance"
        wxArrayString aliases; // other names that find it
        bool is_recent = false;
        bool is_enabled = true; // a disabled command is dimmed, as in the menu
    };
    using Entries_t = std::vector<Entry>;

    /// Show the palette. `entries` are shown in this order until the user types something
    static void ShowPalette(wxWindow* parent, Entries_t entries);

    ~clCommandPalette() override;

private:
    clCommandPalette(wxWindow* parent, Entries_t entries);

    void Place();
    void ApplyFilter();
    void MoveSelection(int step);
    void RunSelected();
    /// Close the palette, and give the focus back
    void Dismiss();

    void OnCharHook(wxKeyEvent& event);
    void OnActivate(wxActivateEvent& event);
    void OnPaint(wxPaintEvent& event);

    static clCommandPalette* m_instance;

    Entries_t m_entries;
    wxTextCtrl* m_filter = nullptr;
    clCommandPaletteList* m_list = nullptr;
    wxWeakRef<wxWindow> m_oldFocus;
    bool m_wasActive = false;
    bool m_isClosing = false;
};
