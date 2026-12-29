#include "editorsettingsappearance.h"

#include "ColoursAndFontsManager.h"
#include "codelite_events.h"
#include "event_notifier.h"

#include <array>
#include <wx/fontdlg.h>
#include <wx/settings.h>

namespace
{
constexpr std::array<int, 8> ZOOM_LEVELS = {80, 90, 100, 110, 125, 150, 175, 200};

/// A list to choose from: the text of each entry, and the value that is saved for it
struct Choices {
    wxArrayString labels;
    wxArrayString values;

    void Add(const wxString& label, const wxString& value)
    {
        labels.Add(label);
        values.Add(value);
    }

    /// `used`: what is used when `value` does not exist any more, for example a theme that the user deleted
    size_t Find(const wxString& value, const wxString& used) const
    {
        int where = values.Index(value);
        if (where == wxNOT_FOUND) {
            where = values.Index(used);
        }
        return where == wxNOT_FOUND ? 0 : where;
    }
};

clPropertiesPage::Callback_t SaveTo(wxString* setting, const Choices& choices)
{
    return [setting, choices]([[maybe_unused]] const wxString& label, const wxAny& value) {
        wxString text;
        const int index = value.GetAs(&text) ? choices.labels.Index(text) : wxNOT_FOUND;
        if (index != wxNOT_FOUND) {
            *setting = choices.values[index];
        }
    };
}
} // namespace

EditorSettingsAppearance::EditorSettingsAppearance(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
    , m_settings(clThemeManager::Get().GetSettings())
    , m_savedSettings(m_settings)
{
    Build();
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &EditorSettingsAppearance::OnConfigChanged, this);
}

EditorSettingsAppearance::~EditorSettingsAppearance()
{
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &EditorSettingsAppearance::OnConfigChanged, this);
}

void EditorSettingsAppearance::Build()
{
    Choices app;
    Choices editor;
    Choices dark;
    Choices light;
    app.Add(_("Follow the system"), clThemeSettings::FOLLOW_SYSTEM);
    editor.Add(_("Same as app"), wxEmptyString);
    for (const wxString& scheme : clThemeManager::Get().GetSchemes()) {
        app.Add(scheme, scheme);
        editor.Add(scheme, scheme);
        (clThemeManager::IsDarkScheme(scheme) ? dark : light).Add(scheme, scheme);
    }
    app.Add(_("Colours of the desktop"), clThemeSettings::DESKTOP);

    AddHeader(_("Colours"));
    AddProperty(_("App colours"),
                app.labels,
                app.Find(m_settings.app_scheme, clThemeManager::Get().GetActiveScheme()),
                SaveTo(&m_settings.app_scheme, app));
    Describe(_("Colours of the window, panels, menus and dialogs."), _("theme dark light colour scheme"));
    AddProperty(_("Code editor colours"),
                editor.labels,
                editor.Find(m_settings.editor_scheme, ColoursAndFontsManager::Get().GetGlobalTheme()),
                SaveTo(&m_settings.editor_scheme, editor));
    Describe(_("Colours of the code only. \"Same as app\" keeps both together."),
             _("theme dark light syntax highlighting colours and fonts"));

    AddHeader(_("When the app follows the system"));
    AddProperty(_("Dark system"),
                dark.labels,
                dark.Find(m_settings.dark_scheme, clThemeManager::DEFAULT_DARK_SCHEME),
                SaveTo(&m_settings.dark_scheme, dark));
    Describe(_("Used when \"App colours\" follows the system and the desktop is dark."), _("theme night"));
    AddProperty(_("Light system"),
                light.labels,
                light.Find(m_settings.light_scheme, clThemeManager::DEFAULT_LIGHT_SCHEME),
                SaveTo(&m_settings.light_scheme, light));
    Describe(_("Used when \"App colours\" follows the system and the desktop is light."), _("theme day"));

#ifdef __WXMSW__
    AddHeader(_("After a change between a dark and a light scheme, restart CodeLite to finish it."));
#endif

    AddHeader(_("Size"));
    wxArrayString zoom_levels;
    size_t selected_zoom = 2;
    for (size_t i = 0; i < ZOOM_LEVELS.size(); ++i) {
        zoom_levels.Add(wxString::Format("%d%%", ZOOM_LEVELS[i]));
        if (ZOOM_LEVELS[i] == m_settings.zoom) {
            selected_zoom = i;
        }
    }
    AddProperty(_("Zoom of the whole app"), zoom_levels, selected_zoom, [this](const wxString&, const wxAny& value) {
        wxString text;
        long percent = 0;
        if (value.GetAs(&text) && text.BeforeFirst('%').ToCLong(&percent)) {
            m_settings.zoom = static_cast<int>(percent);
        }
    });
    Describe(_("Makes text, icons and spacing bigger or smaller, everywhere."), _("scale size font"));

    const wxString comfortable = _("Comfortable");
    wxArrayString heights;
    heights.Add(_("Compact"));
    heights.Add(comfortable);
    AddProperty(_("Row height in lists"),
                heights,
                m_settings.comfortable_rows ? 1 : 0,
                [this, comfortable](const wxString&, const wxAny& value) {
                    wxString text;
                    if (value.GetAs(&text)) {
                        m_settings.comfortable_rows = text == comfortable;
                    }
                });
    Describe(_("Comfortable leaves more space between the rows."), _("density compact spacing"));

    AddHeader(_("Interface font (menus, lists, buttons)"));
    AddPropertyButton(_("Font"), _("Choose..."), [this](const wxString&, const wxAny&) {
        CallAfter(&EditorSettingsAppearance::OnChooseFont);
    });
    Describe(GetFontText(), _("font size text"));
    m_fontLine = GetPage()->GetLastLine();
    AddPropertyButton(_("Font of the system"), _("Reset"), [this](const wxString&, const wxAny&) {
        CallAfter(&EditorSettingsAppearance::OnResetFont);
    });
    Describe(_("Go back to the font of the desktop."), _("font default"));
}

wxString EditorSettingsAppearance::GetFontText() const
{
    const wxFont font =
        m_settings.ui_font.IsOk() ? m_settings.ui_font : wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    return wxString::Format(_("Now: %s, %d. Used for menus, lists and buttons. The font of the code is in \"Theme and "
                              "Fonts\"."),
                            font.GetFaceName(),
                            font.GetPointSize());
}

void EditorSettingsAppearance::OnChooseFont()
{
    const wxFont current =
        m_settings.ui_font.IsOk() ? m_settings.ui_font : wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    const wxFont font = wxGetFontFromUser(wxGetTopLevelParent(GetPage()), current, _("Interface font"));
    if (font.IsOk()) {
        m_settings.ui_font = clThemeManager::LimitFontSize(font);
        GetPage()->SetButtonTexts(m_fontLine, _("Choose..."), GetFontText());
    }
}

void EditorSettingsAppearance::OnResetFont()
{
    m_settings.ui_font = wxNullFont;
    GetPage()->SetButtonTexts(m_fontLine, _("Choose..."), GetFontText());
}

void EditorSettingsAppearance::OnConfigChanged(wxCommandEvent& event)
{
    event.Skip();
    if (m_settings == m_savedSettings) {
        return;
    }
    clThemeManager::Get().SetSettings(m_settings);
    m_savedSettings = m_settings;
}
