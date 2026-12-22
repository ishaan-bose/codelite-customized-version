#pragma once

#include "cl_command_event.h"

#include <wx/event.h>

class wxMenuBar;

/// The "Settings" button at the right end of the menu bar. It does the same as File > Preferences > Settings.
///
/// It is in the menu bar and not in a toolbar, so that it stays visible when the toolbars are hidden. wxWidgets can not
/// place a button there, so this works only on Linux. The other platforms have it in the main toolbar
class MenuBarSettingsButton : public wxEvtHandler
{
public:
    explicit MenuBarSettingsButton(wxMenuBar* menu_bar);
    ~MenuBarSettingsButton() override;

private:
    void OnBitmapsUpdated(clCommandEvent& event);
    void UpdateIcon();

    void* m_image = nullptr; // GtkWidget
};
