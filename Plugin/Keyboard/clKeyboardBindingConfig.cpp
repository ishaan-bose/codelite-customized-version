#include "clKeyboardBindingConfig.h"

#include "JSON.h"
#include "clCommandRunner.hpp"
#include "cl_standard_paths.h"
#include "file_logger.h"
#include "fileutils.h"

#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/log.h>

namespace
{
constexpr int BINDING_VERSION = 102;
/// Some commands only had a shortcut that GNOME uses itself
constexpr int SYSTEM_SHORTCUTS_BINDING_VERSION = 101;
/// One shortcut per command, and no active keymap
constexpr int OLD_BINDING_VERSION = 100;
} // namespace

clKeyboardBindingConfig& clKeyboardBindingConfig::Load()
{
    wxFileName fn(clStandardPaths::Get().GetUserDataDir(), "keybindings.conf");
    fn.AppendDir("config");
    if (!fn.Exists()) {
        return *this;
    }

    m_bindings.clear();
    m_keymap.clear();
    m_isOldVersion = false;
    m_isBeforeSystemShortcuts = false;
    JSON root(fn);
    if (!root.isOk()) {
        return *this;
    }

    // Check the version
    auto root_item = root.toElement();
    if (!root_item.isOk() || !root_item.hasNamedObject("version")) {
        return *this;
    }

    auto version = root_item["version"].toInt();
    m_isOldVersion = version == OLD_BINDING_VERSION;
    m_isBeforeSystemShortcuts = version == SYSTEM_SHORTCUTS_BINDING_VERSION;
    if (version != BINDING_VERSION && !m_isOldVersion && !m_isBeforeSystemShortcuts) {
        // delete this file and return
        FileUtils::Deleter d{fn};
        return *this;
    }

    m_keymap = root_item["keymap"].toString();

    {
        JSONItem menus = root_item.namedObject("menus");
        int arrSize = menus.arraySize();
        for (int i = 0; i < arrSize; ++i) {
            JSONItem item = menus.arrayItem(i);
            MenuItemData binding;
            binding.resourceID = item.namedObject("resourceID").toString();
            binding.parentMenu = item.namedObject("parentMenu").toString();
            binding.action = item.namedObject("description").toString();
            binding.accel.FromString(item.namedObject("accelerator").toString());
            if (item.hasNamedObject("more_accelerators")) {
                for (const wxString& shortcut : item["more_accelerators"].toArrayString()) {
                    binding.more_accels.emplace_back(shortcut);
                }
            }
            // An older version accepted a letter without Ctrl or Alt, and then it could not be typed any more
            auto shortcuts = binding.GetShortcuts();
            if (std::erase_if(shortcuts, [](const auto& s) { return !clCommandRunner::IsUsableShortcut(s); }) > 0) {
                clWARNING() << "Ignoring a shortcut without Ctrl or Alt for the command:" << binding.resourceID << endl;
                binding.SetShortcuts(shortcuts);
            }
            MigrateOldResourceID(binding.resourceID);
            m_bindings.insert(std::make_pair(binding.resourceID, binding));
        }
    }
    return *this;
}

clKeyboardBindingConfig& clKeyboardBindingConfig::Save()
{
    JSON root(JsonType::Object);
    JSONItem mainObj = root.toElement();

    // set the version
    mainObj.addProperty("version", BINDING_VERSION);

    mainObj.addProperty("keymap", m_keymap);

    JSONItem menuArr = JSONItem::createArray();
    for (const auto& [_, menuItem] : m_bindings) {
        JSONItem binding = JSONItem::createObject();
        binding.addProperty("resourceID", menuItem.resourceID);
        binding.addProperty("parentMenu", menuItem.parentMenu);
        binding.addProperty("description", menuItem.action);
        binding.addProperty("accelerator", menuItem.accel.ToString());
        if (!menuItem.more_accels.empty()) {
            wxArrayString more_accels;
            for (const auto& shortcut : menuItem.more_accels) {
                more_accels.Add(shortcut.ToString());
            }
            binding.addProperty("more_accelerators", more_accels);
        }
        menuArr.arrayAppend(std::move(binding));
    }
    mainObj.addProperty("menus", menuArr);
    wxFileName fn(clStandardPaths::Get().GetUserDataDir(), "keybindings.conf");
    fn.AppendDir("config");
    root.save(fn);
    return *this;
}

void clKeyboardBindingConfig::Backup(const wxString& suffix) const
{
    wxFileName fn(clStandardPaths::Get().GetUserDataDir(), "keybindings.conf");
    fn.AppendDir("config");
    wxLogNull no_log;
    if (!::wxCopyFile(fn.GetFullPath(), fn.GetFullPath() + suffix)) {
        clWARNING() << "Failed to backup file:" << fn.GetFullPath() << endl;
    }
}

void clKeyboardBindingConfig::MigrateOldResourceID(wxString& resourceID) const
{
    if (resourceID == "text_word_complete") {
        // This entry was moved from Word Completion plugin to CodeLite Edit menu entry
        resourceID = "simple_word_completion";
    } else if (resourceID == "word_complete") {
        resourceID = "complete_word";
    }
}
