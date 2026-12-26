# What this fork adds to CodeLite

This repository is a personal fork of [CodeLite](https://github.com/eranif/codelite). It keeps the small, quick feel
of CodeLite and adds the parts of modern editors (VS Code, Visual Studio, CLion) that are worth having.

These pages describe **everything that is different from base CodeLite**. "Base CodeLite" means commit `fb6a8143b`
(CodeLite 19 in development), the last commit before the work on this fork started.

- The target is **Linux**. The tests were done on Ubuntu. Windows and macOS builds were not tested.
- The shortcuts in these pages are the ones of the default **VS Code** keymap. The other keymaps are in
  [Keyboard shortcuts](keyboard.md).
- Kiro CLI was removed from the AI agents. Nothing else was removed on purpose. If an entry is not where it was, look in [Menus](menus.md), or type its name in the
  Command Palette (++ctrl+shift+p++).

## The pages

| Page | What is in it |
|---|---|
| [Set up this computer](set-up.md) | One window that installs what is missing for C++, Rust and AI agents. Ubuntu, Fedora, Arch, openSUSE |
| [C++ projects with libraries](cpp-projects.md) | New C++ projects with Xmake: ready to run, libraries are downloaded for you. `Add Library...` with 2,177 libraries |
| [Rust projects with libraries](rust-projects.md) | New Rust projects with Cargo, one-click setup, `Add Library...` with the official list crates.io, tests, Clippy |
| [Completion and editing](completion-and-editing.md) | Completion list, placeholders, automatic `#include`, multiple cursors, selection, go to definition |
| [Editor view](editor-view.md) | Sticky scroll, bracket colours, inlay hints, grey unused code, symbol highlight, margins, peek, call hierarchy |
| [Git changes and local history](git-and-history.md) | Change marks in the margin, revert, Source Control view, older versions of your files |
| [Run and debug](run-and-debug.md) | Run one file without a project, Run Configurations, logpoints, hit counts, inline values, Debug Console |
| [Problems and language tools](problems-and-language-tools.md) | Problems tab, clangd switches, automatic clangd refresh, `.clang-format`, language server rules |
| [AI agents](../AI/agent_host.md) | Claude Code, Codex and OpenCode in a lock, off until you switch it on, Force Stop, undo, what the AI can and cannot do (Linux) |
| [Python](python.md) | Completion, checks, quick fixes, formatting and virtual environments with one click |
| [Keyboard shortcuts](keyboard.md) | Four keymaps, two-step shortcuts, full table of keys |
| [Menus](menus.md) | The twelve menus, where the old entries are, right-click menus |
| [Search and Command Palette](search-and-palette.md) | Find bar, Search view, replace in files, Command Palette |
| [Colours, zoom and look](look.md) | 49 colour schemes, whole-app zoom, icons, fonts |
| [Tabs, side bar and panels](tabs-and-panels.md) | Preview and pinned tabs, drag to split, file list, bottom panel, status bar, Welcome page |
| [Mouse](mouse.md) | Easy borders, drag rules, what each click does |
| [Settings and dialogs](settings.md) | The new Settings window and every option in it, dialog style |
| [Files and safety](files-and-safety.md) | Changes by other programs, deleted files, encodings |
| [List of fixes](fixes.md) | Every bug that was fixed, by area |
| [For developers](developers.md) | New source files, rules, reserved numbers, tests, data files |

## The biggest differences at a glance

| | Base CodeLite | This fork |
|---|---|---|
| First start | The language server plugin is off, so completion is only a word list | Language server, Smart Completion, Git, debugger and formatter plugins are switched on once |
| Completion | Needs more typing, inserts plain text | Opens at the first letter, matches initials, fills in arguments, adds `#include` |
| A new C++ project | Choose a workspace, a project type, a compiler and a debugger | One window: a name and `Create`, then ++f5++. Xmake downloads the libraries |
| Rust | A plugin with its own menu, and you set up the tools yourself | A part of CodeLite: one window sets up Rust, then ++f5++, completion, tests and `Add Library...` work |
| One source file | Needs a project, or the Quick Debug window | ++f5++ and ++ctrl+f5++ work on the open file |
| Git | A Git view | Also marks in the margin while you type, with revert |
| Undo after a mistake | Undo while the file is open | Also a local history of each save, also for deleted files |
| Errors | In the text and in the build log | Also one Problems list for live, build and run errors |
| AI agents | Run with all your rights, in a terminal tab | Run in a lock with only your project, with tools for CodeLite, Force Stop and undo. Off until you switch it on in the `AI` menu |
| Python | You set up a language server yourself | One button installs everything |
| Shortcuts | One key for each command | Several keys, two-step keys, four keymaps |
| Menus | File, Edit, View, Search, Build, Debugger, Plugins, Settings, Help | File, Edit, Selection, View, Go, Code, Build, Run, Debug, Tools, AI, Help |
| Colours | Editor theme only, the window follows the desktop | One scheme for the whole program, or separate schemes for the app and the code |
| Zoom | Only the code | The whole program, 80% to 200% |
| Find | A small floating window | A bar in the editor, and a Search view in the side bar |
| Settings | Twelve tabs, no search | A page list with a search box |
| When something is broken | Delete `~/.codelite` by hand | `Help` > `Reset CodeLite...`, with a backup and undo |
| New versions | Asks the CodeLite website | Never asks, see [Files and safety](files-and-safety.md) |
| Tabs | Normal tabs | Preview tabs, pinned tabs, drag to split |

## Defaults that changed

These are the things that can surprise you if you know base CodeLite:

- The default keymap is **VS Code**. Shortcuts that you changed yourself are kept.
- The default colours are **VS Code Dark**, for the whole program.
- ++ctrl+equal++ and ++ctrl+minus++ zoom the **whole program**, not only the code. ++ctrl+0++ still resets the code.
- One click on a file in the file list opens it, in a preview tab.
- The folding margin is on.
- Dragging a breakpoint moves it. Base CodeLite needed ++shift++.
- With no workspace open, ++f5++ debugs the open C, C++ or Python file. It opened the Quick Debug window before. That
  window is still in `Debug` > `Additional`.
- New users start with UTF-8, and with "case sensitive" and "whole word" off in the search.
- The columns in the status bar count from 1, not from 0.
- The minimum number of letters for the completion list is 1. A saved value of 3 (the old default) is changed once.
- On Linux the program always uses X11 (XWayland on a Wayland desktop), because Wayland does not let a program place its
  own popups. Start it with `GDK_BACKEND=wayland` to use Wayland.
- `Step into my code only` is on in the gdb debugger.

## What this fork does not do

- Git in the editor only shows things, and does small safe changes such as reverting one change. For anything bigger, use
  a terminal.
- There are no snippets of your own, no "extract function" and no "surround with" yet. Their shortcuts are reserved.
- Remote (SSH) files have no git marks and no local history, and most new features were not tested on them.
