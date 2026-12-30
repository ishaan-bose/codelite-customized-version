#pragma once

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

/// The keymap presets. This file has only data and it is included only by clKeyboardManager.cpp.
///
/// Each entry is: command resource ID, shortcuts. Several shortcuts are separated by " | ", the first one is the main
/// one (it is shown in the menus). A two-step shortcut is written with a space: "Ctrl-K Ctrl-S". An empty string
/// removes the shortcut of the command.
///
/// - The first shortcut must not be one that GNOME uses itself (see IsSystemShortcut()): CodeLite never gets it there
/// - A command that is not in the table keeps the shortcut passed to AddAccelerator(), if the preset does not use it
/// - A command that does not exist (yet) is ignored, but its shortcut is kept free. As soon as a command
///   with this ID is registered with AddAccelerator(), it gets the shortcut
namespace KeymapPresets
{
struct Entry {
    const char* resource_id;
    const char* shortcuts;
};

struct Preset {
    const char* name;
    std::vector<Entry> entries;
};

/// GNOME (also the one of Ubuntu) uses these shortcuts itself, for example to move a window
inline bool IsSystemShortcut(std::string shortcut)
{
    if (shortcut.rfind("RawCtrl-", 0) == 0) {
        shortcut.erase(0, 3); // the same key on Linux
    }
    static const std::vector<std::string> shortcuts = {
        "Alt-SPACE",
        "Alt-TAB",
        "Alt-F1",
        "Alt-F2",
        "Alt-F4",
        "Alt-F5",
        "Alt-F6",
        "Alt-F7",
        "Alt-F8",
        "Alt-F10",
        "Alt-Shift-F6",
        "Alt-Shift-TAB",
        "Ctrl-Alt-TAB",
        "Ctrl-Alt-UP",
        "Ctrl-Alt-DOWN",
        "Ctrl-Alt-LEFT",
        "Ctrl-Alt-RIGHT",
        "Ctrl-Alt-D",
        "Ctrl-Alt-T",
        "Ctrl-Alt-DEL",
        "Ctrl-Alt-Shift-UP",
        "Ctrl-Alt-Shift-R",
        "Ctrl-Alt-Shift-DOWN",
        "Ctrl-Alt-Shift-LEFT",
        "Ctrl-Alt-Shift-RIGHT",
    };
    // Linux itself uses Ctrl+Alt and a function key
    return shortcut.rfind("Ctrl-Alt-F", 0) == 0 && shortcut.size() > 10
               ? true
               : std::find(shortcuts.begin(), shortcuts.end(), shortcut) != shortcuts.end();
}

inline const std::vector<Preset>& GetAll()
{
    static const std::vector<Preset> presets = {
        {"VS Code",
         {
             // Navigation
             {"ID_GOTO_ANYTHING", "Ctrl-Shift-P | F1 | Ctrl-Shift-A"},
             {"find_resource", "Ctrl-P"},
             {"find_symbol", "Ctrl-Shift-O"},
             {"find_workspace_symbol", "Ctrl-T"},
             {"goto_linenumber", "Ctrl-G"},
             {"goto_definition", "F12"},
             {"find_impl", "Ctrl-F12"},
             {"peek_definition", "Alt-F12"},
             {"peek_references", "Alt-Shift-F12"},
             {"call_hierarchy", "Alt-Shift-H"},
             {"lsp_find_references", "Shift-F12"},
             {"swap_files", "Alt-O"},
             {"id_backward", "Alt-LEFT"},
             {"id_forward", "Alt-RIGHT"},
             {"next_build_error", "F8"},
             {"previous_build_error", "Shift-F8"},
             {"git_next_change", "Alt-PGDN | Alt-F5"},
             {"git_previous_change", "Alt-PGUP | Alt-Shift-F5"},
             {"toggle_bookmark", "Ctrl-K Ctrl-K"},
             {"next_bookmark", "Ctrl-K Ctrl-N"},
             {"previous_bookmark", "Ctrl-K Ctrl-P"},
             // Code
             {"lsp_code_actions", "Ctrl-. | Alt-ENTER"},
             {"lsp_rename_symbol", "F2 | Shift-F6"},
             {"refactor_menu", "Ctrl-Shift-R"},
             {"generate_menu", "Alt-INS"},
             {"extract_function", "Ctrl-Alt-M"},
             {"extract_variable", "Ctrl-Alt-V"},
             {"format_source", "Alt-Shift-F | Ctrl-Alt-L"},
             {"format_selection", "Ctrl-K Ctrl-F"},
             {"surround_with", "Ctrl-Alt-J | Ctrl-Alt-T"},
             {"complete_statement", "Alt-Shift-ENTER"},
             // Editing
             {"ID_QUICK_ADD_NEXT", "Ctrl-D"},
             {"ID_QUICK_FIND_ALL", "Ctrl-Shift-L"},
             {"selection_to_multi_caret", "Alt-Shift-I"},
             {"caret_add_above", "Ctrl-Shift-UP | Ctrl-Alt-UP"},
             {"caret_add_below", "Ctrl-Shift-DOWN | Ctrl-Alt-DOWN"},
             {"expand_selection", "Alt-Shift-RIGHT"},
             {"shrink_selection", "Alt-Shift-LEFT"},
             {"select_line", "Ctrl-L"},
             {"delete_line", "Ctrl-Shift-K"},
             {"move_line_up", "Alt-UP"},
             {"move_line_down", "Alt-DOWN"},
             {"wxID_DUPLICATE", "Alt-Shift-DOWN"},
             {"insert_line_below", "Ctrl-ENTER"},
             {"insert_line_above", "Ctrl-Shift-ENTER"},
             {"comment_line", "Ctrl-/"},
             {"comment_lines", "Ctrl-K Ctrl-C"},
             {"uncomment_lines", "Ctrl-K Ctrl-U"},
             {"comment_selection", "Alt-Shift-A"},
             {"git_revert_change", "Ctrl-K Ctrl-R"},
             {"wxID_REDO", "Ctrl-Y | Ctrl-Shift-Z"},
             {"fold_current", "Ctrl-Shift-["},
             {"unfold_current", "Ctrl-Shift-]"},
             {"match_brace", "Ctrl-Shift-\\"},
             {"indent_line", "Ctrl-]"},
             {"outdent_line", "Ctrl-["},
             // Search
             {"id_find", "Ctrl-F"},
             {"id_replace", "Ctrl-H"},
             {"find_in_files", "Ctrl-Shift-F"},
             {"replace_in_files", "Ctrl-Shift-H"},
             {"next_fif_match", "F4"},
             {"previous_fif_match", "Shift-F4"},
             // Files and tabs
             {"open_folder", "Ctrl-K Ctrl-O"},
             {"open_recent", "Ctrl-R"},
             {"save_all", "Ctrl-K S"},
             {"close_file", "Ctrl-W | Ctrl-F4"},
             {"reopen_closed_tab", "Ctrl-Shift-T"},
             {"next_tab", "Ctrl-PGDN"},
             {"prev_tab", "Ctrl-PGUP"},
             {"keep_tab_open", "Ctrl-K ENTER"},
             {"pin_tab", "Ctrl-K Shift-ENTER"},
             {"split_editor", "Ctrl-\\"},
             {"wxID_EXIT", "Ctrl-Q"},
             // Views
             {"workspace_pane", "Ctrl-B"},
             {"show_explorer_view", "Ctrl-Shift-E"},
             {"show_source_control_view", "Ctrl-Shift-G"},
             {"debugger_pane", "Ctrl-Shift-D"},
             {"problems_pane", "Ctrl-Shift-M"},
             {"output_pane", "Ctrl-J"},
             {"show_terminal_pane", "Ctrl-`"},
             {"distraction_free_mode", "Ctrl-K Z"},
             {"word_wrap", "Alt-Z"},
             {"wxID_ZOOM_FIT", "Ctrl-0"},
             {"wxID_PREFERENCES", "Ctrl-,"},
             {"configure_accelerators", "Ctrl-K Ctrl-S"},
             // Build, run and debug
             {"build_workspace", "Ctrl-Shift-B"},
             {"build_active_project", "F7"},
             {"execute_no_debug", "Ctrl-F5"},
             {"start_debugger", "F5"},
             {"stop_debugger", "Shift-F5"},
             {"restart_debugger", "Ctrl-Shift-F5"},
             {"insert_breakpoint", "F9"},
             {"dbg_next", "F10"},
             {"dbg_stepin", "F11"},
             {"dbg_stepout", "Shift-F11"},
             // Plugins
             {"wxEVT_EXECUTE_SQL", "Ctrl-Alt-E"},
             // These have no shortcut, they are in the command palette
             {"wxID_PRINT", ""},
             {"transpose_lines", ""},
             {"insert_doxy_comment", ""},
             {"select_to_brace", ""},
             {"add_envvar", ""},
             {"refresh_file", ""},
             {"hide_tool_bar", ""},
             {"simple_word_completion", ""},
             {"grep_current_file", ""},
             {"to_upper", ""},
             {"to_lower", ""},
         }},
        {"Visual Studio",
         {
             // Navigation
             {"ID_GOTO_ANYTHING", "Ctrl-Q"},
             {"find_resource", "Ctrl-T"},
             {"find_symbol", "Alt-\\"},
             {"goto_linenumber", "Ctrl-G"},
             {"goto_definition", "F12"},
             {"find_impl", "Ctrl-F12"},
             {"peek_definition", "Alt-F12"},
             {"peek_references", "Alt-Shift-F12"},
             {"call_hierarchy", "Ctrl-K Ctrl-T"},
             {"lsp_find_references", "Shift-F12"},
             {"swap_files", "Ctrl-K Ctrl-O | Alt-O"},
             {"id_backward", "Alt-LEFT"},
             {"id_forward", "Alt-RIGHT"},
             {"next_build_error", "F8"},
             {"previous_build_error", "Shift-F8"},
             {"toggle_bookmark", "Ctrl-K Ctrl-K"},
             {"next_bookmark", "Ctrl-K Ctrl-N"},
             {"previous_bookmark", "Ctrl-K Ctrl-P"},
             // Code
             {"lsp_code_actions", "Ctrl-. | Alt-ENTER"},
             {"lsp_rename_symbol", "F2 | Ctrl-R Ctrl-R"},
             {"extract_function", "Ctrl-R Ctrl-M"},
             {"format_source", "Ctrl-K Ctrl-D"},
             {"format_selection", "Ctrl-K Ctrl-F"},
             {"surround_with", "Ctrl-K Ctrl-S"},
             {"insert_snippet", "Ctrl-K Ctrl-X"},
             // Editing
             {"ID_QUICK_ADD_NEXT", "Alt-Shift-."},
             {"ID_QUICK_FIND_ALL", "Alt-Shift-;"},
             {"caret_add_above", "Ctrl-Shift-UP | Ctrl-Alt-UP"},
             {"caret_add_below", "Ctrl-Shift-DOWN | Ctrl-Alt-DOWN"},
             {"expand_selection", "Alt-Shift-="},
             {"shrink_selection", "Alt-Shift--"},
             {"wxID_DUPLICATE", "Ctrl-D"},
             {"cut_line", "Ctrl-L"},
             {"delete_line", "Ctrl-Shift-L"},
             {"move_line_up", "Alt-UP"},
             {"move_line_down", "Alt-DOWN"},
             {"insert_line_above", "Ctrl-ENTER"},
             {"insert_line_below", "Ctrl-Shift-ENTER"},
             {"transpose_lines", "Alt-Shift-T"},
             {"comment_line", "Ctrl-/"},
             {"comment_lines", "Ctrl-K Ctrl-C"},
             {"uncomment_lines", "Ctrl-K Ctrl-U"},
             {"match_brace", "Ctrl-]"},
             {"select_to_brace", "Ctrl-Shift-]"},
             {"toggle_fold", "Ctrl-M Ctrl-M"},
             {"fold_current", "Ctrl-M Ctrl-S"},
             {"unfold_current", "Ctrl-M Ctrl-E"},
             {"fold_all", "Ctrl-M Ctrl-L"},
             {"wxID_REDO", "Ctrl-Y"},
             // Search
             {"id_find", "Ctrl-F"},
             {"id_replace", "Ctrl-H"},
             {"find_in_files", "Ctrl-Shift-F"},
             {"replace_in_files", "Ctrl-Shift-H"},
             // Files and tabs
             {"close_file", "Ctrl-F4"},
             {"save_all", "Ctrl-Shift-S"},
             {"save_file_as", ""},
             {"refresh_file", ""},
             {"open_folder", "Ctrl-Alt-Shift-O"},
             {"reopen_closed_tab", "Ctrl-K Ctrl-Z"},
             {"next_tab", "Ctrl-Alt-PGDN"},
             {"prev_tab", "Ctrl-Alt-PGUP"},
             // Views
             {"show_explorer_view", "Ctrl-Alt-L"},
             {"output_pane", "Ctrl-Alt-O"},
             {"problems_pane", "Ctrl-\\ Ctrl-E"},
             {"show_source_control_view", "Ctrl-0 Ctrl-G"},
             {"show_terminal_pane", "Ctrl-`"},
             {"word_wrap", "Ctrl-E Ctrl-W"},
             {"full_screen", "Alt-Shift-ENTER"},
             {"wxID_PREFERENCES", ""},
             {"wxID_ZOOM_FIT", ""},
             // Build, run and debug
             {"build_workspace", "Ctrl-Shift-B"},
             {"compile_active_file", "Ctrl-F7"},
             {"execute_no_debug", "Ctrl-F5"},
             {"start_debugger", "F5"},
             {"stop_debugger", "Shift-F5"},
             {"restart_debugger", "Ctrl-Shift-F5"},
             {"attach_debugger", "Ctrl-Alt-P"},
             {"insert_breakpoint", "F9"},
             {"dbg_next", "F10"},
             {"dbg_stepin", "F11"},
             {"dbg_stepout", "Shift-F11"},
             {"dbg_run_to_cursor", "Ctrl-F10"},
             // Plugins
             {"wxEVT_EXECUTE_SQL", "Ctrl-Alt-E"},
         }},
        {"CLion",
         {
             // Navigation
             {"ID_GOTO_ANYTHING", "Ctrl-Shift-A"},
             {"find_resource", "Ctrl-Shift-N"},
             {"find_symbol", "Ctrl-F12"},
             {"find_workspace_symbol", "Ctrl-Alt-Shift-N"},
             {"goto_linenumber", "Ctrl-G"},
             {"goto_definition", "Ctrl-B"},
             {"find_impl", "Ctrl-Alt-B"},
             {"peek_definition", "Ctrl-Shift-I"},
             {"peek_references", "Alt-Shift-F12 | Ctrl-Alt-F7"},
             {"call_hierarchy", "Ctrl-Alt-H"},
             {"lsp_find_references", "Alt-Shift-F7 | Alt-F7"},
             {"project_properties", ""},
             {"swap_files", "Ctrl-Alt-HOME"},
             {"id_backward", "Alt-Shift-LEFT | Ctrl-Alt-LEFT"},
             {"id_forward", "Alt-Shift-RIGHT | Ctrl-Alt-RIGHT"},
             {"next_build_error", "F2"},
             {"previous_build_error", "Shift-F2"},
             {"git_next_change", "Alt-PGDN | Ctrl-Alt-Shift-DOWN"},
             {"git_previous_change", "Alt-PGUP | Ctrl-Alt-Shift-UP"},
             {"toggle_bookmark", "F11"},
             // Code
             {"lsp_code_actions", "Alt-ENTER"},
             {"lsp_rename_symbol", "Shift-F6"},
             {"refactor_menu", "Ctrl-Alt-Shift-T"},
             {"generate_menu", "Alt-INS"},
             {"extract_function", "Ctrl-Alt-M"},
             {"extract_variable", "Ctrl-Alt-V"},
             {"format_source", "Ctrl-Alt-L"},
             {"surround_with", "Ctrl-Alt-J | Ctrl-Alt-T"},
             {"insert_snippet", "Ctrl-J"},
             {"complete_statement", "Ctrl-Shift-ENTER"},
             {"complete_word", "Ctrl-SPACE"},
             {"function_call_tip", "Ctrl-P"},
             // Editing
             {"ID_QUICK_ADD_NEXT", "Alt-J"},
             {"ID_QUICK_FIND_ALL", "Ctrl-Alt-Shift-J"},
             {"selection_to_multi_caret", "Alt-Shift-G"},
             {"expand_selection", "Ctrl-W"},
             {"shrink_selection", "Ctrl-Shift-W"},
             {"wxID_DUPLICATE", "Ctrl-D"},
             {"delete_line", "Ctrl-Y"},
             {"move_line_up", "Alt-Shift-UP"},
             {"move_line_down", "Alt-Shift-DOWN"},
             {"insert_line_below", "Ctrl-ENTER"},
             {"insert_line_above", "Ctrl-Alt-ENTER"},
             {"comment_line", "Ctrl-/"},
             {"comment_selection", "Ctrl-Shift-/"},
             {"git_revert_change", "Ctrl-Alt-Z"},
             {"match_brace", "Ctrl-Shift-M"},
             {"app_zoom_in", "Ctrl-Alt-="},
             {"app_zoom_out", "Ctrl-Alt--"},
             {"fold_current", "Ctrl--"},
             {"unfold_current", "Ctrl-="},
             {"fold_all", "Ctrl-Shift--"},
             {"toggle_fold", "Ctrl-."},
             {"wxID_REDO", "Ctrl-Shift-Z"},
             // Search
             {"id_find", "Ctrl-F"},
             {"id_replace", "Ctrl-R"},
             {"find_in_files", "Ctrl-Shift-F"},
             {"replace_in_files", "Ctrl-Shift-R"},
             {"next_fif_match", "Ctrl-Shift-DOWN | Ctrl-Alt-DOWN"},
             {"previous_fif_match", "Ctrl-Shift-UP | Ctrl-Alt-UP"},
             // Files and tabs
             {"close_file", "Ctrl-F4"},
             {"open_recent", "Ctrl-E"},
             {"next_tab", "Alt-RIGHT"},
             {"prev_tab", "Alt-LEFT"},
             {"wxID_EXIT", "Ctrl-Q"},
             // Views
             {"show_explorer_view", "Alt-1"},
             {"output_pane", "Alt-4"},
             {"debugger_pane", "Alt-5"},
             {"problems_pane", "Alt-6"},
             {"show_source_control_view", "Alt-9"},
             {"show_terminal_pane", "Alt-F12"},
             {"wxID_PREFERENCES", "Ctrl-Alt-S"},
             // Build, run and debug
             {"build_workspace", "Ctrl-F9"},
             {"compile_active_file", "Ctrl-Shift-F9"},
             {"execute_no_debug", "Shift-F10"},
             {"run_configurations", "Alt-Shift-F10"},
             {"run_current_file", "Ctrl-Shift-F10"},
             {"debug_current_file", "Alt-Shift-F9"},
             {"start_debugger", "F9"},
             {"stop_debugger", "Ctrl-F2"},
             {"restart_debugger", "Ctrl-F5"},
             {"attach_debugger", "Alt-Shift-F5 | Ctrl-Alt-F5"},
             {"insert_breakpoint", "Ctrl-F8"},
             {"dbg_next", "F8"},
             {"dbg_stepin", "F7"},
             {"dbg_stepout", "Shift-F8"},
             {"dbg_run_to_cursor", "Alt-F9"},
         }},
        {"CodeLite Classic", {}},
    };
    return presets;
}

/// Commands that are in the menus, but that are registered by a plugin or by a feature that may be missing. The menu
/// items of a command that nobody registered with AddAccelerator() are removed
inline const std::vector<const char*>& GetOptionalCommands()
{
    static const std::vector<const char*> commands = {
        // Plugins
        "format_selection",
        "format_source",
        "git_next_change",
        "git_previous_change",
        "lsp_code_actions",
        "lsp_find_references",
        "lsp_rename_symbol",
        "show_source_control_view",
        "expand_selection",
        "shrink_selection",
        "toggle_inlay_hints",
        "call_hierarchy",
        "peek_definition",
        "peek_references",
        // Reserved for features that are not there yet
        "complete_statement",
        "extract_function",
        "extract_variable",
        "insert_snippet",
        "surround_with",
    };
    return commands;
}
} // namespace KeymapPresets
