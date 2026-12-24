# Actions of codelite-tools

`codelite-tools find <word>` searches this list and all options. What is not in the list is not available. Actions marked (asks) show the user a question. After a No, do not ask again.

## Project and build

- `status`: the project, its build types and commands, the open files, the selection, and what you may do
- `setup-project build="..." clean="..." program=... args="..." folder=...`: the commands of a folder that is open as a project. Only the parts that change
- `build-type [name]`: show or choose the build type, for example Release
- `build [type|clean]`: build, and get the errors. Without internet, unless the user allowed it
- `build-log [lines]`: the end of the complete output
- `stop-build`: end your build
- `wait <number>`: the result of something that takes long. The number comes from the first answer

## Run and debug

- `run [command]`: start the program in the lock. Only if the user allowed it for this project
- `stop-run`: end what you started with run or download
- `program-output [lines]`: what the last program printed, also one that the user started
- `breakpoint <file>:<line>`: add a breakpoint, or remove it
- `do step-over`, `do step-into`, `do step-out`, `do continue`, `do pause`, `do stop-debugging`: only while the user debugs

## Code

- `problems [file]`: errors and warnings of the language server, for files that are open
- `editor`: the open files of the project, the cursor and the selected text
- `show <file>:<line>`: show a place to the user
- `format <file>`: format with the settings of the user

## Editor

- `set <option>=<value> ...`: change options. `set <option>` shows the value and what is possible
- `find <word>`: search options, commands and actions
- `do <command>`: a command of the menus. Commands for panels show them, or switch them on and off

## The user

- `download --why="<reason>" '<command>'`: (asks) one command with internet, for example packages or a repository
- `request-folder "<reason>"`: open the window where the user can add a folder
- `warn "<one sentence>"`: tell the user about a risk of the program. It never blocks
- `help [topic]`: short steps for things that only the user can do
- `show-window <topic>`: open a window for the user. Nothing is changed in it
