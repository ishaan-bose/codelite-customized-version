# Problems and language tools

## Problems tab

++ctrl+shift+m++ or `View` > `Problems` opens one list with three kinds of problems:

| Column "From" | What it is |
|---|---|
| The language server (for example clangd) | Errors, warnings and hints in the **open files**, while you type |
| Build log | Errors and warnings of the **last build**, also of files that are not open |
| Last run | The error that stopped the last program: a Python exception, a failed C or C++ `assert()`, or a message of the undefined behaviour sanitizer |

- Click a row, or select it and press ++enter++, to go to the code.
- The buttons show or hide errors, warnings and hints, and `This file only`. The field filters by text or by file name.
- Right-click to go to the code, copy a row or copy all rows.
- An error that clangd and the build both report is in the list once.
- At most 1000 rows are shown.
- The status bar has the number of errors and warnings. Click it to open the tab.

**Limits:** clangd checks only open files. The "Last run" error is found only for programs that were started with Run, not in
the debugger.

In the editor, an error has a red wavy line under it and a warning has a yellow one, for example under an `#include` whose file
is not found. The arrow at the left of the line is still there too.

## More checks for C and C++

These switches are in `Settings` > `Code` > `Checks while you type`, in the `Additional` part. All are **off** by default.
clangd starts again when you change them.

| Switch | What it finds |
|---|---|
| C++: missing includes | A name is used, but its header is not included in this file |
| C++: more possible bugs | clang-tidy group `bugprone` |
| C++: slow code | clang-tidy group `performance` |
| C++: modern C++ style | clang-tidy group `modernize` |

A few checks that report normal code all the time are left out.

You do not need a configuration file. If you have one (`~/.config/clangd/config.yaml`, `.clangd`, `.clang-tidy`), it is
still used and never changed. CodeLite writes its own file, `~/.codelite/clangd-config/clangd/config.yaml`, puts your file at
the end of it, and only clangd sees it. The switches work on Linux and for local files.

## clangd updates by itself

- When `compile_commands.json`, `compile_flags.txt` or `.clangd` changes, clangd starts again after 2 to 4 seconds.
- When a missing header appears, or a header is changed by another program, the errors are updated within about 10 seconds.
- A folder workspace writes `compile_flags.txt` again when its settings change. A file that you edited by hand is never
  overwritten.
- clangd is started for single files, and it is added when no configured server knows C++.
- After a restart, all open tabs are checked again.

CodeLite does not add folders named `include` by itself.

## .clang-format

- Formatting uses the nearest `.clang-format` file, as before.
- New: the **indentation while you type** follows this file too, and the status bar shows which file was used.
- Switch: `Settings` > `Code` > `Use the .clang-format file` (on). When it is off, the LLVM style is used.

## Underlines

| Colour | Meaning |
|---|---|
| Red | An error that you fix yourself |
| Magenta (pink-purple) | An error with a fix that CodeLite trusts: a missing include, import or library, a misspelt name, or a missing `;` |
| Yellow, thinner | A warning |

Put the mouse on an underlined word to read the message. When there is a fix, click the message to see it.

## Quick fixes

A **light bulb** right beside the code of an underlined line tells that CodeLite can do something:

- A **filled** bulb: there is a fix for a problem in this line, for example `change 'Bitboard' to 'BitBoard'`.
- An **empty** bulb, only in the line of the caret: there is no fix, but the code there can be changed.

Lines without an underline get no bulb. ++alt+enter++ works on every line.

Click the bulb, or press ++alt+enter++ or ++ctrl+period++, to open a menu below the line. The fixes come first, then the
refactorings, then what changes the whole file. The first entry is selected, so ++enter++ takes it. The menu also has the fixes for
the other problems in the same line. A click on the red or yellow arrow shows only the fixes.

If you type before the menu is ready, nothing is changed. `Settings` > `Code` > `Light bulb for fixes` hides the bulbs; the
keys still work.

## When a language server fails

- A server that stops is started again. One failed request does not restart it.
- If it stops too often, a message appears with **Start again** and **Settings...** (and **Install again** for the Python
  tools). It appears only when a file of this language is open.
- `Tools` > `Language Server` > `Restart Language Servers` starts all of them again.
- A restart of one server does not remove the problems of the others.

## Several servers for one file

A server can be a "helper". It adds problems, quick fixes and formatting to the main server of the file. Python uses this:
basedpyright is the main server and ruff is the helper.
