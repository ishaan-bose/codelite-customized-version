#pragma once

#include "OptionsConfigPage.hpp"

/// Sent by the page "More Settings". GetInt() is the menu command that opens the window
wxDECLARE_EVENT(wxEVT_SETTINGS_OPEN_WINDOW, wxCommandEvent);

/// The settings that have their own window
class EditorSettingsWindows : public OptionsConfigPage
{
public:
    EditorSettingsWindows(clPropertiesPage* page, OptionsConfigPtr options);
    ~EditorSettingsWindows() override = default;

private:
    void AddWindow(const wxString& label, int command, const wxString& description, const wxString& keywords);
};
