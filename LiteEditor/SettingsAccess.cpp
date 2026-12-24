#include "SettingsAccess.hpp"

#include "frame.h"
#include "options_dlg2.h"

std::vector<clSettingInfo> SettingsAccess::List() const
{
    const PreferencesDialog dialog(clMainFrame::Get());
    return dialog.GetSettings();
}

void SettingsAccess::Apply(std::vector<Change>& changes)
{
    PreferencesDialog dialog(clMainFrame::Get());
    dialog.ChangeSettings(changes);
}
