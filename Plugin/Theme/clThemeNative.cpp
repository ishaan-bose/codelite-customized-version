#include "Theme/clThemeSchemes.hpp"

#include <optional>
#include <vector>
#include <wx/app.h>
#include <wx/fontutil.h>
#include <wx/settings.h>
#include <wx/toplevel.h>

#ifdef __WXGTK__
// We need this ugly hack to workaround a gtk2-wxGTK name-clash
// See http://trac.wxwidgets.org/ticket/10883
#define GSocket GlibGSocket
#include <gtk/gtk.h>
#undef GSocket
#endif

wxDEFINE_EVENT(wxEVT_DESKTOP_COLOURS_CHANGED, wxCommandEvent);

#if defined(__WXGTK__) && defined(__WXGTK3__)
namespace
{
// Above the theme of the desktop, but below the colours that wxWidgets sets for a single control
constexpr guint CSS_PRIORITY = GTK_STYLE_PROVIDER_PRIORITY_APPLICATION - 50;

GtkCssProvider* css_provider = nullptr;
gboolean desktop_prefers_dark = FALSE;
bool desktop_theme_is_dark = false;
int desktop_dpi = 96 * 1024;
bool dpi_changed = false;
/// The value for GTK while a colour scheme is used. Empty: the desktop decides
std::optional<bool> wanted_dark;

/// wxWidgets writes the choice of the desktop here when it changes, also when the user chose a fixed colour scheme
void OnPreferDarkChanged(GtkSettings* settings, GParamSpec*, gpointer)
{
    gboolean dark = FALSE;
    g_object_get(settings, "gtk-application-prefer-dark-theme", &dark, nullptr);
    if (wanted_dark.has_value() && *wanted_dark != static_cast<bool>(dark)) {
        g_object_set(settings, "gtk-application-prefer-dark-theme", static_cast<gboolean>(*wanted_dark), nullptr);
    }
}

/// The rules for the native controls. `@name` colours are defined in front of it, and `$<number>` is a size in pixels
/// that follows the zoom
const char* CSS_RULES = R"(
* { -gtk-outline-radius: $3px; outline-color: @cl_accent; outline-offset: -$2px; text-shadow: none; -gtk-icon-shadow: none; }
window, window.background, .background, dialog, messagedialog, box.dialog-vbox, stack, viewport {
    background-color: @cl_panel; color: @cl_text; }
window:backdrop, .background:backdrop { background-color: @cl_panel; color: @cl_text; }
label, label:backdrop { color: inherit; }
label:disabled, *:disabled { color: @cl_disabled; }
.dim-label { color: @cl_dim; opacity: 1; }
*:link, button.link, button.link:hover, button.link label { color: @cl_link; background: none; border-color: transparent; }
selection, *:selected, label selection, entry selection, textview text selection,
label selection:focus, entry selection:focus, textview text selection:focus {
    background-color: @cl_selection; color: @cl_selection_text; }

button, button:backdrop, combobox button.combo, combobox button.combo:backdrop {
    background-image: none; background-color: @cl_button; color: @cl_text; border: 1px solid @cl_input_border;
    border-radius: $3px; box-shadow: none; padding: $4px $10px; min-height: $18px; min-width: $16px; }
button:hover, combobox button.combo:hover { background-image: none; background-color: @cl_button_hover; }
button:active, button:checked, button:checked:backdrop {
    background-image: none; background-color: @cl_pressed; box-shadow: none; }
button:focus { border-color: @cl_accent; outline: none; }
button:disabled, button:disabled:backdrop {
    background-image: none; background-color: @cl_panel; color: @cl_disabled; border-color: @cl_border; }
button.default, button.suggested-action, button.default:backdrop, button.suggested-action:backdrop {
    background-image: none; background-color: @cl_accent; color: @cl_accent_text; border-color: @cl_accent; }
button.default:hover, button.suggested-action:hover { background-color: @cl_accent_hover; border-color: @cl_accent_hover; }
button.default:disabled, button.suggested-action:disabled {
    background-color: @cl_panel; color: @cl_disabled; border-color: @cl_border; }
button.flat, toolbar button, toolbar button:backdrop, button.flat:backdrop, button.image-button.flat {
    background-image: none; background-color: transparent; border-color: transparent; box-shadow: none; padding: $4px; }
button.flat:hover, toolbar button:hover { background-color: @cl_hover; border-color: transparent; }
button.flat:active, toolbar button:active, toolbar button:checked { background-color: @cl_pressed; border-color: transparent; }

entry, spinbutton, spinbutton:not(.vertical), entry:backdrop, spinbutton:backdrop, combobox entry {
    background-image: none; background-color: @cl_input; color: @cl_text; caret-color: @cl_text;
    border: 1px solid @cl_input_border; border-radius: $3px; box-shadow: none; min-height: $22px; padding: $1px $6px; }
entry:focus, spinbutton:focus { border-color: @cl_accent; box-shadow: none; }
entry:disabled, spinbutton:disabled { background-color: @cl_panel; color: @cl_disabled; border-color: @cl_border; }
entry image { color: @cl_icon; }
spinbutton entry, spinbutton entry:focus, spinbutton entry:backdrop { border: none; background: none; box-shadow: none; }
spinbutton button, spinbutton button:backdrop { background: none; border: none; box-shadow: none; padding: 0 $4px; color: @cl_icon; }
spinbutton button:hover { background-color: @cl_hover; }
combobox arrow { color: @cl_icon; min-height: $16px; min-width: $16px; }

textview, textview text, textview:backdrop, textview text:backdrop, .view, .view:backdrop, iconview {
    background-color: @cl_input; color: @cl_text; caret-color: @cl_text; }
treeview.view, treeview.view:backdrop { background-color: @cl_panel; color: @cl_text; border-color: @cl_border;
    -GtkTreeView-grid-line-width: 1; }
treeview.view:hover { background-color: @cl_hover; }
treeview.view:selected, treeview.view:selected:focus { background-color: @cl_selection; color: @cl_selection_text; }
treeview.view:selected:backdrop { background-color: @cl_selection_dim; color: @cl_text; }
treeview.view:disabled { color: @cl_disabled; }
treeview.view header button, treeview.view header button:backdrop {
    background-image: none; background-color: @cl_panel; color: @cl_dim; font-weight: normal;
    border: none; border-right: 1px solid @cl_border; border-bottom: 1px solid @cl_border; border-radius: 0; box-shadow: none; }
treeview.view header button:hover { background-color: @cl_hover; color: @cl_text; }
treeview.view.expander { color: @cl_icon; }
treeview.view.progressbar { background-image: none; background-color: @cl_accent; color: @cl_accent_text; }
list, list:backdrop, listbox { background-color: @cl_panel; color: @cl_text; }
list row:hover, row.activatable:hover { background-color: @cl_hover; }
list row:selected { background-color: @cl_selection; color: @cl_selection_text; }

check, radio, check:backdrop, radio:backdrop, treeview.view check, treeview.view radio {
    background-image: none; background-color: @cl_input; color: @cl_accent_text; border: 1px solid @cl_dim;
    box-shadow: none; min-height: $14px; min-width: $14px; -gtk-icon-shadow: none; }
check { border-radius: $3px; }
check:hover, radio:hover { border-color: @cl_accent; }
check:checked, radio:checked, check:indeterminate, check:checked:backdrop, radio:checked:backdrop,
treeview.view check:checked, treeview.view radio:checked {
    background-image: none; background-color: @cl_accent; border-color: @cl_accent; color: @cl_accent_text; }
check:disabled, radio:disabled { background-color: @cl_panel; border-color: @cl_border; color: @cl_disabled; }
switch { background-image: none; background-color: @cl_input; border-color: @cl_input_border; }
switch:checked { background-color: @cl_accent; border-color: @cl_accent; }
switch slider { background-image: none; background-color: @cl_text; border-color: transparent; box-shadow: none; }

menubar, .menubar, menubar:backdrop { background-image: none; background-color: @cl_bar; color: @cl_text; box-shadow: none; border: none; }
menubar > menuitem { padding: $4px $8px; min-height: $16px; color: @cl_text; }
menubar > menuitem:hover, menubar > menuitem:active { background-color: @cl_hover; color: @cl_text; box-shadow: none; border-radius: $3px; }
menubar > menuitem:disabled { color: @cl_disabled; }
menu, .menu, .context-menu, window.popup menu {
    background-image: none; background-color: @cl_popup; color: @cl_text; border: 1px solid @cl_input_border; padding: $4px 0; margin: 0; }
menu menuitem, .menu menuitem, .context-menu menuitem { padding: $4px $8px; min-height: $16px; color: @cl_text; }
menu menuitem:hover, .menu menuitem:hover, .context-menu menuitem:hover, menu menuitem:selected {
    background-image: none; background-color: @cl_selection; color: @cl_selection_text; }
menu menuitem:disabled, menu menuitem:disabled label { color: @cl_disabled; }
menu menuitem accelerator, menu menuitem label.accelerator { color: @cl_dim; }
menu menuitem:hover accelerator { color: @cl_selection_text; }
menu separator, .menu separator { background-color: @cl_border; margin: $4px 0; min-height: 1px; }
menuitem check, menuitem radio, menuitem check:checked, menuitem radio:checked {
    background: none; border: none; color: @cl_text; box-shadow: none; }
menuitem check:disabled, menuitem radio:disabled { background: none; border: none; color: @cl_disabled; }

popover, popover.background, popover:backdrop { background-image: none; background-color: @cl_popup; color: @cl_text; border: 1px solid @cl_input_border; box-shadow: none; }
tooltip, tooltip.background, .tooltip { background-image: none; background-color: @cl_popup; color: @cl_text; border: 1px solid @cl_input_border; border-radius: $3px; box-shadow: none; }
tooltip * { background-color: transparent; color: @cl_text; }

toolbar, .toolbar, toolbar:backdrop, .inline-toolbar, searchbar, actionbar, .action-bar, statusbar {
    background-image: none; background-color: @cl_panel; color: @cl_text; border-color: @cl_border; box-shadow: none; }
toolbar separator { background-color: @cl_border; min-width: 1px; margin: $4px; }
headerbar, .titlebar:not(.csd), headerbar:backdrop {
    background-image: none; background-color: @cl_bar; color: @cl_text; border-color: @cl_border; box-shadow: none; }

notebook, notebook > stack, notebook > stack:not(:only-child), notebook:backdrop > stack:not(:only-child) {
    background-color: @cl_panel; border-color: @cl_border; }
notebook > header, notebook > header:backdrop { background-image: none; background-color: @cl_panel; border-color: @cl_border; box-shadow: none; padding: 0; }
notebook > header tab, notebook > header tab:backdrop { background: none; color: @cl_dim; border-color: transparent; box-shadow: none;
    padding: $5px $10px; min-height: $18px; font-weight: normal; }
notebook > header tab:hover { color: @cl_text; box-shadow: none; }
notebook > header tab:checked { color: @cl_text; box-shadow: inset 0 -$2px @cl_accent; }
notebook > header.top tab:checked { box-shadow: inset 0 -$2px @cl_accent; }

scrollbar, scrollbar:backdrop { background-image: none; background-color: transparent; border: none; }
scrolledwindow scrollbar, scrollbar trough { background-color: @cl_panel; }
scrollbar slider, scrollbar slider:backdrop { background-color: alpha(@cl_text, 0.22); border-radius: $3px; border: $3px solid transparent;
    min-width: $8px; min-height: $8px; }
scrollbar slider:hover { background-color: alpha(@cl_text, 0.38); }
scrollbar slider:active { background-color: alpha(@cl_text, 0.5); }
scrollbar.vertical slider { min-height: $30px; }
scrollbar.horizontal slider { min-width: $30px; }
scrollbar button { background: none; border: none; color: @cl_icon; }
junction, undershoot, overshoot { background: none; border: none; }

progressbar trough, scale trough, levelbar trough { background-image: none; background-color: @cl_input; border: none; box-shadow: none; }
progressbar progress, scale highlight { background-image: none; background-color: @cl_accent; border: none; }
scale slider { background-image: none; background-color: @cl_accent; border-color: @cl_accent; box-shadow: none; }

frame > border, .frame, scrolledwindow.frame, frame > border:backdrop { border-color: @cl_border; box-shadow: none; }
frame > border, frame > border:backdrop { border: none; }
frame > label { font-weight: bold; }
separator, separator:backdrop { background-image: none; background-color: @cl_border; color: @cl_border; }
paned > separator, paned > separator:backdrop { background-image: none; background-color: @cl_border; }
expander arrow, arrow { color: @cl_icon; }
infobar, infobar > revealer > box { background-image: none; background-color: @cl_button; color: @cl_text; border-color: @cl_border; text-shadow: none; }
calendar { background-color: @cl_input; color: @cl_text; border-color: @cl_border; }
calendar.header, calendar.button { background: none; color: @cl_text; border-color: @cl_border; }
placessidebar, .sidebar, .sidebar:backdrop { background-color: @cl_panel; border-color: @cl_border; }
filechooser .path-bar button, .path-bar button { padding: $2px $6px; }
)";

std::string ToCss(const wxColour& colour) { return colour.GetAsString(wxC2S_HTML_SYNTAX).ToStdString(); }

std::string MakeCss(const clThemePalette& palette)
{
    static const std::vector<std::pair<const char*, clThemeColour>> names = {
        {"cl_panel", clThemeColour::kPanelBg},
        {"cl_bar", clThemeColour::kBarBg},
        {"cl_input", clThemeColour::kInputBg},
        {"cl_popup", clThemeColour::kPopupBg},
        {"cl_text", clThemeColour::kText},
        {"cl_dim", clThemeColour::kDimText},
        {"cl_disabled", clThemeColour::kDisabledText},
        {"cl_icon", clThemeColour::kIcon},
        {"cl_border", clThemeColour::kBorder},
        {"cl_input_border", clThemeColour::kInputBorder},
        {"cl_accent", clThemeColour::kAccent},
        {"cl_accent_hover", clThemeColour::kAccentHover},
        {"cl_accent_text", clThemeColour::kAccentText},
        {"cl_button", clThemeColour::kButtonBg},
        {"cl_button_hover", clThemeColour::kButtonHoverBg},
        {"cl_hover", clThemeColour::kHoverBg},
        {"cl_pressed", clThemeColour::kPressedBg},
        {"cl_selection", clThemeColour::kSelectionBg},
        {"cl_selection_text", clThemeColour::kSelectionText},
        {"cl_selection_dim", clThemeColour::kSelectionDimBg},
        {"cl_link", clThemeColour::kLink},
    };

    std::string css;
    for (const auto& [name, id] : names) {
        css += std::string("@define-color ") + name + " " + ToCss(palette[static_cast<size_t>(id)]) + ";\n";
    }

    // Replace the sizes
    const std::string rules = CSS_RULES;
    for (size_t i = 0; i < rules.size(); ++i) {
        if (rules[i] != '$') {
            css += rules[i];
            continue;
        }
        size_t digits = 0;
        const int pixels = std::stoi(rules.substr(i + 1), &digits);
        css += std::to_string(clTheme::Scale(pixels));
        i += digits;
    }
    return css;
}

void OnPortalSignal(
    GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* parameters, gpointer)
{
    const char* name_space = nullptr;
    const char* key = nullptr;
    GVariant* value = nullptr;
    g_variant_get(parameters, "(&s&sv)", &name_space, &key, &value);
    if (g_strcmp0(name_space, "org.freedesktop.appearance") == 0 && g_strcmp0(key, "color-scheme") == 0 &&
        g_variant_is_of_type(value, G_VARIANT_TYPE_UINT32)) {
        desktop_prefers_dark = g_variant_get_uint32(value) == 1;
        desktop_theme_is_dark = false; // the name of the theme was only a guess
        wxCommandEvent event{wxEVT_DESKTOP_COLOURS_CHANGED};
        wxTheApp->QueueEvent(event.Clone());
    }
    g_variant_unref(value);
}
} // namespace

bool clThemeNative::IsSupported() { return true; }

void clThemeNative::Initialise()
{
    GtkSettings* settings = gtk_settings_get_default();
    if (!settings) {
        return;
    }

    // wxWidgets asked the desktop already if it wants dark programs, and wrote the answer here
    gchar* theme_name = nullptr;
    int dpi = -1;
    g_object_get(settings,
                 "gtk-theme-name",
                 &theme_name,
                 "gtk-application-prefer-dark-theme",
                 &desktop_prefers_dark,
                 "gtk-xft-dpi",
                 &dpi,
                 nullptr);
    desktop_theme_is_dark = wxString::FromUTF8(theme_name).Lower().Contains("dark");
    g_free(theme_name);
    if (dpi > 0) {
        desktop_dpi = dpi;
    }

    g_signal_connect(settings, "notify::gtk-application-prefer-dark-theme", G_CALLBACK(OnPreferDarkChanged), nullptr);

    if (GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)) {
        // Never closed: we listen as long as CodeLite runs
        g_dbus_connection_signal_subscribe(bus,
                                           "org.freedesktop.portal.Desktop",
                                           "org.freedesktop.portal.Settings",
                                           "SettingChanged",
                                           "/org/freedesktop/portal/desktop",
                                           "org.freedesktop.appearance",
                                           G_DBUS_SIGNAL_FLAGS_NONE,
                                           OnPortalSignal,
                                           nullptr,
                                           nullptr);
    }
}

bool clThemeNative::IsDesktopDark() { return desktop_prefers_dark || desktop_theme_is_dark; }

wxFont clThemeNative::GetUIFont() { return wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT); }

void clThemeNative::Apply(const clThemePalette* palette, bool dark, const clThemeSettings& theme_settings)
{
    GtkSettings* settings = gtk_settings_get_default();
    GdkScreen* screen = gdk_screen_get_default();
    if (!settings || !screen) {
        return;
    }

    // Text: all the text of the program is measured in points, so a higher resolution makes all of it bigger
    if (theme_settings.zoom != 100 || dpi_changed) {
        dpi_changed = true;
        g_object_set(settings, "gtk-xft-dpi", desktop_dpi * theme_settings.zoom / 100, nullptr);
    }
    if (theme_settings.ui_font.IsOk()) {
        const wxFont& font = theme_settings.ui_font;
        const wxString name = font.GetNativeFontInfo() ? font.GetNativeFontInfo()->ToString() : wxString();
        if (!name.empty()) {
            g_object_set(settings, "gtk-font-name", name.utf8_str().data(), nullptr);
        }
    } else {
        gtk_settings_reset_property(settings, "gtk-font-name");
    }

    wanted_dark = palette ? std::make_optional(dark) : std::nullopt;
    if (palette) {
        // The same base on every desktop, so that the shape of the controls is always the same
        g_object_set(settings,
                     "gtk-theme-name",
                     "Adwaita",
                     "gtk-application-prefer-dark-theme",
                     static_cast<gboolean>(dark),
                     nullptr);
        if (!css_provider) {
            css_provider = gtk_css_provider_new();
        } else {
            gtk_style_context_remove_provider_for_screen(screen, GTK_STYLE_PROVIDER(css_provider));
        }
        GError* error = nullptr;
        if (!gtk_css_provider_load_from_data(css_provider, MakeCss(*palette).c_str(), -1, &error)) {
            g_warning("CodeLite style: %s", error ? error->message : "unknown error");
            g_clear_error(&error);
        }
        gtk_style_context_add_provider_for_screen(screen, GTK_STYLE_PROVIDER(css_provider), CSS_PRIORITY);
    } else {
        if (css_provider) {
            gtk_style_context_remove_provider_for_screen(screen, GTK_STYLE_PROVIDER(css_provider));
            g_clear_object(&css_provider);
        }
        gtk_settings_reset_property(settings, "gtk-theme-name");
        g_object_set(settings, "gtk-application-prefer-dark-theme", desktop_prefers_dark, nullptr);
    }

    // wxWidgets keeps the colours and the font of the theme: these signals make it read them again
    g_object_notify(G_OBJECT(settings), "gtk-theme-name");
    g_object_notify(G_OBJECT(settings), "gtk-font-name");
}

#elif defined(__WXMSW__)

#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <commctrl.h>
#include <cwchar>
#include <optional>
#include <string>
#include <wx/aui/auibar.h>
#include <wx/frame.h>
#include <wx/menu.h>
#include <wx/msw/darkmode.h>
#include <wx/msw/private.h>
#include <wx/pen.h>
#include <wx/window.h>

namespace
{
/// The font after the zoom and the choice of the user. Not ok: the font of the system, and no window is changed
wxFont chosen_font;
bool desktop_was_dark = false;

/// The colours of the native controls while a dark scheme is used. Windows has no such thing for light mode
class SchemeDarkColours : public wxDarkModeSettings
{
public:
    explicit SchemeDarkColours(const clThemePalette& palette)
        : m_palette(palette)
    {
    }

    wxColour GetColour(wxSystemColour index) override
    {
        switch (index) {
        case wxSYS_COLOUR_WINDOW: // also the background of dialogs
        case wxSYS_COLOUR_LISTBOX:
        case wxSYS_COLOUR_APPWORKSPACE:
        case wxSYS_COLOUR_BTNFACE:
            return Get(clThemeColour::kPanelBg);
        case wxSYS_COLOUR_WINDOWTEXT:
        case wxSYS_COLOUR_BTNTEXT:
        case wxSYS_COLOUR_LISTBOXTEXT:
        case wxSYS_COLOUR_MENUTEXT:
        case wxSYS_COLOUR_CAPTIONTEXT:
        case wxSYS_COLOUR_INFOTEXT:
            return Get(clThemeColour::kText);
        case wxSYS_COLOUR_HIGHLIGHT:
        case wxSYS_COLOUR_LISTBOXHIGHLIGHT:
            return Get(clThemeColour::kSelectionBg);
        case wxSYS_COLOUR_HIGHLIGHTTEXT:
        case wxSYS_COLOUR_LISTBOXHIGHLIGHTTEXT:
            return Get(clThemeColour::kSelectionText);
        case wxSYS_COLOUR_MENU:
        case wxSYS_COLOUR_INFOBK:
            return Get(clThemeColour::kPopupBg);
        case wxSYS_COLOUR_MENUBAR:
            return Get(clThemeColour::kBarBg);
        case wxSYS_COLOUR_HOTLIGHT:
            return Get(clThemeColour::kLink);
        case wxSYS_COLOUR_SCROLLBAR:
            return Get(clThemeColour::kButtonBg);
        case wxSYS_COLOUR_GRIDLINES:
        case wxSYS_COLOUR_3DLIGHT:
        case wxSYS_COLOUR_BTNHIGHLIGHT:
            return Get(clThemeColour::kBorder);
        default:
            return wxDarkModeSettings::GetColour(index);
        }
    }

    wxColour GetMenuColour(wxMenuColour which) override
    {
        switch (which) {
        case wxMenuColour::StandardFg:
            return Get(clThemeColour::kText);
        case wxMenuColour::StandardBg:
            return Get(clThemeColour::kBarBg);
        case wxMenuColour::DisabledFg:
            return Get(clThemeColour::kDisabledText);
        case wxMenuColour::HotBg:
            return Get(clThemeColour::kHoverBg);
        }
        return wxDarkModeSettings::GetMenuColour(which);
    }

    wxPen GetBorderPen() override { return wxPen(Get(clThemeColour::kInputBorder)); }

private:
    wxColour Get(clThemeColour colour) const { return m_palette[static_cast<size_t>(colour)]; }
    clThemePalette m_palette;
};

/// Give `window` the chosen font, when it still has the font that all windows had
void ReplaceFont(wxWindow* window, const wxFont& old_font, const wxFont& new_font)
{
    for (wxWindow* child : window->GetChildren()) {
        // Dialogs are also in wxTopLevelWindows
        if (!child->IsTopLevel()) {
            ReplaceFont(child, old_font, new_font);
        }
    }
    const wxFont font = window->GetFont();
    if (font == old_font) {
        window->SetFont(new_font);
    } else if (font.GetFaceName() == old_font.GetFaceName()) {
        // A font that was made from it, like a bold heading: keep its style and give it the new zoom
        wxFont scaled = font;
        scaled.SetFractionalPointSize(font.GetFractionalPointSize() * new_font.GetFractionalPointSize() /
                                      old_font.GetFractionalPointSize());
        window->SetFont(scaled);
    }
}

/// Give the entries of a menu the chosen font when the menu is opened: Windows itself always uses the font of the
/// system in menus, whatever the zoom is. The names in the menu bar itself: see MenuBarProc(). The submenus are
/// done at the same time: Windows does not tell wxWidgets when a submenu of a right-click menu opens
void UpdateMenuFont(wxMenu* menu)
{
    // wxMenu::Remove() counts wrong in a right-click menu with a title
    const bool has_title = !menu->GetMenuBar() && !menu->GetTitle().empty();
    const size_t count = menu->GetMenuItemCount();
    for (size_t position = 0; position < count; ++position) {
        wxMenuItem* item = menu->FindItemByPosition(position);
        if (item->GetSubMenu()) {
            UpdateMenuFont(item->GetSubMenu());
        }
        const bool has_font = item->GetFont().IsOk();
        const bool wrong = chosen_font.IsOk() ? !has_font || item->GetFont() != chosen_font : has_font;
        if (has_title || item->IsSeparator() || !wrong) {
            continue;
        }
        const bool checked = item->IsCheckable() && item->IsChecked();
        const bool enabled = item->IsEnabled();
        item->SetFont(chosen_font);
        // Windows only measures and draws an entry in a new way when it is added: take it out and add it again
        menu->Insert(position, menu->Remove(item));
        item->Enable(enabled);
        if (checked) {
            item->Check(true);
        }
    }
}

/// The colours of the menus that CodeLite draws itself, while a dark scheme is used
std::optional<clThemePalette> dark_palette;

COLORREF MenuColour(clThemeColour colour) { return (*dark_palette)[static_cast<size_t>(colour)].GetPixel(); }

// Windows draws the names in the menu bar with the font of the system, whatever the zoom is. It asks the window how big
// each one is and lets the window draw it, with messages that it does not document. The layout of their data is the one
// that wxWidgets (src/msw/darkmode.cpp) and https://github.com/adzm/win32-custom-menubar-aero-theme use
constexpr UINT WM_UAH_DRAW_ITEM = 0x0092;
constexpr UINT WM_UAH_MEASURE_ITEM = 0x0094;

struct UahMenu {
    HMENU menu;
    HDC dc;
    DWORD flags;
};
struct UahMenuItem {
    int position;
    DWORD item_metrics[8];
    DWORD popup_widths[4];
    DWORD update_max_widths : 2;
};
struct UahDrawItem {
    DRAWITEMSTRUCT dis;
    UahMenu menu;
    UahMenuItem item;
};
struct UahMeasureItem {
    MEASUREITEMSTRUCT mis;
    UahMenu menu;
    UahMenuItem item;
};

std::wstring MenuBarName(HMENU menu, int position)
{
    wchar_t text[128] = {};
    ::GetMenuStringW(menu, position, text, WXSIZEOF(text), MF_BYPOSITION);
    return text;
}

SIZE TextSize(HWND hwnd, HFONT font, const std::wstring& text)
{
    HDC dc = ::GetDC(hwnd);
    const HGDIOBJ old = ::SelectObject(dc, font);
    RECT rect{};
    ::DrawTextW(dc, text.c_str(), -1, &rect, DT_SINGLELINE | DT_CALCRECT);
    ::SelectObject(dc, old);
    ::ReleaseDC(hwnd, dc);
    return {rect.right, rect.bottom};
}

void DrawMenuBarName(const UahDrawItem& draw)
{
    const UINT state = draw.dis.itemState;
    const bool hot = (state & (ODS_HOTLIGHT | ODS_SELECTED)) != 0;
    const bool disabled = (state & (ODS_GRAYED | ODS_INACTIVE)) != 0;
    const COLORREF background = dark_palette ? MenuColour(hot ? clThemeColour::kHoverBg : clThemeColour::kBarBg)
                                             : ::GetSysColor(hot ? COLOR_MENUHILIGHT : COLOR_MENUBAR);
    const COLORREF text = dark_palette ? MenuColour(disabled ? clThemeColour::kDisabledText : clThemeColour::kText)
                                       : ::GetSysColor(disabled ? COLOR_GRAYTEXT
                                                       : hot    ? COLOR_HIGHLIGHTTEXT
                                                                : COLOR_MENUTEXT);
    HDC dc = draw.menu.dc;
    RECT rect = draw.dis.rcItem;
    const HBRUSH brush = ::CreateSolidBrush(background);
    ::FillRect(dc, &rect, brush);
    ::DeleteObject(brush);

    const std::wstring name = MenuBarName(draw.menu.menu, draw.item.position);
    const HGDIOBJ old = ::SelectObject(dc, GetHfontOf(chosen_font));
    const int mode = ::SetBkMode(dc, TRANSPARENT);
    const COLORREF old_text = ::SetTextColor(dc, text);
    ::DrawTextW(dc,
                name.c_str(),
                -1,
                &rect,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE | ((state & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));
    ::SetTextColor(dc, old_text);
    ::SetBkMode(dc, mode);
    ::SelectObject(dc, old);
}

LRESULT CALLBACK MenuBarProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR)
{
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, MenuBarProc, 1);
    } else if (chosen_font.IsOk() && message == WM_UAH_DRAW_ITEM) {
        const auto& draw = *reinterpret_cast<const UahDrawItem*>(lparam);
        if (draw.menu.menu == ::GetMenu(hwnd)) {
            DrawMenuBarName(draw);
            return TRUE;
        }
    } else if (chosen_font.IsOk() && message == WM_UAH_MEASURE_ITEM) {
        const LRESULT result = ::DefSubclassProc(hwnd, message, wparam, lparam);
        auto& measure = *reinterpret_cast<UahMeasureItem*>(lparam);
        if (measure.menu.menu == ::GetMenu(hwnd)) {
            NONCLIENTMETRICSW metrics{};
            metrics.cbSize = sizeof(metrics);
            ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
            const HFONT system_font = ::CreateFontIndirectW(&metrics.lfMenuFont);
            const std::wstring name = MenuBarName(measure.menu.menu, measure.item.position);
            const SIZE wanted = TextSize(hwnd, GetHfontOf(chosen_font), name);
            const SIZE normal = TextSize(hwnd, system_font, name);
            ::DeleteObject(system_font);
            measure.mis.itemWidth = std::max<int>(1, measure.mis.itemWidth + wanted.cx - normal.cx);
            measure.mis.itemHeight = std::max<int>(measure.mis.itemHeight, wanted.cy + 4);
        }
        return result;
    }
    return ::DefSubclassProc(hwnd, message, wparam, lparam);
}

/// Make the names in the menu bar of `window` follow the chosen font. Safe to call again
void UpdateMenuBar(wxWindow* window)
{
    auto* frame = dynamic_cast<wxFrame*>(window);
    if (!frame || !frame->GetMenuBar()) {
        return;
    }
    const HWND hwnd = GetHwndOf(frame);
    ::SetWindowSubclass(hwnd, MenuBarProc, 1, 0);
    // Windows remembers the size of each name until the name is set: set each one to what it is already
    if (const HMENU menu = ::GetMenu(hwnd)) {
        for (int position = 0; position < ::GetMenuItemCount(menu); ++position) {
            std::wstring name = MenuBarName(menu, position);
            MENUITEMINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = MIIM_STRING;
            info.dwTypeData = name.data();
            ::SetMenuItemInfoW(menu, position, TRUE, &info);
        }
        ::DrawMenuBar(hwnd);
    }
}

/// A menu with entries that the program draws (the zoom does that) gets the old border of Windows: white. Paint it in
/// the colours of the scheme
void DrawMenuBorder(HWND hwnd, HDC dc)
{
    RECT window_rect{};
    RECT client{};
    ::GetWindowRect(hwnd, &window_rect);
    ::GetClientRect(hwnd, &client);
    POINT origin{0, 0};
    ::ClientToScreen(hwnd, &origin);
    ::OffsetRect(&client, origin.x - window_rect.left, origin.y - window_rect.top);
    ::OffsetRect(&window_rect, -window_rect.left, -window_rect.top);

    const int saved = ::SaveDC(dc);
    ::ExcludeClipRect(dc, client.left, client.top, client.right, client.bottom);
    const HBRUSH background = ::CreateSolidBrush(MenuColour(clThemeColour::kBarBg));
    const HBRUSH border = ::CreateSolidBrush(MenuColour(clThemeColour::kBorder));
    ::FillRect(dc, &window_rect, background);
    ::FrameRect(dc, &window_rect, border);
    ::DeleteObject(background);
    ::DeleteObject(border);
    ::RestoreDC(dc, saved);
}

LRESULT CALLBACK PopupMenuProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR)
{
    if (message == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, PopupMenuProc, 1);
        return ::DefSubclassProc(hwnd, message, wparam, lparam);
    }
    const LRESULT result = ::DefSubclassProc(hwnd, message, wparam, lparam);
    if (dark_palette && chosen_font.IsOk()) {
        if (message == WM_NCPAINT) {
            HDC dc = ::GetWindowDC(hwnd);
            DrawMenuBorder(hwnd, dc);
            ::ReleaseDC(hwnd, dc);
        } else if (message == WM_PRINT && (lparam & PRF_NONCLIENT)) {
            DrawMenuBorder(hwnd, reinterpret_cast<HDC>(wparam));
        }
    }
    return result;
}

/// Windows does not tell which window a menu is in: watch for new windows of the menu class
LRESULT CALLBACK NewWindowHook(int code, WPARAM wparam, LPARAM lparam)
{
    if (code == HCBT_CREATEWND) {
        const HWND hwnd = reinterpret_cast<HWND>(wparam);
        wchar_t name[16] = {};
        ::GetClassNameW(hwnd, name, WXSIZEOF(name));
        if (wcscmp(name, L"#32768") == 0) {
            ::SetWindowSubclass(hwnd, PopupMenuProc, 1, 0);
        }
    }
    return ::CallNextHookEx(nullptr, code, wparam, lparam);
}

/// To reach MSWSetDarkOrLightMode(), which is protected
struct ThemeAccess : wxWindow {
    static void Update(wxWindow* window) { (window->*&ThemeAccess::MSWSetDarkOrLightMode)(); }
};

/// The native controls and scroll bars take the dark or light look when they are created. Give the open windows the
/// new look: wxWidgets only does it for the main window, and not after every change
void UpdateNativeLook(wxWindow* window)
{
    for (wxWindow* child : window->GetChildren()) {
        // Dialogs are also in wxTopLevelWindows
        if (!child->IsTopLevel()) {
            UpdateNativeLook(child);
        }
    }
    ThemeAccess::Update(window);
}

/// Windows created later get the chosen font too. A font that is set after the creation still wins
class FontFilter : public wxEventFilter
{
public:
    int FilterEvent(wxEvent& event) override
    {
        if (event.GetEventType() == wxEVT_ACTIVATE && chosen_font.IsOk()) {
            // The main window got its menu bar after it was created
            auto* frame = dynamic_cast<wxFrame*>(event.GetEventObject());
            DWORD_PTR data = 0;
            if (frame && !::GetWindowSubclass(GetHwndOf(frame), MenuBarProc, 1, &data)) {
                UpdateMenuBar(frame);
            }
        } else if (event.GetEventType() == wxEVT_MENU_OPEN) {
            if (wxMenu* menu = static_cast<wxMenuEvent&>(event).GetMenu()) {
                UpdateMenuFont(menu);
            }
        } else if (event.GetEventType() == wxEVT_CREATE && chosen_font.IsOk()) {
            auto window = dynamic_cast<wxWindow*>(event.GetEventObject());
            // A parent with a font of its own gives it to its children
            const wxWindow* parent = window ? window->GetParent() : nullptr;
            // A toolbar takes a font of its own, also for the controls in it: they need the chosen one too
            if (window && (!parent || window->IsTopLevel() || parent->GetFont() == chosen_font ||
                           dynamic_cast<const wxAuiToolBar*>(parent))) {
                window->SetFont(chosen_font);
            }
        }
        return Event_Skip;
    }
};
} // namespace

bool clThemeNative::IsSupported() { return true; }

void clThemeNative::Initialise()
{
    // Never deleted: it is used until the program ends
    wxEvtHandler::AddFilter(new FontFilter());
    ::SetWindowsHookExW(WH_CBT, NewWindowHook, nullptr, ::GetCurrentThreadId());
    desktop_was_dark = IsDesktopDark();
    // Windows does not tell wxWidgets when the user changes between dark and light: look when the user comes back
    wxTheApp->Bind(wxEVT_ACTIVATE_APP, [](wxActivateEvent& event) {
        event.Skip();
        if (event.GetActive() && desktop_was_dark != IsDesktopDark()) {
            desktop_was_dark = !desktop_was_dark;
            wxCommandEvent changed{wxEVT_DESKTOP_COLOURS_CHANGED};
            wxTheApp->QueueEvent(changed.Clone());
        }
    });
}

bool clThemeNative::IsDesktopDark() { return wxSystemSettings::GetAppearance().AreAppsDark(); }

wxFont clThemeNative::GetUIFont()
{
    return chosen_font.IsOk() ? chosen_font : wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
}

void clThemeNative::Apply(const clThemePalette* palette, bool dark, const clThemeSettings& theme_settings)
{
    const wxFont old_font = GetUIFont();
    chosen_font = wxNullFont;
    if (theme_settings.zoom != 100 || theme_settings.ui_font.IsOk()) {
        chosen_font = theme_settings.ui_font.IsOk() ? theme_settings.ui_font : GetUIFont();
        chosen_font.SetFractionalPointSize(chosen_font.GetFractionalPointSize() * theme_settings.zoom / 100.0);
    }
    if (const wxFont new_font = GetUIFont(); new_font != old_font) {
        for (wxWindow* window : wxTopLevelWindows) {
            ReplaceFont(window, old_font, new_font);
        }
    }

    dark_palette = palette && dark ? std::make_optional(*palette) : std::nullopt;

    // The first call is at the start of the program. Later, say it when a restart is needed
    static bool first = true;
    static bool started_dark = false;
    if (first) {
        first = false;
        started_dark = palette && dark;
    } else if (started_dark != (palette && dark) && clGetManager()) {
        clGetManager()->SetStatusMessage(_("Restart CodeLite to finish the change between dark and light."), 10);
    }

    // The native controls take the dark or light look when they are created: after a change between dark and light,
    // the open windows are only complete after a restart
    if (palette && dark) {
        wxTheApp->MSWEnableDarkMode(wxApp::DarkMode_Always, new SchemeDarkColours(*palette));
    } else {
        wxTheApp->SetAppearance(palette ? wxApp::Appearance::Light : wxApp::Appearance::System);
    }

    // After a change between dark and light (not at the start: then there are no windows yet)
    static bool was_dark = false;
    const bool is_dark = palette ? dark : IsDesktopDark();
    if (is_dark != was_dark) {
        for (wxWindow* window : wxTopLevelWindows) {
            UpdateNativeLook(window);
            // The frame too: it holds the scroll bars of many controls
            ::RedrawWindow(
                GetHwndOf(window), nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        }
    }
    was_dark = is_dark;

    // Last, with the new colours and font
    for (wxWindow* window : wxTopLevelWindows) {
        UpdateMenuBar(window);
    }
}

#else

// macOS: the colours come from the system, only dark or light can be chosen (wxApp::SetAppearance)
bool clThemeNative::IsSupported() { return false; }
void clThemeNative::Initialise() {}
bool clThemeNative::IsDesktopDark() { return wxSystemSettings::GetAppearance().IsSystemDark(); }
wxFont clThemeNative::GetUIFont() { return wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT); }
void clThemeNative::Apply(const clThemePalette*, bool, const clThemeSettings&) {}
#endif
