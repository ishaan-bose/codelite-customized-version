#include "CommandDump.hpp"

#include "Keyboard/clKeyboardManager.h"
#include "clPropertiesPage.hpp"
#include "clSettingsAccess.hpp"
#include "fileutils.h"
#include "frame.h"
#include "options_dlg2.h"
#include "pluginmanager.h"

#include <memory>
#include <set>
#include <vector>
#include <wx/menu.h>
#include <wx/xrc/xmlres.h>

namespace
{
using Lines_t = std::set<wxString>;

void AddLine(Lines_t& lines, const std::vector<wxString>& columns)
{
    wxString line;
    for (wxString column : columns) {
        column.Replace("\t", " ");
        column.Replace("\n", " ");
        line << (line.empty() ? "" : "\t") << column;
    }
    lines.insert(line);
}

/// The id as it is written in the resource files. Ids that are made at run time change from run to run
wxString GetIdName(int id)
{
    const wxString name = wxXmlResource::FindXRCIDById(id);
    return name.empty() ? wxString("-") : name;
}

void AddMenu(Lines_t& lines, const wxString& kind, const wxString& path, const wxMenu& menu)
{
    for (const wxMenuItem* item : menu.GetMenuItems()) {
        if (item->IsSeparator()) {
            continue;
        }
        const wxString label = clKeyboardManager::RemoveShortcutFromLabel(item->GetItemLabelText());
        const wxString item_path = path + " > " + label;
        if (item->GetSubMenu()) {
            if (label == "Recent Files" || label == "Recent Workspaces") {
                // The content depends on the user
                AddLine(lines, {kind, item_path, "-"});
                continue;
            }
            AddMenu(lines, kind, item_path, *item->GetSubMenu());
        } else {
            AddLine(lines, {kind, item_path, GetIdName(item->GetId())});
        }
    }
}

void AddSettings(Lines_t& lines, const wxWindow& parent)
{
    for (const wxWindow* child : parent.GetChildren()) {
        if (const auto* page = dynamic_cast<const clPropertiesPage*>(child)) {
            for (const wxString& label : page->GetLabels()) {
                AddLine(lines, {"setting", label, "-"});
            }
        }
        AddSettings(lines, *child);
    }
}
} // namespace

bool CommandDump::Write(const wxString& path)
{
    Lines_t lines;

    // The names that Plugins/AgentHost/resources/settings.json uses
    if (const auto* access = clSettingsAccess::Get()) {
        for (const auto& setting : access->List()) {
            AddLine(lines, {"option", setting.name, setting.value});
        }
    }

    const wxMenuBar* menu_bar = clMainFrame::Get()->GetMainMenuBar();
    for (size_t i = 0; i < menu_bar->GetMenuCount(); ++i) {
        AddMenu(lines, "menu", menu_bar->GetMenuLabelText(i), *menu_bar->GetMenu(i));
    }

    static const std::vector<std::pair<wxString, int>> POPUP_MENUS = {
        {"editor_right_click", MenuTypeEditor},
        {"editor_right_click_default", wxNOT_FOUND},
        {"editor_tab_right_click", wxNOT_FOUND},
        {"non_editor_tab_right_click", wxNOT_FOUND},
        {"tabs_multi_sels_menu", wxNOT_FOUND},
        {"find_in_files_right_click_menu", wxNOT_FOUND},
        {"file_view_empty", wxNOT_FOUND},
        {"cpp_tree_view_folder_menu", MenuTypeFileView_Folder},
        {"cpp_tree_view_file_menu", MenuTypeFileView_File},
        {"workspace_popup_menu", MenuTypeFileView_Workspace},
        {"workspace_view_rmenu", wxNOT_FOUND},
        {"outputview_view_rmenu", wxNOT_FOUND},
        {"debugger_view_rmenu", wxNOT_FOUND},
        {"delete_compiler_menu", wxNOT_FOUND},
        {"dbg_watch_rmenu", wxNOT_FOUND},
        {"file_explorer_file_menu", wxNOT_FOUND},
        {"file_explorer_folder_menu", wxNOT_FOUND},
    };
    for (const auto& [name, type] : POPUP_MENUS) {
        std::unique_ptr<wxMenu> menu{wxXmlResource::Get()->LoadMenu(name)};
        if (!menu) {
            continue;
        }
        if (type != wxNOT_FOUND) {
            PluginManager::Get()->HookPopupMenu(menu.get(), static_cast<MenuType>(type));
        }
        AddMenu(lines, "popup", name, *menu);
    }

    MenuItemDataMap_t commands;
    clKeyboardManager::Get()->GetAllAccelerators(commands);
    for (const auto& [resource_id, command] : commands) {
        AddLine(lines, {"command", command.action, resource_id});
    }

    PreferencesDialog settings(clMainFrame::Get());
    AddSettings(lines, settings);

    wxString content;
    for (const wxString& line : lines) {
        content << line << "\n";
    }
    return FileUtils::WriteFileContent(wxFileName(path), content);
}
