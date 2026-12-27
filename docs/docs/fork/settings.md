# Settings and dialogs

## The Settings window

Open it with ++ctrl+comma++, the **Settings** button at the right end of the menu bar, or `File` > `Preferences` >
`Settings...`. It replaces the window with twelve tabs.

- **Search box** at the top. It searches the names, the short texts and extra words. A number next to each page shows how many
  options were found. Options under `Additional` are found too.
- **Page list** at the left.
- **A short text** under most options.
- A click anywhere on a row changes a check box or opens the value.
- Rare options are under **Additional** at the end of each page. Click that line to open it.
- ++escape++ closes the window. If there are changes, CodeLite asks first.
- Numbers have a smallest and a largest value, so an impossible value cannot be saved.
- Settings that need a restart say so in their text.
- The Command Palette finds each option and opens the window at it.

## All options by page

Options marked **new** do not exist in base CodeLite. The others only moved, or have a clearer name. `(A)` means that the option
is under `Additional`.

### Appearance

| Option | Notes |
|---|---|
| **new** App colours, Code editor colours | See [Colours](look.md) |
| **new** Dark system, Light system | The schemes for "Follow the system" |
| **new** Zoom of the whole app | 80% to 200% |
| **new** Row height in lists | Compact or Comfortable |
| **new** Interface font | With a button to go back to the font of the desktop |
| Height, Sidebar buttons position, Output tabs orientation, Show close button on tabs, Dir parts in tab label | Tabs. "Output tabs orientation" did nothing in base CodeLite |
| Status bar fields (A) | Line number, column, number of lines, position, length, selected characters and lines |
| Space between button groups (A), Frame title (A), Show splashscreen (A) | |

### Editor

| Option | Notes |
|---|---|
| Line numbers, current line number, relative line numbers | |
| Indentation lines, Matching braces, Modified lines | |
| **new** Bracket pairs, a colour for each level | On |
| **new** Git changes in the margin | On |
| **new** Parameter names and types | Inlay hints. On |
| **new** Keep the current function and blocks at the top | Sticky scroll. On |
| Caret line, right margin indicator, debugger line, whitespace, line spacing | |
| Smart brackets and quotes, copy without a selection, semicolon shift, wrap the selection | |
| Zoom with the mouse wheel, indent line comments | |
| Caret and scrolling | Blink and width of the caret are (A) |
| Folding | "Show folding margin" is now on |
| Symbol margin, bookmarks, highlight matches | |

### Files and Saving

| Option | Notes |
|---|---|
| Trim on save (three options), end of line at the end of the file | |
| **new** Keep a local history of the files that I save | On |
| File text encoding | UTF-8 for new users |
| Load last session on startup | |
| Resolve symlinks (A), only one instance (A), language of the program (A) | |

### Code

| Option | Notes |
|---|---|
| Comments: ++enter++ in C and C++ comments | |
| **new** Go to definition with | Alt+Click, Ctrl+Click or Ctrl+Alt+Click. Replaces two check boxes |
| Doc comment templates (A) | |
| **new** Show unused code in grey | On |
| **new** Light bulb for fixes | On |
| **new** Offer missing libraries | On |
| **new** C++: missing includes, more possible bugs, slow code, modern C++ style (A) | All off. See [Problems](problems-and-language-tools.md#more-checks-for-c-and-c) |
| Indentation: smart indentation, tabs, widths | |
| **new** Use the .clang-format file | On |
| **new** Python tools, types, style warnings, Python program, format, format on save, longest line | See [Python](python.md#settings) |

### Tabs and Search

| Option | Notes |
|---|---|
| Mouse scroll switches tabs | Did nothing in base CodeLite, works now |
| **new** Use preview tabs | On |
| **new** Open files with | Single click or double click |
| Sort tab file list, Ctrl+TAB, hide main tab bar | |
| Search options | |
| Hide the bottom panel when I click in the code | One clear switch. The list of exceptions is (A) |

### Terminal

`Choose your terminal`: the program for terminal windows outside CodeLite.

### System

Web search address (A), clear or show the Output tab before a program starts, log file (A), clear the
history, ask again the questions that you answered with "Do not show again".

### More Settings

Buttons for the settings that have their own window: Keyboard Shortcuts, Theme and Fonts, Compilers and Toolchains, Code
Intelligence, GDB Debugger, Debug Adapter Client, Environment Variables, Manage Plugins.

## One style for all dialogs

- The main button has the accent colour, and the buttons have the same order everywhere.
- ++escape++ closes every dialog. ++enter++ presses the main button.
- The first text field has the keyboard when a dialog opens, so you can type at once.
- A dialog opens in the middle of the main window, is never larger than the screen, and remembers its size.
- The title of a window is the same as its menu entry. For example, "Build Settings" is now "Compilers and Toolchains".
- **New Project** starts with useful choices: a console program, built with g++.

## Theme and Fonts

This window still exists for the font of the code, the colour of each kind of word, and for importing themes. It now keeps the
new colours after `Apply`, also when you go from dark to light.
