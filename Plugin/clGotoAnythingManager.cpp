#include "clGotoAnythingManager.h"

#include "Keyboard/clCommandRunner.hpp"
#include "Keyboard/clKeyboardManager.h"
#include "StringUtils.h"
#include "bitmap_loader.h"
#include "clCommandPalette.hpp"
#include "clWorkspaceManager.h"
#include "cl_command_event.h"
#include "cl_config.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <numeric>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <wx/menu.h>
#include <wx/stc/stc.h>
#include <wx/xrc/xmlres.h>

namespace
{
const wxString kConfigRecentCommands = "CommandPalette/Recent";
constexpr size_t kMaxRecentCommands = 30;

/// The names that a command had before, so that a user who knows the older version still finds it
wxArrayString GetOldNames(int command_id)
{
    static const std::unordered_map<wxString, wxArrayString> OLD_NAMES = {
        {"ID_GOTO_ANYTHING", {_("Goto Anything")}},
        {"wxID_PREFERENCES", {_("Preferences"), _("Options"), _("Global Editor Preferences")}},
        {"syntax_highlight", {_("Colours and Fonts"), _("Colors and Fonts")}},
        {"advance_settings", {_("Build Settings")}},
        {"tags_options", {_("Code Completion Settings"), _("Tags Settings")}},
        {"debugger_settings", {_("Debugger Settings")}},
        {"add_envvar", {_("Environment Variables")}},
        {"find_resource", {_("Open Resource"), _("Quick Open")}},
        {"distraction_free_mode", {_("Distraction Free Mode")}},
        {"execute_no_debug", {_("Execute"), _("Run")}},
        {"start_debugger", {_("Continue"), _("Debug")}},
        {"workspace_pane", {_("Workspace View")}},
        {"output_pane", {_("Output View")}},
        {"swap_files", {_("Swap Header Implementation")}},
        {"find_in_files", {_("Search"), _("Grep")}},
        {"import_from_msvs", {_("Import Other IDEs Solution or Workspace")}},
    };
    const auto iter = OLD_NAMES.find(wxXmlResource::FindXRCIDById(command_id));
    return iter == OLD_NAMES.end() ? wxArrayString{} : iter->second;
}

/// "View > Appearance > Zoom In" is shown as "Zoom In", with "View > Appearance" next to it
clCommandPalette::Entry MakePaletteEntry(const clGotoEntry& entry)
{
    clCommandPalette::Entry result;
    result.entry = entry;
    result.name = entry.GetDesc();
    const size_t where = result.name.rfind(" > ");
    if (where != wxString::npos) {
        result.path = result.name.Left(where);
        result.name = result.name.Mid(where + 3);
    }
    if (entry.GetResourceID() != wxID_ANY) {
        result.aliases = GetOldNames(entry.GetResourceID());
        const clCommandRunner::State state = clCommandRunner::GetState(entry.GetResourceID());
        result.is_enabled = state.enabled;
        if (entry.IsCheckable() && state.checked.has_value()) {
            result.entry.SetChecked(*state.checked);
        }
    }
    return result;
}
} // namespace

clGotoAnythingManager::clGotoAnythingManager()
{
    EventNotifier::Get()->Bind(wxEVT_GOTO_ANYTHING_SELECTED, &clGotoAnythingManager::OnActionSelected, this);
    EventNotifier::Get()->Bind(wxEVT_GOTO_ANYTHING_SHOWING, &clGotoAnythingManager::OnShowing, this);
}

clGotoAnythingManager::~clGotoAnythingManager()
{
    EventNotifier::Get()->Unbind(wxEVT_GOTO_ANYTHING_SELECTED, &clGotoAnythingManager::OnActionSelected, this);
    EventNotifier::Get()->Unbind(wxEVT_GOTO_ANYTHING_SHOWING, &clGotoAnythingManager::OnShowing, this);
}

clGotoAnythingManager& clGotoAnythingManager::Get()
{
    static clGotoAnythingManager manager;
    return manager;
}

void clGotoAnythingManager::OnActionSelected(clGotoEvent& e)
{
    e.Skip();
    // Trigger the action
    const clGotoEntry& entry = e.GetEntry();

    // Remember it: the last commands are at the top of the list
    wxArrayString recent = clConfig::Get().Read(kConfigRecentCommands, wxArrayString{});
    if (recent.Index(entry.GetDesc()) != wxNOT_FOUND) {
        recent.Remove(entry.GetDesc());
    }
    recent.Insert(entry.GetDesc(), 0);
    if (recent.size() > kMaxRecentCommands) {
        recent.resize(kMaxRecentCommands);
    }
    clConfig::Get().Write(kConfigRecentCommands, recent);

    if (entry.GetResourceID() != wxID_ANY) {
        std::optional<bool> checked;
        if (entry.IsCheckable()) {
            checked = entry.IsChecked();
        }
        clCommandRunner::Run(entry.GetResourceID(), checked);
    }
}

void clGotoAnythingManager::ShowPalette()
{
    // Let the plugins know that we are about to display the actions
    clGotoEvent evtShowing(wxEVT_GOTO_ANYTHING_SHOWING);
    evtShowing.SetEntries(GetActions());
    EventNotifier::Get()->ProcessEvent(evtShowing);

    // Let the plugins sort the content
    clGotoEvent evtSort(wxEVT_GOTO_ANYTHING_SORT_NEEDED);
    evtSort.GetEntries().swap(evtShowing.GetEntries());
    EventNotifier::Get()->ProcessEvent(evtSort);

#ifdef __WXMSW__
    if (clGetManager()->GetActiveEditor()) {
        clGetManager()->GetActiveEditor()->SetActive();
    }
#endif

    // The commands that were used last are first, then the order of the event above
    const wxArrayString recent = clConfig::Get().Read(kConfigRecentCommands, wxArrayString{});
    clCommandPalette::Entries_t recent_entries(recent.size());
    clCommandPalette::Entries_t entries;
    entries.reserve(evtSort.GetEntries().size());
    for (const clGotoEntry& entry : evtSort.GetEntries()) {
        const int where = recent.Index(entry.GetDesc());
        if (where == wxNOT_FOUND) {
            entries.push_back(MakePaletteEntry(entry));
        } else {
            recent_entries[where] = MakePaletteEntry(entry);
            recent_entries[where].is_recent = true;
        }
    }
    // A command can be missing now, for example the ones of the current tab
    std::erase_if(recent_entries, [](const auto& entry) { return entry.name.empty(); });
    entries.insert(entries.begin(), recent_entries.begin(), recent_entries.end());
    clCommandPalette::ShowPalette(EventNotifier::Get()->TopFrame(), std::move(entries));
}

std::vector<clGotoEntry> clGotoAnythingManager::GetActions()
{
    Initialise();
    std::vector<clGotoEntry> actions;
    for (const auto& p : m_actions) {
        actions.push_back(p.second);
    }
    std::sort(actions.begin(), actions.end(), [&](const clGotoEntry& a, const clGotoEntry& b) {
        return a.GetDesc() < b.GetDesc();
    });
    return actions;
}

void clGotoAnythingManager::Initialise()
{
    // Register the core actions
    m_actions.clear();

    wxFrame* mainFrame = EventNotifier::Get()->TopFrame();
    auto mb = clGetManager()->GetMenuBar();
    if (!mb) {
        return;
    }

    // The keyboard shortcuts of all the commands. A menu item does not know about its two-step shortcut
    MenuItemDataMap_t accels;
    clKeyboardManager::Get()->GetAllAccelerators(accels);
    std::unordered_map<int, wxString> shortcuts;
    for (const auto& [resource_id, item] : accels) {
        if (item.accel.IsOk()) {
            shortcuts.insert({wxXmlResource::GetXRCID(resource_id), item.accel.DisplayString()});
        }
    }

    // These are added by DoAddCurrentTabActions()
    std::unordered_set<int> known_ids;
    clGotoEntry::Vec_t tab_actions;
    DoAddCurrentTabActions(tab_actions);
    for (const clGotoEntry& entry : tab_actions) {
        known_ids.insert(entry.GetResourceID());
    }

    // Get list of menu entries
    std::queue<std::pair<wxArrayString, wxMenu*>> q;
    for (size_t i = 0; i < mb->GetMenuCount(); ++i) {
        wxArrayString labels = {mb->GetMenuLabelText(i)};
        q.push(std::make_pair(labels, mb->GetMenu(i)));
    }

    static wxBitmap defaultBitmap = clGetManager()->GetStdIcons()->LoadBitmap("placeholder");
    while (!q.empty()) {
        wxMenu* menu = q.front().second;
        const wxArrayString prefix = q.front().first;
        q.pop();

        // Call this to ensure that any checkable items are marked as "checked" if needed
        menu->UpdateUI(mainFrame->GetEventHandler());

        for (const wxMenuItem* menuItem : menu->GetMenuItems()) {
            wxArrayString parts = prefix;
            if (menuItem->GetSubMenu()) {
                wxString labelText = menuItem->GetItemLabelText();
                if ((labelText == "Recent Files") || (labelText == "Recent Workspaces")) {
                    continue;
                }
                parts.push_back(menuItem->GetItemLabelText());
                q.push(std::make_pair(parts, menuItem->GetSubMenu()));
            } else if ((menuItem->GetId() != wxNOT_FOUND) && (menuItem->GetId() != wxID_SEPARATOR)) {
                if (!known_ids.insert(menuItem->GetId()).second) {
                    // The same command can be in more than one menu
                    continue;
                }
                clGotoEntry entry;
                parts.push_back(clKeyboardManager::RemoveShortcutFromLabel(menuItem->GetItemLabelText()));

                wxString desc = StringUtils::Join(parts, wxString(" > "));
                entry.SetDesc(desc);

                if (menuItem->IsCheck()) {
                    entry.SetFlags(clGotoEntry::kItemCheck);
                    entry.SetChecked(menuItem->IsChecked());
                }
                if (shortcuts.contains(menuItem->GetId())) {
                    entry.SetKeyboardShortcut(shortcuts[menuItem->GetId()]);
                } else if (menuItem->GetAccel()) {
                    entry.SetKeyboardShortcut(menuItem->GetAccel()->ToString());
                }
                entry.SetResourceID(menuItem->GetId());
                entry.SetBitmap(menuItem->GetBitmap().IsOk() ? menuItem->GetBitmap() : defaultBitmap);
                if (!entry.GetDesc().IsEmpty()) {
                    // Don't add empty entries
                    m_actions[entry.GetDesc()] = entry;
                }
            }
        }
    }

    // Commands that are not in the menu bar
    for (const auto& [resource_id, item] : accels) {
        const int id = wxXmlResource::GetXRCID(resource_id);
        if (item.action.empty() || !known_ids.insert(id).second) {
            continue;
        }
        wxString desc = item.parentMenu;
        desc.Replace(" | ", " > ");
        if (!desc.empty()) {
            desc << " > ";
        }
        desc << item.action;
        clGotoEntry entry(desc, item.accel.DisplayString(), id);
        entry.SetBitmap(defaultBitmap);
        // Don't replace an entry of the menu bar that has the same text
        m_actions.insert({desc, entry});
    }
}

void clGotoAnythingManager::DoAddCurrentTabActions(clGotoEntry::Vec_t& V)
{
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (editor) {
        {
            clGotoEntry entry(_("Current Tab > Close Tabs To The Right"), "", XRCID("close_tabs_to_the_right"));
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Close Other Tabs"), "", XRCID("close_other_tabs"));
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Duplicate Tab"), "", XRCID("duplicate_tab"));
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Make it Read Only"), "", XRCID("mark_readonly"));
            // This a checkable item
            entry.SetCheckable(true);
            entry.SetChecked(editor->GetCtrl()->GetReadOnly());
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Detach"), "", XRCID("ID_DETACH_EDITOR"));
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Open Shell Here"), "", XRCID("open_shell_from_filepath"));
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Open in File Explorer"), "", XRCID("open_file_explorer"));
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Copy file name"), "", XRCID("copy_file_name_only"));
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Copy fullpath (name, extension and directory)"),
                              "",
                              XRCID("copy_full_path_file_name"));
            V.push_back(entry);
        }
        {
            clGotoEntry entry(_("Current Tab > Copy Path only (directory part only)"), "", XRCID("copy_file_path"));
            V.push_back(entry);
        }
        if (clWorkspaceManager::Get().IsWorkspaceOpened()) {
            clGotoEntry entry(_("Current Tab > Copy full path relative to workspace"),
                              "",
                              XRCID("copy_file_relative_path_to_workspace"));
            V.push_back(entry);
        }
    }
}

void clGotoAnythingManager::OnShowing(clGotoEvent& e)
{
    e.Skip();
    // Add core actions which are not part of the menu bar
    clGotoEntry::Vec_t& V = e.GetEntries();
    DoAddCurrentTabActions(V);
}
