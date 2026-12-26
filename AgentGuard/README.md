# AgentGuard: the lock of the AI agents

This folder is the security part of the AI agents, for Linux. It has no windows and uses nothing of CodeLite, so it can be read and tested alone. Do not mix changes in this folder with other features.

**This code is not the wall.** Linux is the wall, through two widely used programs. The code here starts them with the right options, checks the result, and ends everything.

| Job | Done by |
|---|---|
| Hide all files except the permitted folders, no `sudo`, own processes and own network | `bubblewrap` (Linux user namespaces) |
| Only the allowed internet addresses, never this computer or the home network | [Smokescreen](https://github.com/stripe/smokescreen) 1.0.1, pinned in `gate/go.sum` |
| Connect the network of the lock with the gate | `socat` |
| Copies of the project | `git`, in a store outside the project |

## Files

| File | Content |
|---|---|
| `main.cpp` | `codelite-agent-guard`. The function `LockOptions()` decides what is visible in a lock: read it first |
| `Rules.cpp` | Which folders can be permitted, which files are hidden, which addresses are valid |
| `SafePoints.cpp` | Save, list, compare and restore |
| `Process.cpp` | Starting programs |
| `codelite-tools.cpp` | The small program in the lock that passes requests to CodeLite. It decides nothing. In the lock it is also called `xdg-open`: CodeLite shows the address and asks before it opens a page |
| `tests/` | A "rogue agent" that tries to get out |

## Rules

- Everything fails closed: when a tool is missing or a check fails, nothing starts.
- The lock is checked from inside before each start. A test file in the home folder must not be visible.
- The environment of the user is not copied into the lock.
- The end: CodeLite says stop, CodeLite is closed or crashed, or it gave no sign for 15 seconds. The guard then ends process 1 of the lock, and Linux ends all the others.

## Shared libraries

`own_folders` are folders that the lock can read and never change, for example `~/.xmake/packages`, the libraries of all projects. Xmake stops when it cannot write a note (`references.txt`) into each library. For these files (`own_scratch`) the lock gets an empty file of its own in their place, which is thrown away. The real ones stay as they are, because an Xmake outside of the lock reads them.

Libraries are installed outside of the lock, after a click of the user, see `GetInstallLine()` in `Plugin/Xmake/clXmake.cpp`: only names from the official lists, versions and on/off settings get there. Be strict when you change it: a compiler flag such as `-fplugin=` is a program.

## Files that act outside the lock

The agent can write every file of the project, and some programs that CodeLite starts for the user read these files. These ways were found and closed. Think of them when CodeLite starts a new program:

- CodeLite runs `git` for the change marks in the editor. A prepared folder that looks like a git repository could start a program. So git runs there with `safe.bareRepository=explicit`.
- Commands in backticks in the project settings (compiler options) run in the build lock: `clProcessLock::ExecuteOfProject()`.
- The path and the commands of the debugger can start programs. They are part of the start question.

## Tests

```
scripts/install-agent-tools.sh      # once
python3 AgentGuard/tests/test_lock.py <folder with codelite-agent-guard>
python3 AgentGuard/tests/test_safepoints.py <folder with codelite-agent-guard>
```

Run them as a normal user, not as root. `CODELITE_TEST_HOST=<address>` chooses the one allowed address of the test.
