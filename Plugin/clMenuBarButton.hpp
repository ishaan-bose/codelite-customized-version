#pragma once

#include "codelite_exports.h"

#include <wx/event.h>
#include <wx/string.h>

class clCommandEvent;
class wxMenuBar;

/// A button between the menus of the menu bar. A click on it does the same as a menu entry
class WXDLLIMPEXP_SDK clMenuBarButton : public wxEvtHandler
{
public:
    /// `icon` is the name of a standard icon. Does nothing on a platform where the menu bar can not have a button
    /// `position` is the index of the menu that the button comes before
    static void Create(wxMenuBar* menu_bar, size_t position, int command, const wxString& icon, const wxString& label);

private:
    clMenuBarButton(wxMenuBar* menu_bar, size_t position, int command, const wxString& icon, const wxString& label);
    ~clMenuBarButton() override;

    void UpdateIcon();
    void OnBitmapsUpdated(clCommandEvent& event);

    wxMenuBar* m_menuBar = nullptr;
    int m_command = wxID_ANY;
    wxString m_icon;
    void* m_image = nullptr; // GtkImage, owned by the menu bar
    bool m_pressed = false;

    /// The signals of the native control
    struct Native;
};
