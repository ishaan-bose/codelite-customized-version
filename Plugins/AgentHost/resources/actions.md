# Actions of codelite-tools

`codelite-tools find <word>` searches this list and all options. What is not in the list is not available. Actions marked (asks) show the user a question. After a No, do not ask again.

## Project and build

- `status`: the project, its build types and commands, the open files, the selection, and what you may do
- `setup-project build="..." clean="..." program=... args="..." folder=...`: the commands of a folder that is open as a project. Only the parts that change. Also `compiler=<name>` and `debugger=<name>` (asks)
- `build-type [name]`: show or choose the build type, for example Release
- `build-type add <name>`: a new build type, a copy of the selected one (folder projects)
- `project-file add|remove <file> [virtual folder]`: only for a CodeLite workspace, which has a list of files. A file stays on the disk
- `build [type|clean]`: build, and get the errors. Without internet, unless the user allowed it
- `build tests`: only in a Rust project, build and run its tests. Only if the user allowed you to run the project
- `build clippy`: only in a Rust project, look for likely mistakes with clippy
- `build-log [lines]`: the end of the complete output
- `stop-build`: end your build
- `wait <number>`: the result of something that takes long. The number comes from the first answer

## Libraries of Xmake and Rust projects

- `libraries find <words>`: search the list of C and C++ libraries, by name, by header or by what they do. Not for Rust
- `libraries installed`: the names and versions of the libraries that are installed
- `add-library "<name>" "<reason>"`: open the Add Library window with this library selected. For Rust, the exact name on crates.io. The user decides, you cannot install

## Run and debug

- `run [command]`: start the program in the lock. Only if the user allowed it for this project. Without a command, it runs like the user does. A command is a complete shell line with the program, in one pair of quotes: `run './program data.txt'`, with input `run 'echo yes | ./program'`, with variables `run 'NAME=value ./program'`
- `stop-run`: end what you started with run or download
- `disassembly '<function>' [first line]`: the assembly of one function of the built program (C, C++, Rust), with the source lines. It looks in all programs of an Xmake project. It does not start the program. Rust names start with the crate, for example mycrate::main. For the build type Release, choose it and build first
- `program-output [lines]`: what the last program printed, also one that the user started
- `breakpoint <file>:<line> [on|off]`: add a breakpoint, or remove it with off
- `breakpoints`: the list of the breakpoints
- `debug [--program=<path>] [arguments]`: start the debugger in the lock. For C, C++ and Rust, the words after it are the arguments of the program. The debugger can stop at the start of main first (for Rust twice): then use do continue. `--program=` debugs another program of the project: one Rust test with `debug --program=target/debug/deps/<name> <test name> --exact` (`build tests` prints the path), or the tests of an Xmake project. For Python: `debug <file.py>` (default main.py), or one test: `debug <test_file.py> <test_name>`. Only if the user allowed you to run the project. Set a breakpoint first
- `variables [number]`: the local variables while the program is stopped, or the parts of the one with this number. Secrets are shown as ***
- `call-stack [number]`: the functions that are running now, or choose one of them. `variables` is then about that one
- `threads`: the threads of the program
- `do step-over`, `do step-into`, `do step-out`, `do run-to-cursor`, `do continue`, `do pause`, `do stop-debugging`: only while the debugger runs. The answer is the new place

## Code

- `problems [file]`: errors and warnings of the language server, for files that are open
- `symbol <name>`: where a class, function or variable of the project is defined
- `references <file>:<line> <name>`: where something is used. The name is on this line
- `rename-symbol <file>:<line> <old> <new>`: rename it in all files and save them
- `editor`: the open files of the project, the cursor and the selected text
- `show <file>:<line>`: show a place to the user
- `format <file>`: format with the settings of the user

## Editor

- `set <option>=<value> ...`: change options. `set <option>` shows the value and what is possible
- `code-font [size] [name]`: show or change the font of the code
- `find <word>`: search options, commands, windows, actions and the documentation
- `shortcut <command> [key|none]`: show the key of a command, or change it (asks)
- `keymap [name]`: use the keys of another editor, for example VS Code (asks)
- `plugin [name on|off]`: the plugins, or switch one on or off (asks)
- `do <command> [on|off|?]`: a command of the menus. With on or off for something that can be switched, and `?` shows its state

## The user

- `download --why="<reason>" '<command>'`: (asks) one command with internet, for example packages or a repository
- `request-folder "<reason>"`: open the window where the user can add a folder
- `open-link <address>`: (asks) open a web page in the browser of the user. You cannot see it
- `warn "<one sentence>"`: tell the user about a risk of the program. It never blocks
- `help [topic]`: short steps for things that only the user can do
- `show-window <topic>`: open a window for the user. Nothing is changed in it
