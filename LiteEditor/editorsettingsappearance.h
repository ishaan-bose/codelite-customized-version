#pragma once

#include "OptionsConfigPage.hpp"
#include "Theme/clTheme.hpp"

/// The "Appearance" page of the settings: the colours, the zoom and the font of the program
class EditorSettingsAppearance : public OptionsConfigPage
{
public:
    EditorSettingsAppearance(clPropertiesPage* page, OptionsConfigPtr options);
    ~EditorSettingsAppearance() override;
    bool HasUnsavedChanges() const override { return !(m_settings == m_savedSettings); }

private:
    void Build();
    /// The description of the font row: it has the name of the font
    wxString GetFontText() const;
    void OnChooseFont();
    void OnResetFont();
    /// The user pressed OK or Apply
    void OnConfigChanged(wxCommandEvent& event);

    clThemeSettings m_settings;
    clThemeSettings m_savedSettings;
    size_t m_fontLine = 0;
};
