#pragma once

#include "codelite_exports.h"

#include <wx/arrstr.h>
#include <wx/colour.h>
#include <wx/event.h>
#include <wx/font.h>
#include <wx/string.h>
#include <wx/window.h>

/// The colours of the program (everything except the text of the code editor). Always ask for a colour by what it is
/// used for, and never write a fixed colour in a control: the user can choose between many colour schemes.
enum class clThemeColour {
    kPanelBg = 0,    // side bars, bottom panel, toolbars, dialogs
    kBarBg,          // menu bar, status bar, the bar with the side bar icons, the bar behind tabs
    kEditorBg,       // the background of the editor area, and of the selected tab
    kInputBg,        // text fields, drop-down lists, check boxes
    kPopupBg,        // menus, completion list, tooltips
    kText,           // normal text
    kDimText,        // less important text (for example descriptions, or tabs that are not selected)
    kDisabledText,   // text of something that can not be used now
    kIcon,           // line icons
    kBorder,         // the 1 px line between two parts of the window
    kInputBorder,    // the line around text fields, buttons and popups
    kAccent,         // the one strong colour: main button, selected tab, focus
    kAccentHover,    // the same, when the mouse is over it
    kAccentText,     // text on kAccent
    kButtonBg,       // a normal button
    kButtonHoverBg,  // a normal button, when the mouse is over it
    kHoverBg,        // a row, a toolbar button or a tab when the mouse is over it
    kPressedBg,      // a toolbar button that is pressed or switched on
    kSelectionBg,    // the selected row
    kSelectionText,  // text of the selected row
    kSelectionDimBg, // the selected row, when another part of the window has the focus
    kMatchBg,        // text that matches a search
    kLink,           // a link
    kError,          // red
    kWarning,        // yellow
    kSuccess,        // green
    kInfo,           // blue
    kCount,
};

/// Sizes in pixels. They follow the zoom of the program
enum class clThemeSize {
    kGap = 0,    // small gap (4)
    kPadding,    // padding inside a control or a row (8)
    kIcon,       // icon (16)
    kButton,     // smallest side of something to click on (24)
    kRow,        // extra height of a row, above the height of its text. Follows the row height setting
    kScrollBar,  // width of a scroll bar (12)
    kRadius,     // rounded corners (3)
    kAccentLine, // the line that marks the selected tab (2)
    kCount,
};

struct WXDLLIMPEXP_SDK clThemeSettings {
    /// `app_scheme` is the name of a colour scheme, or one of these
    static const wxString FOLLOW_SYSTEM; // dark_scheme or light_scheme, like the desktop
    static const wxString DESKTOP;       // the colours of the desktop itself: no colour scheme

    wxString app_scheme;
    wxString dark_scheme;
    wxString light_scheme;
    /// Colours of the code editor. Empty: the same as the program
    wxString editor_scheme;
    /// Zoom of the whole program, in percent
    int zoom = 100;
    bool comfortable_rows = false;
    /// Interface font. Not ok: the font of the desktop
    wxFont ui_font;

    bool operator==(const clThemeSettings& other) const;
};

/// Read only access to the colours and the sizes. Do not keep a copy: read them when you paint
class WXDLLIMPEXP_SDK clTheme
{
public:
    static wxColour Get(clThemeColour colour);
    static int Get(clThemeSize size);
    /// `pixels` with the zoom of the program, and on Windows also with the scaling of the screen. For sizes that are
    /// used as they are: drawing, borders, window sizes
    static int Scale(int pixels);
    /// `pixels` with the zoom only. For sizes that wxWidgets scales for the screen by itself: the size of a bitmap
    /// bundle, the sizes of the dock art and of a toolbar art, and anything given to FromDIP(). Also the zoom in
    /// percent
    static int ScaleDIP(int pixels);
    /// The font of menus, lists and buttons. Use it instead of wxSYS_DEFAULT_GUI_FONT
    static wxFont UIFont();

    /// A font of the code (editor, terminal) after the zoom of the program. Linux and macOS zoom all text by
    /// themselves, so only Windows changes the font
    static wxFont CodeFont(const wxFont& font);
    static bool IsDark();
    /// False when the user chose the colours of the desktop (or on a platform without colour schemes)
    static bool IsSchemeActive();
    /// `percent` of `over` on `under`
    static wxColour Blend(const wxColour& under, const wxColour& over, int percent);
    /// `colour`, made stronger if it can not be read well on `background`
    static wxColour Readable(const wxColour& colour, const wxColour& background);
};

/// Holds the choices of the user and applies them. After a change, the usual events are sent:
/// wxEVT_SYS_COLOURS_CHANGED, wxEVT_BITMAPS_UPDATED (the icons) and wxEVT_CMD_COLOURS_FONTS_UPDATED (the editor)
class WXDLLIMPEXP_SDK clThemeManager : public wxEvtHandler
{
public:
    static clThemeManager& Get();

    /// Call this once, before the first window is created
    void Initialise();

    const clThemeSettings& GetSettings() const { return m_settings; }
    /// Apply and save
    void SetSettings(const clThemeSettings& settings);

    /// All the colour schemes: each can be used for the program and for the code editor
    wxArrayString GetSchemes() const;
    static bool IsDarkScheme(const wxString& name);
    /// Used when nothing is chosen, or when the chosen scheme does not exist any more
    static const wxString DEFAULT_DARK_SCHEME;
    static const wxString DEFAULT_LIGHT_SCHEME;
    /// The scheme that is used now. Empty: the colours of the desktop
    const wxString& GetActiveScheme() const { return m_activeScheme; }
    /// The scheme for the code editor
    wxString GetEditorScheme() const;

    static constexpr int MIN_ZOOM = 80;
    static constexpr int MAX_ZOOM = 200;
    /// `font` with a size that leaves the program usable: a larger one would push the buttons off the screen
    static wxFont LimitFontSize(const wxFont& font);
    /// Compute the sizes in `window` again. After a zoom change this is done for all the windows, but GTK does not give
    /// the new font to a hidden control: call this when it is shown
    static void UpdateSizes(wxWindow* window);
    /// One step up or down. 0: back to 100%
    void Zoom(int direction);
    /// The screen scaling changed (or the window moved to a screen with another one): make icons and sizes anew
    void OnScreenScaleChanged();

    /// Change only the colours of the code editor. The same scheme as the program: they stay together from now on
    void SetEditorScheme(const wxString& name);
    /// Called by ColoursAndFontsManager when it loaded the editor themes: select the right one.
    void SyncEditorScheme();

private:
    clThemeManager() = default;
    ~clThemeManager() override = default;
    void Load();
    void Save() const;
    /// Compute the colours and give them to the native controls
    void ApplyColours();
    void NotifyChanged(bool editor_changed);
    void OnDesktopColoursChanged();

    clThemeSettings m_settings;
    wxString m_activeScheme;
    bool m_initialised = false;
    bool m_migrateEditorScheme = false;
};
