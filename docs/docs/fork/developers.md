# For developers

## Where the new code is

| Area | Files |
|---|---|
| Completion ranking | `CodeLite/CompletionMatcher`, `Plugin/wxCodeCompletionBox*` |
| Placeholders | `CodeLite/SnippetParser`, `CodeLite/SnippetSession`, `Plugin/clSnippetManager` |
| New language server requests | `CodeLite/LSP/`: `CompletionResolve`, `DocumentHighlight`, `SelectionRange`, `InlayHint`, `PeekLocations`, `CallHierarchy` |
| Sticky scroll, brackets, hints, peek, multiple selection | `Plugin/EditorView/` |
| Git marks | `Plugins/git/GitChangeMarkers`, `GitChangePopup`, `Plugin/Diff/clLineDiff` |
| Local history | `Plugin/LocalHistory/` |
| Run and debug a file | `LiteEditor/RunDebugManager`, `LiteEditor/RunConfigurationDlg`, `Plugin/RunDebug/`, `Plugin/clDebuggerTerminal` |
| Breakpoints in debug adapter sessions | `Plugins/DebugAdapterClient/BreakpointsHelper`, `Plugin/Debugger/clBreakpointEvents` |
| Problems tab | `LiteEditor/ProblemsTab`, `Plugin/Problems/` |
| clangd settings and refresh | `Plugin/LSP/ClangdChecks`, `ClangdConfigWatcher.hpp`, `LSPManagerUpdates.cpp` |
| AI agents: the lock | `AgentGuard/` (read its `README.md` first), `CodeLite/clProcessLock.hpp` |
| AI agents: windows and tools | `Plugins/AgentHost/`. One file for each agent in `resources/agents/`, the allowed options and commands in `resources/settings.json` and `commands.json`, the help texts for the AI in `resources/help/`. An option with `? ` in front is changed only after a question. Everything that is not in these files is refused, and the reference file of the AI says "(user)". So add a new command or option there |
| Xmake projects | `Plugin/Xmake/`: `clXmake` (files, no windows, with unit tests) and `clXmakeProject` (reads and builds the open project). `LiteEditor/clNewProjectDlg`, `LiteEditor/clToolSetupDlg` (sets up Xmake, Rust, and "Set Up This Computer") |
| Package managers of Linux | `Plugin/clSystemPackages` (which one, and the install commands), `Runtime/cpp-libraries/system-packages.json` (the Ubuntu names on other systems) |
| Add Library | `Runtime/cpp-libraries/` (the list and the scripts, with an own README), `CodeLite/clLibraryCatalog` (reads and searches the list), `CodeLite/clXmakeFile` (changes `xmake.lua`), `LiteEditor/clAddLibraryDlg`, `LiteEditor/clLibraryInstaller`, `LiteEditor/clSizeTag` (the coloured size tag, also used for Rust) |
| Libraries in the side bar and above the code | `Plugin/clProjectLibraries` (the Libraries page of the side bar), `LiteEditor/MissingLibraryBar` (the bar), `Plugin/Xmake/clLibraryState` (what is on this computer). They read files only |
| Light bulbs and code actions | `Plugin/LSP/LSPManagerLightBulbs.cpp`, and `ChooseCodeAction` in `Plugin/LSP/LSPManager.cpp` |
| Rust projects | `Plugin/Rust/clCargo` (files, no windows) and `clCargoProject` (reads, builds and tests the open project, and asks if you trust it), `Plugin/Rust/clRustLocator` (finds Rust), `Plugin/LSP/RustAnalyzer` |
| Rust libraries | `Runtime/rust-libraries/` (scripts, and which libraries need packages of the system), `Plugin/Rust/clCrates` (reads the answers of crates.io and Cargo, with unit tests), `Plugin/Rust/clCrateInstaller` (downloads and adds), `LiteEditor/clCratesIo` (asks crates.io), `LiteEditor/clAddCrateDlg` |
| Python | `Plugin/LSP/PythonTools`, `Runtime/codelite-python-tools`, `LiteEditor/editorsettingspython` |
| Keymaps and running commands | `Plugin/Keyboard/clKeymapPresets.hpp`, `clKeyboardManager`, `clCommandRunner`, `clMenuShortcutText` |
| Command Palette | `Plugin/clCommandPalette`, `CodeLite/CommandMatcher`, `LiteEditor/PaletteSettings` |
| Search | `LiteEditor/FindBar`, `LiteEditor/SearchView`, `LiteEditor/SearchDataBuilder`, `CodeLite/TextFile` |
| Colours, zoom, dialogs | `Plugin/Theme/` |
| Tabs, drag, side bar, panels | `Plugin/aui/`, `Plugin/clDockingManager`, `Plugin/clSideBarCtrl`, `LiteEditor/output_pane` |
| Borders and drags | `Plugin/clSashGrabber`, `Plugin/clDragGuard.hpp` |
| Location bar, start panel, Settings button | `Plugin/clBreadcrumbs`, `Plugin/clStartPanel`, `Plugin/clMenuBarButton` |
| Settings window | `LiteEditor/options_dlg2`, `LiteEditor/editorsettings*`, `Plugin/clPropertiesPage` |

Removed: `FindAndReplaceDialog` (now `FindBar`), `GotoAnythingDlg` (now `clCommandPalette`), `optionsdialogbase2.wxcp` (the
Settings window is built in code).

## Rules

**A new command**

1. Register it with `clKeyboardManager::AddAccelerator()`.
2. If it needs a key, add it to each preset in `clKeymapPresets.hpp`. `"A | B"` means two shortcuts, `"Ctrl-K Ctrl-S"` two steps.
3. Add it to **both** `Runtime/rc/menu.xrc` and `menu.macos.xrc`. Rare entries go under `Additional`.
4. If a plugin registers it, add it to `GetOptionalCommands()`. The menu entry is then hidden when the plugin is off.
5. If it changes the code, check that `clCommandRunner` sees it as an edit command.
6. If it must work in the terminal, add it to `clBuiltinTerminalPane::GetFrameActions()`.

**Colours and sizes.** Never write a fixed colour or pixel size. Use `clTheme::Get(clThemeColour::...)`,
`clTheme::Get(clThemeSize::...)` and `clTheme::Scale()`. Use `clSystemSettings::GetColour()`, not `wxSystemSettings`.

**Rust libraries.** crates.io allows one request per second and wants a name in `User-Agent`: ask only through `clCratesIo`. Cargo runs a program that
the `.cargo/config.toml` of the current folder names. So with the AI on, downloads happen outside the lock in a small project that CodeLite writes
(`~/.codelite/rust-download`), and `cargo add --offline` then runs in the lock. Start everything else in the lock with `CARGO_NET_OFFLINE=true`: without it Cargo waits
for the closed internet and blocks the other Cargo programs. To add a library that needs packages of the system, put it into
`Runtime/rust-libraries/system-packages.json`.

**Xmake.** Read a project only with the script in `clXmakeProject.cpp`: it uses an own settings folder and no internet. Options
such as `--policies=network.mode:private` stay in `.xmake` of the project when they are used there. Give each command
`</dev/null`, or it can wait for an answer. A new version of Xmake needs a new `kVersion` in `clXmake.hpp` and a new checksum in
`clToolSetupDlg.cpp`.

**A new setting.** Use `AddProperty()`, then `Describe()` with a short text and search words, `SetRange()` for a number, and
`MoveToAdditional()` for a rare one.

**A new dialog.** `clDialogStyle` gives it the buttons, the size and the position by itself. Give sizer borders without the zoom.

**Files in their own encoding.** Use `CodeLite/TextFile` to read and write.

**Drags.** Use `clDragGuard`, so that the drag ends when the release of the button is lost.

**Shortcuts.** The first key of a command must not be one that GNOME uses: see `IsSystemShortcut` in `clKeymapPresets.hpp`. A
unit test checks it.

**New files in `~/.codelite`.** Reset Everything moves all of them away, except the project data in
`clStateReset::GetProjectData()`. Add a file there if it is about the projects of the user.

**Painting.** Do not repaint or change titles directly in a "text changed" handler of the editor. Use `CallAfter`.

## Reserved numbers in the editor component

| Kind | Numbers |
|---|---|
| Markers | 0 run icon, 1-2 logpoints, 3-7 bookmarks, 8-14 breakpoints, 15-18 lines, errors and warnings, 19 breakpoint under the mouse, 20-21 light bulbs, 22-24 git. None is free |
| Indicators | 20-21 symbol at the caret, 22-25 bracket colours, 26 unused code |
| Margins | 0 folding, 1 line numbers, 2 git, 3 breakpoints and bookmarks, 4 run icon, 5 light bulb, 6 separator |

New markers must be made empty in the minimap (`LiteEditor/mainbook.cpp`).

## Files that the program writes

All are in `~/.codelite`.

| Path | What it is |
|---|---|
| `config/codelite.conf` | Most settings. The colours and the zoom are the keys `theme/...` |
| `config/keybindings.conf` | Shortcuts and the name of the keymap |
| `config/run-configurations.json` | Run Configurations |
| `local-history/` | Local history |
| `python-tools/` | basedpyright and ruff |
| `clangd-config/clangd/config.yaml` | Written for clangd. Do not edit it |
| `run/` | Programs that were built from single files |
| `reset-backups/` | What `Reset CodeLite` moved away. `reset.json` in each folder says where everything belongs |
| `agent/` | AI agents: a home folder for each agent, the limits of each project, safe points. Keys are not here but in the password store of the desktop |

## Tests

```bash
./build.sh --tests
(cd .build-release && ctest --output-on-failure)
```

New unit tests are in `Tests/CodeliteTest` (completion, placeholders, palette, replace, call hierarchy) and `Tests/PluginTest`
(editor view, local history, problems, Python, run and debug, automatic setup, keys and selection).

- `AgentGuard/tests/` has a "rogue agent" that tries to leave the lock of the AI agents. Run it after each change in `AgentGuard/`.
- `scripts/screen-test/` runs CodeLite on a virtual screen, sends keys and clicks, and takes pictures.
- `scripts/reachability/` checks that no command, menu entry or setting became unreachable.

## Licences of added files

- Icons in `svgs/line/`: Lucide, licence in the folder.
- New colour schemes: `codelite-generate-themes/themes/LICENSES.txt`.
