#include "Theme/clTheme.hpp"

#include "ColoursAndFontsManager.h"
#include "Theme/clDialogStyle.hpp"
#include "Theme/clThemeSchemes.hpp"
#include "Theme/clUICheck.hpp"
#include "aui/clAuiToolBarArt.h"
#include "bitmap_loader.h"
#include "clSystemSettings.h"
#include "cl_config.h"
#include "codelite_events.h"
#include "drawingutils.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "globals.h"

#include <algorithm>
#include <map>
#include <optional>
#include <typeinfo>
#include <wx/app.h>
#include <wx/aui/auibar.h>
#include <wx/dataview.h>
#include <wx/eventfilter.h>
#include <wx/settings.h>
#include <wx/stopwatch.h>
#include <wx/timer.h>
#include <wx/toplevel.h>
#include <wx/utils.h>
#include <wx/weakref.h>
#include <wx/window.h>

const wxString clThemeSettings::FOLLOW_SYSTEM = "<follow system>";
const wxString clThemeSettings::DESKTOP = "<desktop>";
const wxString clThemeManager::DEFAULT_DARK_SCHEME = "VS Code Dark";
const wxString clThemeManager::DEFAULT_LIGHT_SCHEME = "VS Code Light";

namespace
{
const wxString KEY_APP_SCHEME = "theme/app_scheme";
const wxString KEY_DARK_SCHEME = "theme/dark_scheme";
const wxString KEY_LIGHT_SCHEME = "theme/light_scheme";
const wxString KEY_EDITOR_SCHEME = "theme/editor_scheme";
const wxString KEY_ZOOM = "theme/zoom";
const wxString KEY_COMFORTABLE_ROWS = "theme/comfortable_rows";
const wxString KEY_UI_FONT = "theme/ui_font";
const wxString KEY_USER_SCHEME = "theme/user_scheme/"; // + dark or light
const wxString KEY_APPEARANCE = "CodeLiteAppearance";  // the setting before there were schemes. 1: dark, 2: light

// The themes that CodeLite chose by itself before
const wxArrayString OLD_DEFAULT_THEMES = {"Atom One-Dark", "Atom One Light"};

const std::vector<int> ZOOM_STEPS = {80, 90, 100, 110, 125, 150, 175, 200};

clThemePalette active_palette;
std::optional<clThemePalette> desktop_palette; // computed when it is needed
clThemePalette previous_palette;               // before the last change
bool palette_active = false;
bool palette_dark = false;
int active_zoom = 100;
bool comfortable = false;

/// An editor theme that is not one of ours (the user imported it): make a scheme from its colours. The editor themes
/// are loaded after the first window is shown, so the colours of the scheme in use are also kept in the settings
std::optional<clThemeScheme> FindUserScheme(const wxString& name)
{
    auto& manager = ColoursAndFontsManager::Get();
    if (manager.GetAvailableThemesForLexer("text").Index(name) != wxNOT_FOUND) {
        const auto lexer = manager.GetLexer("c++", name);
        clThemeScheme scheme;
        scheme.name = name;
        scheme.editor_bg = lexer->GetProperty(0).GetBgColour();
        scheme.text = lexer->GetProperty(wxSTC_C_IDENTIFIER).GetFgColour();
        scheme.accent = lexer->GetProperty(wxSTC_C_WORD).GetFgColour();
        if (scheme.editor_bg.IsOk() && scheme.text.IsOk() && scheme.accent.IsOk()) {
            return scheme;
        }
        return std::nullopt;
    }

    const wxArrayString saved = clConfig::Get().Read(KEY_USER_SCHEME + name, wxArrayString());
    if (saved.size() != 3) {
        return std::nullopt;
    }
    clThemeScheme scheme;
    scheme.name = name;
    scheme.editor_bg = wxColour(saved[0]);
    scheme.text = wxColour(saved[1]);
    scheme.accent = wxColour(saved[2]);
    return scheme;
}

std::optional<clThemeScheme> FindScheme(const wxString& name)
{
    auto scheme = clThemeSchemes::FindBuiltin(name);
    return scheme.has_value() ? scheme : FindUserScheme(name);
}

/// Remember the colours of an editor theme that is not one of ours: see FindUserScheme()
void SaveUserScheme(const clThemeScheme& scheme)
{
    if (clThemeSchemes::FindBuiltin(scheme.name).has_value()) {
        return;
    }
    wxArrayString colours;
    for (const wxColour& colour : {scheme.editor_bg, scheme.text, scheme.accent}) {
        colours.Add(colour.GetAsString(wxC2S_HTML_SYNTAX));
    }
    clConfig::Get().Write(KEY_USER_SCHEME + scheme.name, colours);
}

/// The colours of the desktop, for clTheme::Get()
clThemePalette DesktopPalette()
{
    const auto system = [](wxSystemColour colour) { return wxSystemSettings::GetColour(colour); };
    const wxColour panel = clSystemSettings::GetDefaultPanelColour();
    clThemeScheme scheme;
    scheme.editor_bg = system(wxSYS_COLOUR_WINDOW);
    scheme.panel_bg = panel;
    scheme.text = system(wxSYS_COLOUR_WINDOWTEXT);
    scheme.accent = system(wxSYS_COLOUR_HIGHLIGHT);
    scheme.selection = system(wxSYS_COLOUR_HIGHLIGHT);
    clThemePalette palette = clThemeSchemes::MakePalette(scheme);
    palette[static_cast<size_t>(clThemeColour::kText)] = scheme.text;
    palette[static_cast<size_t>(clThemeColour::kSelectionText)] = system(wxSYS_COLOUR_HIGHLIGHTTEXT);
    return palette;
}

/// Most toolbars have a copy of their icons: remember which icon each tool has, and give it the new one later
struct ToolIcon {
    wxAuiToolBar* toolbar;
    int id;
    wxString name;
};

/// The children that belong to this window. The dialogs and popups are also in wxTopLevelWindows: with them, each of
/// them would be changed two times, and the second time with a wrong result
std::vector<wxWindow*> GetInnerWindows(const wxWindow* window)
{
    std::vector<wxWindow*> result;
    for (wxWindow* child : window->GetChildren()) {
        if (!child->IsTopLevel()) {
            result.push_back(child);
        }
    }
    return result;
}

void FindToolIcons(wxWindow* window, std::vector<ToolIcon>& icons)
{
    if (auto* toolbar = dynamic_cast<wxAuiToolBar*>(window)) {
        for (size_t i = 0; i < toolbar->GetToolCount(); ++i) {
            const wxAuiToolBarItem* tool = toolbar->FindToolByIndex(static_cast<int>(i));
            const wxBitmapBundle bundle = tool ? tool->GetBitmapBundle() : wxBitmapBundle();
            if (!bundle.IsOk()) {
                continue;
            }
            const wxString name = clBitmaps::Get().FindName(bundle.GetBitmap(wxDefaultSize));
            if (!name.empty()) {
                icons.push_back({toolbar, tool->GetId(), name});
            }
        }
    }
    for (wxWindow* child : GetInnerWindows(window)) {
        FindToolIcons(child, icons);
    }
}

/// What the colours of a window are used for. In some schemes several of them are the same colour (high contrast: the
/// panels, the editor and the text fields are black), and then only this tells which one it is
struct ColourRoles {
    std::optional<clThemeColour> background;
    std::optional<clThemeColour> foreground;
};
std::map<wxWindow*, ColourRoles> colour_roles;

/// Find what `colour` is used for, and remember it in `role`
wxColour FindNewColour(const wxColour& colour, std::optional<clThemeColour>& role)
{
    const auto previous = [](clThemeColour id) { return previous_palette[static_cast<size_t>(id)]; };
    if (!role.has_value() || previous(*role) != colour) {
        const auto where = std::find(previous_palette.begin(), previous_palette.end(), colour);
        if (where == previous_palette.end()) {
            role.reset();
            return {};
        }
        role = static_cast<clThemeColour>(std::distance(previous_palette.begin(), where));
    }
    return clTheme::Get(*role);
}

/// Many panels copied a colour when they were created. Give them the new colour that has the same meaning
void UpdateColours(wxWindow* window)
{
    for (wxWindow* child : GetInnerWindows(window)) {
        UpdateColours(child);
    }
    // Lists with striped rows keep the colour of the stripes that they got when they were made
    auto* list = dynamic_cast<wxDataViewCtrl*>(window);
    const bool striped = list && list->HasFlag(wxDV_ROW_LINES);
    if (!window->UseBgCol() && !window->UseForegroundColour()) {
        if (striped) {
            ::AdjustDataViewAlternateColour(list);
        }
        return;
    }
    if (colour_roles.count(window) == 0) {
        window->Bind(wxEVT_DESTROY, [window](wxWindowDestroyEvent& event) {
            event.Skip();
            if (event.GetEventObject() == window) {
                colour_roles.erase(window);
            }
        });
    }
    ColourRoles& roles = colour_roles[window];
    if (window->UseBgCol()) {
        const wxColour colour = FindNewColour(window->GetBackgroundColour(), roles.background);
        if (colour.IsOk()) {
            window->SetBackgroundColour(colour);
        }
    }
    if (window->UseForegroundColour()) {
        const wxColour colour = FindNewColour(window->GetForegroundColour(), roles.foreground);
        if (colour.IsOk()) {
            window->SetForegroundColour(colour);
        }
    }
    if (striped) {
        ::AdjustDataViewAlternateColour(list);
    }
}

/// The toolbars made by wxCrafter have the default art of wxWidgets: a grey gradient. Replace it when they are created
class ToolBarFilter : public wxEventFilter
{
public:
    int FilterEvent(wxEvent& event) override
    {
        if (event.GetEventType() != wxEVT_CREATE) {
            return Event_Skip;
        }
        if (auto* toolbar = dynamic_cast<wxAuiToolBar*>(event.GetEventObject())) {
            // It gets its art after this event
            toolbar->CallAfter([toolbar]() {
                const wxAuiToolBarArt* art = toolbar->GetArtProvider();
                if (art != nullptr && typeid(*art) == typeid(wxAuiDefaultToolBarArt)) {
                    toolbar->SetArtProvider(new clAuiToolBarArt());
                    toolbar->Realize();
                    toolbar->Refresh();
                }
            });
        }
        return Event_Skip;
    }
};

/// A toolbar remembers the size that a control had when it was added, and would keep forcing it on the control: after a
/// zoom step the text of a drop down list was cut off
void UpdateToolBarControls(wxAuiToolBar* toolbar)
{
    for (size_t i = 0; i < toolbar->GetToolCount(); ++i) {
        wxAuiToolBarItem* item = toolbar->FindToolByIndex(static_cast<int>(i));
        // Only the controls in a toolbar have a window
        wxWindow* control = item ? item->GetWindow() : nullptr;
        if (!control) {
            continue;
        }
        // A width that somebody chose stays, the height follows the font
        const int width = control->GetMinSize().x;
        control->SetMinSize(wxDefaultSize);
        control->InvalidateBestSize();
        wxSize size = control->GetBestSize();
        if (width > 0) {
            size.x = width;
        }
        control->SetMinSize(size);
        control->SetSize(size);
        item->SetMinSize(size);
    }
}

/// The controls keep the size that they computed for the old font and icons
void UpdateSizes(wxWindow* window)
{
    for (wxWindow* child : GetInnerWindows(window)) {
        UpdateSizes(child);
    }
    window->InvalidateBestSize();
    if (auto* toolbar = dynamic_cast<wxAuiToolBar*>(window)) {
        UpdateToolBarControls(toolbar);
        toolbar->Realize();
    }
    if (window->GetSizer()) {
        window->Layout();
    }
    window->Refresh();
}

void UpdateAllSizes()
{
    for (wxWindow* window : wxTopLevelWindows) {
        UpdateSizes(window);
        window->SendSizeEvent();
    }
    clDialogStyle::UpdateSizes();
}

#ifndef __WXMSW__
class SizesTimer : public wxTimer
{
public:
    void Notify() override { UpdateAllSizes(); }
};
#endif
#ifdef __WXMSW__
/// Keeps the windows from painting while their fonts, colours and sizes change one after the other: without this a
/// zoom step shows many half-done pictures. Thaw() is queued, so that it comes after the work that is queued already
class FrozenWindows
{
public:
    FrozenWindows()
    {
        for (wxWindow* window : wxTopLevelWindows) {
            if (window->IsShown() && !window->IsFrozen()) {
                window->Freeze();
                m_windows.push_back(window);
            }
        }
    }

    void ThawLater()
    {
        wxTheApp->CallAfter([windows = m_windows, watch = m_watch]() {
            for (const wxWeakRef<wxWindow>& window : windows) {
                if (window) {
                    window->Thaw();
                    window->Refresh();
                }
            }
            clSYSTEM() << "The windows were changed in" << watch.Time() << "ms" << endl;
        });
    }

private:
    std::vector<wxWeakRef<wxWindow>> m_windows;
    wxStopWatch m_watch;
};

/// Applies the zoom that the last key press asked for
class ZoomTimer : public wxTimer
{
public:
    int zoom = 100;
    void Notify() override
    {
        clThemeSettings settings = clThemeManager::Get().GetSettings();
        settings.zoom = zoom;
        clThemeManager::Get().SetSettings(settings);
    }
};
#endif
} // namespace

bool clThemeSettings::operator==(const clThemeSettings& other) const
{
    const bool same_font = ui_font.IsOk() == other.ui_font.IsOk() && (!ui_font.IsOk() || ui_font == other.ui_font);
    return app_scheme == other.app_scheme && dark_scheme == other.dark_scheme && light_scheme == other.light_scheme &&
           editor_scheme == other.editor_scheme && zoom == other.zoom && comfortable_rows == other.comfortable_rows &&
           same_font;
}

// ---------------------------------------------------------------------------
// clTheme
// ---------------------------------------------------------------------------

wxColour clTheme::Get(clThemeColour colour)
{
    const auto index = static_cast<size_t>(colour);
    if (!palette_active) {
        if (!desktop_palette.has_value()) {
            desktop_palette = DesktopPalette();
        }
        return desktop_palette.value()[index];
    }
    return active_palette[index];
}

int clTheme::Scale(int pixels)
{
#ifdef __WXMSW__
    // Linux and macOS scale the whole program by themselves, Windows does not
    return wxWindow::FromDIP(ScaleDIP(pixels), wxTheApp ? wxTheApp->GetTopWindow() : nullptr);
#else
    return ScaleDIP(pixels);
#endif
}

wxFont clTheme::UIFont() { return clThemeNative::GetUIFont(); }

wxFont clTheme::CodeFont(const wxFont& font)
{
#ifdef __WXMSW__
    if (active_zoom != 100 && font.IsOk()) {
        wxFont zoomed = font;
        zoomed.SetFractionalPointSize(font.GetFractionalPointSize() * active_zoom / 100.0);
        return zoomed;
    }
#endif
    return font;
}

int clTheme::ScaleDIP(int pixels)
{
    if (active_zoom == 100 || pixels == 0) {
        return pixels;
    }
    const int scaled = (pixels * active_zoom + (pixels > 0 ? 50 : -50)) / 100;
    return scaled != 0 ? scaled : (pixels > 0 ? 1 : -1);
}

int clTheme::Get(clThemeSize size)
{
    switch (size) {
    case clThemeSize::kGap:
        return Scale(4);
    case clThemeSize::kPadding:
        return Scale(8);
    case clThemeSize::kIcon:
        return Scale(16);
    case clThemeSize::kButton:
        return Scale(24);
    case clThemeSize::kRow:
        return Scale(comfortable ? 10 : 4);
    case clThemeSize::kScrollBar:
        return Scale(12);
    case clThemeSize::kRadius:
        return Scale(3);
    case clThemeSize::kAccentLine:
        return Scale(2);
    case clThemeSize::kCount:
        break;
    }
    return 0;
}

bool clTheme::IsDark() { return palette_active ? palette_dark : wxSystemSettings::GetAppearance().IsDark(); }

bool clTheme::IsSchemeActive() { return palette_active; }

wxColour clTheme::Blend(const wxColour& under, const wxColour& over, int percent)
{
    const auto mix = [percent](unsigned char a, unsigned char b) {
        return static_cast<unsigned char>((a * (100 - percent) + b * percent + 50) / 100);
    };
    return wxColour(mix(under.Red(), over.Red()), mix(under.Green(), over.Green()), mix(under.Blue(), over.Blue()));
}

// ---------------------------------------------------------------------------
// clThemeManager
// ---------------------------------------------------------------------------

clThemeManager& clThemeManager::Get()
{
    static clThemeManager manager;
    return manager;
}

void clThemeManager::Initialise()
{
    if (m_initialised) {
        return;
    }
    m_initialised = true;
    Load();
    clThemeNative::Initialise();
    wxTheApp->Bind(wxEVT_DESKTOP_COLOURS_CHANGED, [this](wxCommandEvent& event) {
        event.Skip();
        OnDesktopColoursChanged();
    });
    wxTheApp->Bind(wxEVT_SYS_COLOUR_CHANGED, [](wxSysColourChangedEvent& event) {
        event.Skip();
        desktop_palette.reset();
    });
    // Never deleted: it is used until the end of the program, and wxWidgets does not allow to delete a filter in use
    wxEvtHandler::AddFilter(new ToolBarFilter());
    ApplyColours();
    clUICheck::Start();
}

void clThemeManager::Load()
{
    auto& config = clConfig::Get();
    m_settings.dark_scheme = config.Read(KEY_DARK_SCHEME, DEFAULT_DARK_SCHEME);
    m_settings.light_scheme = config.Read(KEY_LIGHT_SCHEME, DEFAULT_LIGHT_SCHEME);
    m_settings.app_scheme = config.Read(KEY_APP_SCHEME, wxString());
    m_settings.editor_scheme = config.Read(KEY_EDITOR_SCHEME, wxString());
    m_settings.zoom = std::clamp(config.Read(KEY_ZOOM, 100), MIN_ZOOM, MAX_ZOOM);
    m_settings.comfortable_rows = config.Read(KEY_COMFORTABLE_ROWS, false);
    const wxString font = config.Read(KEY_UI_FONT, wxString());
    if (!font.empty()) {
        m_settings.ui_font.SetNativeFontInfo(font);
        m_settings.ui_font = LimitFontSize(m_settings.ui_font);
    }

    if (m_settings.app_scheme.empty()) {
        // The first start with colour schemes. Keep "light" when the user asked for it
        const bool light = config.Read(KEY_APPEARANCE, 0) == 2;
        m_settings.app_scheme = light ? m_settings.light_scheme : m_settings.dark_scheme;
        m_migrateEditorScheme = true;
    }
}

wxFont clThemeManager::LimitFontSize(const wxFont& font)
{
    constexpr int SMALLEST = 6;
    constexpr int LARGEST = 24;
    if (!font.IsOk() || (font.GetPointSize() >= SMALLEST && font.GetPointSize() <= LARGEST)) {
        return font;
    }
    wxFont result = font;
    result.SetPointSize(std::clamp(font.GetPointSize(), SMALLEST, LARGEST));
    return result;
}

void clThemeManager::UpdateSizes(wxWindow* window) { ::UpdateSizes(window); }

void clThemeManager::Save() const
{
    auto& config = clConfig::Get();
    config.Write(KEY_APP_SCHEME, m_settings.app_scheme);
    config.Write(KEY_DARK_SCHEME, m_settings.dark_scheme);
    config.Write(KEY_LIGHT_SCHEME, m_settings.light_scheme);
    config.Write(KEY_EDITOR_SCHEME, m_settings.editor_scheme);
    config.Write(KEY_ZOOM, m_settings.zoom);
    config.Write(KEY_COMFORTABLE_ROWS, m_settings.comfortable_rows);
    config.Write(KEY_UI_FONT, m_settings.ui_font.IsOk() ? m_settings.ui_font.GetNativeFontInfoDesc() : wxString());
    config.Save();
}

void clThemeManager::ApplyColours()
{
    wxString name = m_settings.app_scheme;
    if (name == clThemeSettings::FOLLOW_SYSTEM) {
        name = clThemeNative::IsDesktopDark() ? m_settings.dark_scheme : m_settings.light_scheme;
    }

    std::optional<clThemeScheme> scheme;
    if (name != clThemeSettings::DESKTOP) {
        scheme = FindScheme(name);
        if (!scheme.has_value()) {
            // The user deleted this theme
            const bool light =
                m_settings.app_scheme == clThemeSettings::FOLLOW_SYSTEM && !clThemeNative::IsDesktopDark();
            scheme = clThemeSchemes::FindBuiltin(light ? DEFAULT_LIGHT_SCHEME : DEFAULT_DARK_SCHEME);
        }
    }

    for (size_t i = 0; i < previous_palette.size(); ++i) {
        previous_palette[i] = clTheme::Get(static_cast<clThemeColour>(i));
    }
    desktop_palette.reset();
    active_zoom = m_settings.zoom;
    comfortable = m_settings.comfortable_rows;
    m_activeScheme = scheme.has_value() ? scheme->name : wxString();
    if (scheme.has_value()) {
        SaveUserScheme(*scheme);
    }

// Windows: clThemeNative::Apply() does this, together with the colours of the dark mode
#if wxCHECK_VERSION(3, 3, 0) && !defined(__WXMSW__)
    if (scheme.has_value()) {
        wxTheApp->SetAppearance(scheme->IsDark() ? wxApp::Appearance::Dark : wxApp::Appearance::Light);
    } else {
        wxTheApp->SetAppearance(wxApp::Appearance::System);
    }
#endif

    palette_active = scheme.has_value() && clThemeNative::IsSupported();
    if (palette_active) {
        active_palette = clThemeSchemes::MakePalette(*scheme);
        palette_dark = scheme->IsDark();
    }
    clThemeNative::Apply(palette_active ? &active_palette : nullptr, palette_dark, m_settings);
}

void clThemeManager::SetSettings(const clThemeSettings& settings)
{
    clThemeSettings wanted = settings;
    wanted.zoom = std::clamp(wanted.zoom, MIN_ZOOM, MAX_ZOOM);
    wanted.ui_font = LimitFontSize(wanted.ui_font);
    if (wanted == m_settings) {
        return;
    }

    wxBusyCursor busy;
#ifdef __WXMSW__
    FrozenWindows frozen;
#endif
    const wxString old_editor_scheme = GetEditorScheme();
    m_settings = wanted;
    Save();
    ApplyColours();
    NotifyChanged(old_editor_scheme != GetEditorScheme());
#ifdef __WXMSW__
    frozen.ThawLater();
#endif
}

void clThemeManager::NotifyChanged(bool editor_changed)
{
    std::vector<ToolIcon> icons;
    for (wxWindow* window : wxTopLevelWindows) {
        FindToolIcons(window, icons);
    }
    clBitmaps::Get().Reload();
    for (const ToolIcon& icon : icons) {
        if (wxAuiToolBarItem* tool = icon.toolbar->FindTool(icon.id)) {
            clAuiToolBarArt::SetBitMap(*tool, clBitmaps::Get().GetLoader()->LoadBitmap(icon.name));
        }
    }

    for (wxWindow* window : wxTopLevelWindows) {
        UpdateColours(window);
        wxSysColourChangedEvent event;
        event.SetEventObject(window);
        window->HandleWindowEvent(event);
    }

    // The controls read the colours and the fonts again when they get these
    if (editor_changed) {
        // Save() sends them
        ColoursAndFontsManager::Get().SetTheme(GetEditorScheme());
        ColoursAndFontsManager::Get().Save();
    } else {
        clCommandEvent colours_event{wxEVT_CMD_COLOURS_FONTS_UPDATED};
        EventNotifier::Get()->AddPendingEvent(colours_event);
        wxCommandEvent theme_event{wxEVT_CL_THEME_CHANGED};
        EventNotifier::Get()->AddPendingEvent(theme_event);
    }

    // After all the events above
    CallAfter(&UpdateAllSizes);
#ifndef __WXMSW__
    // GTK gives the new font to its controls a moment later, and until then they answer with their old size: a button
    // would be too small for its text
    static SizesTimer sizes_timer;
    sizes_timer.StartOnce(200);
#endif
}

void clThemeManager::OnDesktopColoursChanged()
{
    desktop_palette.reset();
    if (m_settings.app_scheme != clThemeSettings::FOLLOW_SYSTEM && m_settings.app_scheme != clThemeSettings::DESKTOP) {
        return;
    }
    const wxString old_editor_scheme = GetEditorScheme();
    ApplyColours();
    NotifyChanged(old_editor_scheme != GetEditorScheme());
}

wxArrayString clThemeManager::GetSchemes() const
{
    wxArrayString names = ColoursAndFontsManager::Get().GetAvailableThemesForLexer("text");
    names.Sort([](const wxString& a, const wxString& b) { return a.CmpNoCase(b); });

    // The well known ones first
    size_t position = 0;
    for (size_t i = 0; i < 8; ++i) {
        const wxString& name = clThemeSchemes::GetBuiltin()[i].name;
        const int where = names.Index(name);
        if (where != wxNOT_FOUND) {
            names.RemoveAt(where);
            names.Insert(name, position++);
        }
    }
    return names;
}

bool clThemeManager::IsDarkScheme(const wxString& name)
{
    const auto scheme = FindScheme(name);
    return !scheme.has_value() || scheme->IsDark();
}

wxString clThemeManager::GetEditorScheme() const
{
    if (!m_settings.editor_scheme.empty()) {
        return m_settings.editor_scheme;
    }
    if (!m_activeScheme.empty()) {
        return m_activeScheme;
    }
    return clTheme::IsDark() ? m_settings.dark_scheme : m_settings.light_scheme;
}

void clThemeManager::Zoom(int direction)
{
    clThemeSettings settings = m_settings;
#ifdef __WXMSW__
    // A step takes a few seconds on Windows, so presses that wait in the queue are counted together and applied once.
    // Windows delivers a timer only when no key press waits
    static ZoomTimer* timer = new ZoomTimer; // never deleted: nothing of wxWidgets is destroyed after its end
    if (timer->IsRunning()) {
        settings.zoom = timer->zoom;
    }
#endif
    if (direction == 0) {
        settings.zoom = 100;
    } else if (direction > 0) {
        const auto next = std::ranges::upper_bound(ZOOM_STEPS, settings.zoom);
        settings.zoom = next == ZOOM_STEPS.end() ? MAX_ZOOM : *next;
    } else {
        const auto next = std::ranges::lower_bound(ZOOM_STEPS, settings.zoom);
        settings.zoom = next == ZOOM_STEPS.begin() ? MIN_ZOOM : *std::prev(next);
    }
#ifdef __WXMSW__
    timer->zoom = settings.zoom;
    timer->StartOnce(100);
#else
    SetSettings(settings);
#endif
}

void clThemeManager::OnScreenScaleChanged()
{
    // After the windows took their new sizes
    wxTheApp->CallAfter([this]() { NotifyChanged(false); });
}

void clThemeManager::SetEditorScheme(const wxString& name)
{
    clThemeSettings settings = m_settings;
    settings.editor_scheme = name == m_activeScheme ? wxString() : name;
    SetSettings(settings);
}

void clThemeManager::SyncEditorScheme()
{
    if (!m_initialised) {
        return; // a command line tool
    }

    auto& manager = ColoursAndFontsManager::Get();
    if (m_migrateEditorScheme) {
        m_migrateEditorScheme = false;
        // Keep the editor theme that the user chose before there were schemes for the whole program
        const wxString& current = manager.GetGlobalTheme();
        if (OLD_DEFAULT_THEMES.Index(current) == wxNOT_FOUND && current != m_activeScheme) {
            m_settings.editor_scheme = current;
        }
        Save();
    }

    const wxString wanted = GetEditorScheme();
    // The two languages have another theme when the user's file of themes was deleted: it was created again with the
    // theme of a new installation
    const auto uses_wanted = [&](const wxString& language) {
        auto lexer = manager.GetLexer(language);
        return lexer != nullptr && lexer->GetThemeName() == wanted;
    };
    const bool in_use = manager.GetGlobalTheme() == wanted && (uses_wanted("text") || uses_wanted("c++"));
    if (!in_use && manager.GetAvailableThemesForLexer("text").Index(wanted) != wxNOT_FOUND) {
        manager.SetTheme(wanted);
        manager.Save();
    }
}
