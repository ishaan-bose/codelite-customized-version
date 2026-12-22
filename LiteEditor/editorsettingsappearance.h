#pragma once

#include "OptionsConfigPage.hpp"
#include "Theme/clTheme.hpp"

/// The "Appearance" page of the settings: the colours, the zoom and the font of the program
class EditorSettingsAppearance : public OptionsConfigPage
{
public:
    EditorSettingsAppearance(wxWindow* parent, OptionsConfigPtr options);
    ~EditorSettingsAppearance() override;

private:
    void Build();
    void Rebuild();
    void OnChooseFont();
    void OnResetFont();
    /// The user pressed OK or Apply
    void OnConfigChanged(wxCommandEvent& event);

    clThemeSettings m_settings;
    clThemeSettings m_savedSettings;
};
