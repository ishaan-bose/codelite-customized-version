#include "SettingsAccess.hpp"

#include "cl_config.h"
#include "frame.h"
#include "options_dlg2.h"
#include "pluginmanager.h"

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

std::vector<clSettingsAccess::Plugin> SettingsAccess::ListPlugins() const
{
    PluginInfoArray saved;
    clConfig("plugins.conf").ReadItem(saved);
    std::vector<Plugin> plugins;
    for (const auto& [name, info] : PluginManager::Get()->GetInstalledPlugins()) {
        plugins.push_back({name, info.GetDescription(), saved.CanLoad(info)});
    }
    return plugins;
}

void SettingsAccess::EnablePlugin(const wxString& name, bool enable)
{
    clConfig config("plugins.conf");
    PluginInfoArray plugins;
    config.ReadItem(plugins);
    if (enable) {
        plugins.EnablePlugin(name);
    } else {
        plugins.DisablePlugin(name);
    }
    config.WriteItem(plugins);
}
