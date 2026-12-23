#pragma once

#include "LSP/PythonTools.hpp"
#include "OptionsConfigPage.hpp"

/// Preferences > Python: the settings of basedpyright and ruff, see PythonTools.hpp
class EditorSettingsPython : public OptionsConfigPage
{
public:
    EditorSettingsPython(clPropertiesPage* page, OptionsConfigPtr options);
    ~EditorSettingsPython() override;
    bool HasUnsavedChanges() const override { return !(m_settings == m_savedSettings); }

private:
    void Build();
    static wxString GetInstallText();
    static wxString GetStatusDescription();
    void OnInstall();
    /// The user pressed OK or Apply
    void OnConfigChanged(wxCommandEvent& event);

    PythonTools::Settings m_settings;
    PythonTools::Settings m_savedSettings;
    size_t m_statusLine = 0;
};
