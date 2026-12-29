# Menus

The menu bar has twelve menus. They have the order and the names that VS Code and Visual Studio users expect.

| Menu | What is in it |
|---|---|
| File | New, open, recent files, workspaces and projects, save, **Local History**, **Preferences**, close, reopen |
| Edit | Undo, clipboard, find and replace. Comments, `Line` and `Text` are in `Additional` |
| Selection | Everything about selections and multiple cursors |
| View | Command Palette, side bar views, panels, `Appearance`, split, layout. Word wrap and `Folding` are in `Additional` |
| Go | Back and forward, files, symbols, definition, references, peek, call hierarchy, problems, changes, bookmarks, tabs |
| Code | Quick fix, rename, refactor, generate, format, completion |
| Build | `Add Library...` (C++ and Rust), build, clean, compile, configurations. Clippy for Rust is in `Additional` |
| Run | Run the project or the current file, run all tests (Rust), stop the program, Run Configurations |
| Debug | Start and stop debugging, steps, breakpoints, `Debug Windows` |
| Tools | `Set Up This Computer...`, `Set Up Xmake...`, `Set Up Rust...`, and the plugins Git, Source Code Formatter, Language Server and Remoty. The other plugins are in `Additional` |
| AI | `Use AI` (off at first, the other entries are grey until then), `Use AI in This Project`, starting an agent, `Force Stop`, changes, and settings. See [AI agents](../AI/agent_host.md) |
| Help | Shortcuts, setup wizard, Reset CodeLite, About |

A **Settings** button is between `Edit` and `Selection` in the menu bar (on Linux. On other systems it is in the main toolbar).

## The rule for rare entries

Entries that people rarely need are in a sub-menu named **Additional**, at the bottom of the same menu. Nothing was
removed. The Command Palette (++ctrl+shift+p++) also finds every entry, and most old names work there too, for example
"Goto Anything" or "Colours and Fonts".

An entry is hidden when it cannot work, for example the language server commands when that plugin is off.

## From base CodeLite: where is it now?

| Base CodeLite | Now |
|---|---|
| **Settings** menu | `File` > `Preferences` |
| Settings > Preferences | `File` > `Preferences` > `Settings...` |
| Settings > Colours and Fonts | `File` > `Preferences` > `Theme and Fonts...` |
| Settings > Build Settings | `File` > `Preferences` > `Compilers and Toolchains...` |
| Settings > Code Completion | `File` > `Preferences` > `Code Intelligence...` |
| Settings > GDB Settings, Debug Adapter Client, Environment Variables, Edit CodeLite's Lua Script | `File` > `Preferences` > `Additional` |
| **Plugins** menu | `Tools`. Most plugins are in `Tools` > `Additional` |
| Plugins that only have settings | `Tools` > `Additional` > `Plugin Settings` |
| **PHP** menu | `Tools` > `Additional` > `PHP` |
| **Debugger** menu | `Debug` |
| Debugger > Attach, Core dump, Quick Debug, Jump to line, Instruction steps | `Debug` > `Additional` |
| Debugger > GDB Windows | `Debug` > `Debug Windows` |
| Edit > comments, line and text commands | `Edit` > `Additional` |
| View > Word Wrap, folding | `View` > `Additional` |
| **Search** menu: find and replace | `Edit`, and `Edit` > `More Find Commands` |
| Search > Go To, Bookmarks, Find Resource, Find Symbol, Quick Outline | `Go` |
| Search > Goto Anything | `View` > `Command Palette...` |
| Search > web search | `Edit` > `More Find Commands` > `Additional` |
| Find in Files, the old window | `Edit` > `More Find Commands` > `Find in Files Window...` |
| Edit > Match Brace | `Go` > `Additional` > `Go to Bracket` |
| Edit > Select to Brace, Select All, Split selection into lines | `Selection` |
| Edit > Code Complete, Complete Word, Display Function Calltip | `Code` |
| Edit > Highlight selected word | `View` > `Additional` |
| View > Show Whitespace, Display EOL, Main ToolBar Orientation | `View` > `Additional` |
| View > Zoom, Minimap, bars, Full Screen, Minimal View (now `Zen Mode`) | `View` > `Appearance` |
| View > Next tab, Previous tab | `Go` > `Tabs` |
| View > Restore Layout | `View` > `Reset Layout` |
| Build > Next Build Error | `Go` > `Next Problem` |
| Build > Run | `Run` > `Run Without Debugging` |
| Build > Rebuild Workspace, Clean Workspace, Batch Build, Compile Current File's Project | `Build` > `Additional` |
| File > workspace entries | `File` > `Workspace` |
| File > Reload File, Duplicate Tab | Right-click on the tab > `Additional` |
| File > Print, Page Setup | Command Palette |

## New entries

- `File`: Open Folder, Local History, Reopen Closed Tab
- `Edit`: Replace in Files, Insert Line Above and Below, Indent and Outdent Line
- `Selection`: Expand, Shrink, Add Cursor Above and Below, Select Line
- `View`: Explorer, Search, Source Control, Run and Debug, Problems, Inlay Hints, Zoom of the whole app, Fold, Unfold,
  Split Editor
- `Go`: Go to Symbol in Workspace, Peek Definition, Peek References, Show Call Hierarchy, Previous Problem, Next and
  Previous Change
- `Code`: Format Selection
- `Run`: Run Current File, Run Configurations
- `Debug`: Debug Current File, Logpoint, Hit Count

`Split Editor` moves the current tab to a new group, so it needs two open tabs.

## Right-click menus

- **Editor**: shorter. It has go to, find references, peek, call hierarchy, rename, quick fix, refactor, generate,
  clipboard, format selection, breakpoint, run to cursor and the Command Palette.
- **Editor tab**: works on the tab that you clicked, not on the active one. New: `Keep Open`, `Pin Tab`, `Reopen Closed Tab`,
  `Split Editor`. `Save` is there only when the file has changes. Rare entries are in `Additional`.
- **Explorer**: the same order for files and folders. New: `Undo Move` and `Restore a deleted file...`.
- **C++ workspace**: `Preprocess`, `Exclude from Build`, the background colours and `Workspace Editor Preferences` are in
  `Additional`.
- **Margin of the editor**: new entries for logpoints and hit counts.

Lua scripts that use the old menu names still work.
