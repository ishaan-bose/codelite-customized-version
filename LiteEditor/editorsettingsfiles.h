#pragma once

#include "OptionsConfigPage.hpp"

#include <wx/arrstr.h>

/// Encoding, startup and language
class EditorSettingsFiles : public OptionsConfigPage
{
public:
    EditorSettingsFiles(clPropertiesPage* page, OptionsConfigPtr options);
    ~EditorSettingsFiles() override = default;

private:
    int FindAvailableLocales(wxArrayString* locales);
};
