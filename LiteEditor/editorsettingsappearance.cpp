#include "editorsettingsappearance.h"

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

    size_t Find(const wxString& value) const
    {
        const int where = values.Index(value);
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

EditorSettingsAppearance::EditorSettingsAppearance(wxWindow* parent, OptionsConfigPtr options)
    : OptionsConfigPage(parent, options)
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
    AddProperty(_("App colours"), app.labels, app.Find(m_settings.app_scheme), SaveTo(&m_settings.app_scheme, app));
    AddProperty(_("Code editor colours"),
                editor.labels,
                editor.Find(m_settings.editor_scheme),
                SaveTo(&m_settings.editor_scheme, editor));

    AddHeader(_("When the app follows the system"));
    AddProperty(
        _("Dark system"), dark.labels, dark.Find(m_settings.dark_scheme), SaveTo(&m_settings.dark_scheme, dark));
    AddProperty(
        _("Light system"), light.labels, light.Find(m_settings.light_scheme), SaveTo(&m_settings.light_scheme, light));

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

    AddHeader(_("Interface font (menus, lists, buttons)"));
    const bool own_font = m_settings.ui_font.IsOk();
    const wxFont font = own_font ? m_settings.ui_font : wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    AddPropertyButton(wxString::Format("%s, %d", font.GetFaceName(), font.GetPointSize()),
                      _("Choose..."),
                      [this](const wxString&, const wxAny&) { CallAfter(&EditorSettingsAppearance::OnChooseFont); });
    if (own_font) {
        AddPropertyButton(_("Font of the system"), _("Reset"), [this](const wxString&, const wxAny&) {
            CallAfter(&EditorSettingsAppearance::OnResetFont);
        });
    }
}

void EditorSettingsAppearance::Rebuild()
{
    Clear();
    Begin();
    Build();
    Finalize();
}

void EditorSettingsAppearance::OnChooseFont()
{
    const wxFont current =
        m_settings.ui_font.IsOk() ? m_settings.ui_font : wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    const wxFont font = wxGetFontFromUser(wxGetTopLevelParent(this), current, _("Interface font"));
    if (font.IsOk()) {
        m_settings.ui_font = font;
        Rebuild();
    }
}

void EditorSettingsAppearance::OnResetFont()
{
    m_settings.ui_font = wxNullFont;
    Rebuild();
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
