#pragma once

#include "cl_command_event.h"

#include <map>
#include <wx/event.h>

/// Adds each option of the "Settings" window to the Command Palette, as "Settings > Page > Option". Choosing one opens
/// the window at this option
class PaletteSettings : public wxEvtHandler
{
public:
    PaletteSettings();
    ~PaletteSettings() override;

private:
    struct Option {
        wxString page;
        wxString label;
    };

    void OnPaletteShowing(clGotoEvent& event);
    void OnPaletteSelected(clGotoEvent& event);
    void LoadOptions();

    std::map<wxString, Option> m_options; // the key is the text in the palette
};
