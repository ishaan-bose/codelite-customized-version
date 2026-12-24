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
| `codelite-tools.cpp` | The small program in the lock that passes requests to CodeLite. It decides nothing |
| `tests/` | A "rogue agent" that tries to get out |

## Rules

- Everything fails closed: when a tool is missing or a check fails, nothing starts.
- The lock is checked from inside before each start. A test file in the home folder must not be visible.
- The environment of the user is not copied into the lock.
- The end: CodeLite says stop, CodeLite is closed or crashed, or it gave no sign for 15 seconds. The guard then ends process 1 of the lock, and Linux ends all the others.

## Tests

```
scripts/install-agent-tools.sh      # once
python3 AgentGuard/tests/test_lock.py <folder with codelite-agent-guard>
python3 AgentGuard/tests/test_safepoints.py <folder with codelite-agent-guard>
```

Run them as a normal user, not as root. `CODELITE_TEST_HOST=<address>` chooses the one allowed address of the test.
