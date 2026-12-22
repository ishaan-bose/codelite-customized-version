#pragma once

#include "OptionsConfigPage.hpp"

/// The look of the main window: tabs, status bar, tool bar and title
class EditorSettingsWindow : public OptionsConfigPage
{
public:
    EditorSettingsWindow(clPropertiesPage* page, OptionsConfigPtr options);
    ~EditorSettingsWindow() override = default;
};
