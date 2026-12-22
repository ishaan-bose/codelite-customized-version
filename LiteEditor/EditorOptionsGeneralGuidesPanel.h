#pragma once

#include "OptionsConfigPage.hpp"

class EditorOptionsGeneralGuidesPanel : public OptionsConfigPage
{
public:
    EditorOptionsGeneralGuidesPanel(clPropertiesPage* page, OptionsConfigPtr options);
    ~EditorOptionsGeneralGuidesPanel() override = default;
};
