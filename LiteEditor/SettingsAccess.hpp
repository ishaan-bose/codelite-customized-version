#pragma once

#include "clSettingsAccess.hpp"

/// Gives the plugins the settings of the Settings window (see PreferencesDialog), without showing it
class SettingsAccess : public clSettingsAccess
{
public:
    SettingsAccess() { clSettingsAccess::Set(this); }
    ~SettingsAccess() override { clSettingsAccess::Set(nullptr); }

    std::vector<clSettingInfo> List() const override;
    void Apply(std::vector<Change>& changes) override;
    std::vector<Plugin> ListPlugins() const override;
    void EnablePlugin(const wxString& name, bool enable) override;
};
