# AgentGuard: the lock of the AI agents

This folder is the security part of the AI agents, for Linux and Windows (see the last part). It has no windows and uses nothing of CodeLite, so it can be read and tested alone. Do not mix changes in this folder with other features.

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

## Windows

Same start file and same messages to CodeLite, other walls. **Nothing of this has run on a real Windows computer yet.**
Cross-compiled with mingw-w64, and the MXC request was accepted by MXC's own schema and parser.

| Job | Done by |
|---|---|
| Files, clipboard, internet closed | MXC 1.3.0, `wxc-exec.exe`, backend `processcontainer` (Windows 11 24H2, build 26100.9278 or newer) |
| Allowed internet addresses | Smokescreen, built with one signal removed, see `scripts/install-agent-tools.ps1` |
| End everything | A Windows job object with "kill on close" around MXC and the gate |
| Copies of the project | `git` in a lock without internet |
| `codelite-tools` | Files in `runtime\door`: a lock has no private socket |

| File | Content |
|---|---|
| `windows/MxcPolicy.cpp` | The request for MXC: what the lock can see |
| `windows/guard.cpp` | `codelite-agent-guard.exe`: `MakeRequest()` chooses the folders |
| `windows/Lock.cpp` | `InsideCheck()`: what must be impossible, tried from inside before each start |

Open points, to be tried on a real computer (each one is checked at run time and fails closed, unless noted):

- A read-only `.git` inside a writable project is not described in MXC's documents.
- A gate that is a normal program needs `hostLoopback: allow`. Outgoing connections should still reach only the gate. Incoming
  connections to servers in the lock are possible on newer Windows (not checked).
- The clipboard check reads the job limits of Windows. If MXC closes the clipboard another way, the check refuses.
- Whether Claude Code, Codex, OpenCode, Git and the compilers work inside the lock.
- Named pipes and shared memory of other programs are as closed as MXC makes them (not checked).
- There is no Windows "rogue agent" test yet.
