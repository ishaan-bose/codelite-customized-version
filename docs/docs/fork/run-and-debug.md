# Run and debug

## One file, no project

Open a C, C++, Rust or Python file and press:

| Key | What it does |
|---|---|
| ++f7++ | Build the file (C, C++ and Rust) |
| ++ctrl+f5++ | Build and run it in the Terminal panel |
| ++f5++ | Build and debug it |
| ++shift+f5++ | Stop debugging |

- The default options are `-g -O0 -Wall`, and also `-std=c++20` for C++. `-lm` and `-pthread` are added.
- The program is written to `~/.codelite/run/`, not next to your code.
- Only this one file is compiled. If your program has several `.cpp` files, make a project.
- With no breakpoint in the file, the debugger stops at `main`. A Python file without a `main` function runs to the end.
- Each file has its own `Run:` tab. If two files have the same name, the tab also shows the folder.
- If a compiler, Python or `debugpy` is missing, a message shows the command that installs it.

### When is the file used, and when the project?

| What is open | ++f5++ and ++ctrl+f5++ start |
|---|---|
| Nothing | The open file |
| A folder with no program set | The open file |
| A folder with a program set | The program of the folder |
| A folder with an `xmake.lua` | The program of the project, after a build. See [C++ projects](cpp-projects.md) |
| A folder with a `Cargo.toml` | The program of the project, after a build. See [Rust projects](rust-projects.md) |
| A C++ workspace, and the file is in one of its projects | The active project |
| A C++ workspace, and the file is a Python file or has a `main` function, but is in no project | The open file |
| `Current file` is chosen in Run Configurations | The open file |

`Run` > `Run Current File` and `Debug` > `Debug Current File` always use the open file. Only a file that belongs to an open
Xmake or Rust project starts the project: without the other files and the libraries it would not build.

### The program of a folder

It is in the `Program` box of the workspace settings (++ctrl+alt+comma++, then `General`). The AI agent can also set it when it prepares your project.
++ctrl+f5++ runs it in a `Run:` tab of the Terminal panel. If the program or its working directory does not exist, a message
shows the path and what to do. To run the open file again, clear the `Program` box.

## The run icon

A green arrow is next to `main()`, or next to `if __name__ == "__main__"` in Python. A click opens a menu with Run, Debug,
Run Configurations and Toggle Breakpoint.

## Run Configurations

`Run` > `Run Configurations...` has these fields. They are saved **for each file**.

| Field | What it is |
|---|---|
| Run and debug | `Current file` or `Active project` |
| Arguments | What the program gets on its command line |
| Working directory | Empty: the folder of the file |
| Environment | One `NAME=value` on each line |
| Compiler options | Replaces the default options. Libraries (`-l...`) can be here too |
| Step into my code only | See below. For the whole program |
| Show the values of variables in the editor | See below. For the whole program |

A project keeps its own settings. The values are in `~/.codelite/config/run-configurations.json`, and they follow a file
or folder that is renamed in CodeLite.

## Debugging Python

- CodeLite has its own copy of `debugpy`, see [Python](python.md#set-up). No `sudo`, and the Python version of the
  environment does not matter.
- The window is not blocked while the debugger starts, and you can stop it during this time.

## Breakpoints

- ++f9++ or a click in the margin adds or removes one. A pale circle under the mouse shows where a click adds it. **Drag** it to move it, also while you debug.
- **Logpoint**: prints a message and does not stop. Write expressions in braces, for example `i is {i}`. Use `{{` and
  `}}` for real braces. Its mark is a rounded box, not a circle.
- **Hit count**: stops only from that hit on. `5` skips the first 4 hits.
- Breakpoints with a condition or a hit count are a red circle with a plus.
- The commands are in the right-click menu of the margin and in `Debug` > `Breakpoints`.
- Breakpoints are saved also when no workspace is open. They follow added lines and renamed files.
- You can add, change, switch off and remove all kinds of breakpoints **during** a Python session.

**Limit:** lldb ignores logpoints and hit counts, and CodeLite shows a message about it. Use gdb for C and C++.

## While the program is stopped

- **Inline values**: the values of the variables are at the end of the lines of the current function.
  Switch: `Toggle Inline Variable Values` in the Command Palette.
- **Debug Console**: a tab where you type an expression and see its value. With gdb, `-exec <command>` runs a gdb command.
- **Step into my code only**: ++f11++ does not go into the C++ library and the system headers. On by default.
  Switch: `Toggle Step Into My Code Only` in the Command Palette. For Python, `debugpy` already does this.
- **Assembly** (C, C++, Rust): the `Disassemble` tab shows the whole current function, with `<+offset>` and the current line.
- **Locals** shows the types without opening each entry.
- The **debugger toolbar** floats above the code. Drag its left edge to move it. CodeLite remembers the place.
- The program runs in a **Debug** tab of the Terminal panel. There is no extra terminal window, and `xterm` is not needed.
- `Debugging` in the status bar shows that a session runs. Click it to open the debugger.

## Terminal

- `+` starts a new terminal in the folder of the workspace. If this folder does not exist any more, the folder of the open
  file or your home folder is used.
- If the shell ends by itself, the tab stays open and shows the shell and the folder.
- The terminal has the colours of the app. Choose other colours in `...` > `Colours`.
- The debugger keys also work while the terminal has the keyboard: ++f10++, ++f11++ and ++f9++ only during a debug session,
  because programs such as `htop` need them.

## New commands

`Run Configurations...`, `Run Current File`, `Debug Current File`, `Add or Edit Logpoint...`, `Set Breakpoint Hit Count...`,
`Toggle Step Into My Code Only`, `Toggle Inline Variable Values`. They have no default key in the VS Code keymap. You can add
one in the [shortcuts window](keyboard.md).
