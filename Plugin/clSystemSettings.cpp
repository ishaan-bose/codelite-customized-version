#include "clSystemSettings.h"

#include "Theme/clTheme.hpp"
#include "cl_config.h"
#include "codelite_events.h"
#include "drawingutils.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "globals.h"
#include "imanager.h"

#include <optional>
#include <wx/app.h>
#include <wx/button.h>
#include <wx/headerctrl.h>
#include <wx/panel.h>
#include <wx/settings.h>

wxColour clSystemSettings::btn_face;
wxColour clSystemSettings::panel_face;

#ifdef __WXMSW__
#define IS_GTK 0
#elif defined(__WXOSX__)
#define IS_GTK 0
#else
#define IS_GTK 1
#endif

namespace
{
/// keep the initial startup background colour
/// we use this to detect any theme changes done to the system
/// the checks are done in the OnAppActivated event
wxColour startupBackgroundColour;

#ifdef __WXGTK__
double GetLuminance(const wxColour& color)
{
    double r = color.Red();
    double g = color.Green();
    double b = color.Blue();

    double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    return luma;
}
#endif
} // namespace

wxDEFINE_EVENT(wxEVT_SYS_COLOURS_CHANGED, clCommandEvent);

clSystemSettings::clSystemSettings()
{
    EventNotifier::Get()->Bind(wxEVT_CMD_COLOURS_FONTS_UPDATED, &clSystemSettings::OnColoursChanged, this);
    wxTheApp->Bind(wxEVT_SYS_COLOUR_CHANGED, &clSystemSettings::OnSystemColourChanged, this);
    wxTheApp->Bind(wxEVT_ACTIVATE_APP, &clSystemSettings::OnAppActivated, this);

    /// keep the initial background colour
    startupBackgroundColour = wxSystemSettings::GetColour(wxSYS_COLOUR_3DFACE);
}

namespace
{
/// The colour of the colour scheme for a system colour
wxColour GetSchemeColour(int index)
{
    switch (index) {
    case wxSYS_COLOUR_WINDOW:
    case wxSYS_COLOUR_3DFACE: // the same as wxSYS_COLOUR_BTNFACE
    case wxSYS_COLOUR_LISTBOX:
    case wxSYS_COLOUR_APPWORKSPACE:
    case wxSYS_COLOUR_BACKGROUND:
    case wxSYS_COLOUR_TOOLBAR:
    case wxSYS_COLOUR_SCROLLBAR:
        return clTheme::Get(clThemeColour::kPanelBg);
    case wxSYS_COLOUR_MENUBAR:
        return clTheme::Get(clThemeColour::kBarBg);
    case wxSYS_COLOUR_MENU:
    case wxSYS_COLOUR_INFOBK:
        return clTheme::Get(clThemeColour::kPopupBg);
    case wxSYS_COLOUR_HIGHLIGHT:
    case wxSYS_COLOUR_MENUHILIGHT:
        return clTheme::Get(clThemeColour::kSelectionBg);
    case wxSYS_COLOUR_HIGHLIGHTTEXT:
    case wxSYS_COLOUR_LISTBOXHIGHLIGHTTEXT:
        return clTheme::Get(clThemeColour::kSelectionText);
    case wxSYS_COLOUR_HOTLIGHT:
        return clTheme::Get(clThemeColour::kLink);
    case wxSYS_COLOUR_GRAYTEXT:
        return clTheme::Get(clThemeColour::kDimText);
    case wxSYS_COLOUR_3DSHADOW:
    case wxSYS_COLOUR_3DDKSHADOW:
    case wxSYS_COLOUR_3DLIGHT:
    case wxSYS_COLOUR_3DHIGHLIGHT:
    case wxSYS_COLOUR_ACTIVEBORDER:
    case wxSYS_COLOUR_INACTIVEBORDER:
    case wxSYS_COLOUR_WINDOWFRAME:
        return clTheme::Get(clThemeColour::kBorder);
    default:
        return clTheme::Get(clThemeColour::kText);
    }
}
} // namespace

wxColour clSystemSettings::GetColour(int index)
{
    if (clTheme::IsSchemeActive()) {
        return GetSchemeColour(index);
    }
#ifdef __WXOSX__
    return wxSystemSettings::GetColour(static_cast<wxSystemColour>(index));
#else
    bool is_dark = DrawingUtils::IsDark(wxSystemSettings::GetColour(wxSYS_COLOUR_3DFACE));
    wxColour bg_colur = wxSystemSettings::GetColour(wxSYS_COLOUR_3DFACE);
#ifdef __WXGTK__
    if (is_dark) {
        wxColour window_colour = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW);
        wxColour face_colour = wxSystemSettings::GetColour(wxSYS_COLOUR_3DFACE);
        if (GetLuminance(window_colour) < GetLuminance(face_colour)) {
            // window colour is darker than the face colour, use the face colour
            bg_colur = window_colour;
        } else {
            // use button face colour
            bg_colur = face_colour;
        }
    }
#endif
    if (index == wxSYS_COLOUR_TOOLBAR) {
        return GetDefaultPanelColour();
    } else if (index == wxSYS_COLOUR_TOOLBARTEXT) {
        return wxSystemSettings::GetColour(wxSYS_COLOUR_BTNTEXT);
    } else if (index == wxSYS_COLOUR_WINDOW || index == wxSYS_COLOUR_3DFACE) {
        return bg_colur;
    } else if (index == wxSYS_COLOUR_LISTBOX) {
        return GetDefaultPanelColour().ChangeLightness(is_dark ? 110 : 90);
    } else {
        return wxSystemSettings::GetColour((wxSystemColour)index);
    }
#endif
}

void clSystemSettings::OnColoursChanged(clCommandEvent& event)
{
    event.Skip();
    DoColourChangedEvent();
}

clSystemSettings& clSystemSettings::Get()
{
    static clSystemSettings settings;
    return settings;
}

void clSystemSettings::OnSystemColourChanged(wxSysColourChangedEvent& event)
{
    event.Skip();
    clDEBUG() << "system colour changed!" << endl;
    DoColourChangedEvent();
}

void clSystemSettings::DoColourChangedEvent()
{
    // Notify about colours changes. wxWidgets tells every window about the new colours, and each window that does not
    // handle it passes it to the application: that is hundreds of calls. One notification is enough for all of them,
    // and each one makes many windows rebuild their toolbars and styles (a zoom step took seconds on Windows)
    static bool pending = false;
    if (pending) {
        return;
    }
    pending = true;
    EventNotifier::Get()->CallAfter([]() {
        pending = false;
        clCommandEvent evtColoursChanged(wxEVT_SYS_COLOURS_CHANGED);
        EventNotifier::Get()->ProcessEvent(evtColoursChanged);
    });
}

wxColour clSystemSettings::GetDefaultPanelColour()
{
    // The colour scheme comes first. Never remember a colour here: the user can choose another scheme at any time
    if (clTheme::IsSchemeActive()) {
        return clTheme::Get(clThemeColour::kPanelBg);
    }
#if defined(__WXMAC__)
    return GetColour(wxSYS_COLOUR_3DFACE);
#elif defined(__WXMSW__)
    // The background of the dialogs, also in dark mode
    return wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE);
#else
    return GetColour(wxSYS_COLOUR_WINDOW);
#endif
}

void clSystemSettings::OnAppActivated(wxActivateEvent& event)
{
    event.Skip();
    // check for external theme detection
    wxColour currentBgColour = wxSystemSettings::GetColour(wxSYS_COLOUR_3DFACE);
    if (currentBgColour != startupBackgroundColour) {
        /// and update the new background colour
        startupBackgroundColour = currentBgColour;

        /// external theme change detected, fire an event
        DoColourChangedEvent();
    }
}

bool clSystemSettings::IsDark()
{
    if (clTheme::IsSchemeActive()) {
        return clTheme::IsDark();
    }
#if wxCHECK_VERSION(3, 3, 0)
    return GetAppearance().IsDark();
#else
    static const bool isDark = DrawingUtils::IsDark(GetDefaultPanelColour());
    return isDark;
#endif
}
