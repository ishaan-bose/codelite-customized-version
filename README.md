## Build Status

![macOS Build Status](https://github.com/eranif/codelite/actions/workflows/macos.yml/badge.svg)
![Linux Build Status](https://github.com/eranif/codelite/actions/workflows/ubuntu.yml/badge.svg)
![MSYS2 Build Status](https://github.com/eranif/codelite/actions/workflows/msys2.yml/badge.svg)

[![Join the chat on Gitter](https://badges.gitter.im/Join%20Chat.svg)](https://gitter.im/eranif/codelite?utm_source=badge&utm_medium=badge&utm_campaign=pr-badge&utm_content=badge)
[![Join Discord](https://img.shields.io/badge/Discord-Chat-7289DA?logo=discord&logoColor=white)](https://discord.gg/APgxRsnk2k)

---

> **This is a customised fork of CodeLite.** It adds many features of modern editors and a new look. See
> [What this fork adds](#what-this-fork-adds), [how to download and build it](#download-and-build-this-fork), or the
> [full documentation of the fork](docs/docs/fork/index.md).

# What is CodeLite?

CodeLite is a **free, open‑source, cross‑platform IDE** focused on C, C++, Rust, Python, Node.js, and PHP development. It runs natively on the three major desktop operating systems—**Windows, macOS, and Linux**—and delivers a consistent, productive experience across them all.

You can grab the latest pre‑built binaries for your platform on our **[download page][download]**. Those are the official CodeLite, without the changes of this fork. To get this fork, build it as described below.

Additional resources

- **[Official website][website]**
- **[Documentation][docs]**

---

# Building & Installation

## Download and build this fork

There are no ready-made packages of this fork, so you build it yourself. These steps are for **Ubuntu 24.04 or newer**, and similar
Debian-based systems. This is the only platform where the fork is tested. You need an internet connection and some patience: the first build
also builds wxWidgets, so it can take from several minutes to an hour, depending on your computer.

**1. Install what the build needs**

```bash
sudo apt update
sudo apt install build-essential git cmake libgtk-3-dev libssh-dev libsqlite3-dev \
                 libmariadb-dev libpq-dev libpcre2-dev bison flex universal-ctags \
                 libgl-dev libglew-dev fonts-noto
sudo fc-cache -fv
```

You do not need to install wxWidgets.

**2. Install the tools for completion and debugging** (CodeLite can also do this for you at the first start: `Set Up This Computer`)

```bash
sudo apt install clangd gdb
```

`clangd` gives completion and errors for C and C++ (version 16 or newer, and 20 or newer to see which functions a function
calls). `gdb` debugs C and C++. The Python tools and debugger are installed later from inside CodeLite, with
one button.

**3. Download the source code**

```bash
git clone https://github.com/ishaan-bose/codelite-customized-version.git
cd codelite-customized-version
git submodule update --init --recursive
```

Use `git clone`, not the "Download ZIP" button of GitHub. The ZIP file does not contain the submodules, so it cannot be built.

**4. Build**

```bash
./build.sh
```

**5. Install and start**

```bash
cd .build-release
sudo make install
codelite
```

The install step is necessary. Without it CodeLite does not find its files and does not start.

> **Do you have the normal CodeLite already?** This fork has the same program name and uses the same settings folder,
> `~/.codelite`. Remove the packaged version first (`sudo apt remove codelite`), and make a copy of `~/.codelite` if you want
> to go back later.

**Update to the newest version** (from the `codelite-customized-version` folder)

```bash
git pull
git submodule update --init --recursive
./build.sh --cmake
cd .build-release && sudo make install
```

**If something goes wrong**

| Problem | What to do |
|---|---|
| The build stops with an error about a missing file or package | Repeat steps 1 and 3, then run `./build.sh --cmake` |
| It still fails | Start again from zero: `./build.sh distclean`, then `./build.sh` |
| `codelite` ends at once and shows nothing | Run the install step (5) again |
| CodeLite starts but behaves wrongly, or does not start any more | `codelite --reset-session` (makes a backup) |
| No completion in C or C++ | Check that `clangd --version` works, then restart CodeLite |
| You want to remove it | `cd .build-release && sudo xargs rm -vf < install_manifest.txt` |

**Windows:** the GitHub action `msys2` builds an installer (the file `codelite-fork-installer` of a run). It is still being
tested and has known problems.

**macOS:** the fork was not tested there. You can try the steps in [BUILDING.md](BUILDING.md), with the address
of this repository in the `git clone` line.

## Official build guides

For more about building CodeLite, see **[BUILDING.md](BUILDING.md)** for the quick start and the `build.sh` options.
Detailed guides from the CodeLite project are also available for each supported platform:

- **[Windows][build-windows]**
- **[Linux][build-linux]**
- **[macOS][build-macos]**

---

### Quick Links

| Link | Description |
|------|-------------|
| **[website]** | Home page of CodeLite |
| **[download]** | Pre‑built binaries & installers |
| **[What this fork adds](docs/docs/fork/index.md)** | Full documentation of this fork |
| **[docs]** | Full documentation, tutorials, and API reference |
| **[BUILDING.md](BUILDING.md)** | How to build CodeLite from source (all platforms) |
| **[build-windows]** | Build from source on Windows |
| **[build-linux]** | Build from source on Linux |
| **[build-macos]** | Build from source on macOS |

---

# What this fork adds

A dense summary. Each title links to the full page. The keys are those of the default VS Code keymap.

- **[Set up this computer](docs/docs/fork/set-up.md)**: at the first start, one window installs what is missing for C++, Rust and AI agents.
  It has the commands for Ubuntu, Fedora, Arch and openSUSE, and you press Enter for everything that needs a password.
- **[C++ projects with libraries](docs/docs/fork/cpp-projects.md)**: a new C++ project is one name and one click. `F5` builds and
  starts it, Xmake downloads the libraries, and completion works at once. CodeLite sets up Xmake after one question.
- **[Add Library](docs/docs/fork/cpp-projects.md#add-a-library)**: search 2,165 C and C++ libraries, a bar above the code offers the one that is missing, see what is downloaded and how big it is,
  and click. Or press `Alt+Enter` on an `#include` that is not found.
- **[Rust projects](docs/docs/fork/rust-projects.md)**: one window sets up Rust, then a new project is one name and one click. `F5`, tests, Clippy
  and completion work at once. `Add Library` searches crates.io, the official list, live: versions, features, documentation and licence are shown.
- **[Completion and editing](docs/docs/fork/completion-and-editing.md)**: the list opens at the first letter, matches initials and
  parts of words, ranks better and shows the kind of each entry. Tab steps through the arguments, and the `#include` is added for you.
  Multiple cursors with Ctrl+Click and `Ctrl+D`, expand selection, go to definition with Alt+Click.
- **[Light bulbs](docs/docs/fork/problems-and-language-tools.md#quick-fixes)**: a bulb in the margin where CodeLite can fix or change the code, with one
  menu for all fixes and refactorings (Alt+Enter).
- **[Editor view](docs/docs/fork/editor-view.md)**: sticky scroll, coloured bracket pairs, inlay hints, unused code in grey,
  highlight of the symbol at the caret, peek definition and references (`Alt+F12`), Call Hierarchy (`Alt+Shift+H`).
- **[Git and local history](docs/docs/fork/git-and-history.md)**: change marks in the margin while you type, with a small
  diff and revert. A local history of every save, also for deleted files.
- **[Run and debug](docs/docs/fork/run-and-debug.md)**: `F5` and `Ctrl+F5` on a single C, C++ or Python file without a project,
  Run Configurations, logpoints, hit counts, values shown next to the code, Debug Console, breakpoints that you can drag.
- **[Problems and language tools](docs/docs/fork/problems-and-language-tools.md)**: one Problems list for live, build and run
  errors. clangd starts and refreshes by itself. Extra C++ checks, and formatting with your `.clang-format`.
- **[AI agents](docs/docs/AI/agent_host.md)** (Linux), off until you switch them on with `AI` > `Use AI`: Claude Code, Codex and OpenCode run in a lock (bubblewrap) that shows them only
  your project and only their own AI company. They can build, read errors, help you debug, rename symbols, look up and change options. Downloads ask you each time.
  In Xmake and Rust projects they can suggest a library, and you decide.
  Force Stop (`Ctrl+Alt+Shift+X`) ends everything, and changes can be undone. `Set Up This Computer` installs what they need.
- **[Python](docs/docs/fork/python.md)**: one button installs completion, the debugger and the tools. New projects with their
  own `.venv`, Add Library from pypi.org, run and debug of tests.
- **[Keyboard](docs/docs/fork/keyboard.md)**: VS Code, Visual Studio, CLion and CodeLite Classic keymaps, several shortcuts for one
  command, and two-step shortcuts.
- **[Menus](docs/docs/fork/menus.md)**: File, Edit, Selection, View, Go, Code, Build, Run, Debug, Tools, AI, Help. Rare entries are under
  `Additional`, and nothing is lost.
- **[Search and Command Palette](docs/docs/fork/search-and-palette.md)**: a find bar in the editor, a Search view in the side
  bar, and a palette for all commands, files, symbols and settings (`Ctrl+Shift+P`).
- **[Look](docs/docs/fork/look.md)**: 49 colour schemes for the app and the code, together or separate, that can follow the dark and light mode
  of the desktop. Zoom of the whole program from 80% to 200%, and new icons.
- **[Tabs, side bar and panels](docs/docs/fork/tabs-and-panels.md)**: preview and pinned tabs, drag a tab to split, a better file
  list, a clean bottom panel and status bar, and a new Welcome page.
- **[Mouse](docs/docs/fork/mouse.md)**: borders that are easy to grab, drags that you can cancel with Esc, and clear drop marks.
- **[Settings](docs/docs/fork/settings.md)**: one Settings window with a search box (`Ctrl+,`), and one style for all dialogs.
- **[Files and safety](docs/docs/fork/files-and-safety.md)**: changes and deletions by other programs are noticed, nothing is
  overwritten without a question, and encodings are kept.
- **[Reset](docs/docs/fork/files-and-safety.md#reset-codelite)**: `Help` > `Reset CodeLite...` starts fresh when something is broken, with a backup and undo.
  Also from a terminal: `codelite --reset-session`.
- **[Fixes](docs/docs/fork/fixes.md)**: a long list of fixed bugs, many of them also in base CodeLite, with the known open problems.
- **[For developers](docs/docs/fork/developers.md)**: where the new code is, and the rules for changing it.

---

[website]: https://codelite.org
[download]: https://codelite.org/support.php
[docs]: https://docs.codelite.org/
[build-windows]: https://docs.codelite.org/build/build_from_sources/#windows
[build-linux]: https://docs.codelite.org/build/build_from_sources/#linux
[build-macos]: https://docs.codelite.org/build/build_from_sources/#macos