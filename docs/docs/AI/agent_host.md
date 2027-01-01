# AI agents: Claude Code, Codex and OpenCode

CodeLite (its Agent Host plugin) runs a coding agent in a CodeLite tab, next to your code. On Linux the agent runs in a **lock**: it sees
only the folders that you permit, and it reaches only its own AI company. It gets a small tool, `codelite-tools`, to build, to
read errors and to change editor options.

**AI is off until you switch it on** with `AI` > `Use AI`. Until then there is no lock, no question, no message and no extra program, and
the other entries of the `AI` menu are grey. This is also so after an update from a version without this switch: projects where you used
AI before keep their settings, and use them again when you switch AI on.

!!! Note
    This plugin is for **Linux** and, new and **not yet tried on a real computer**, for **Windows** (see
    [On Windows](#on-windows)). It works for projects on your own computer. Projects on another computer (SSH) are refused.

## On Windows

The lock is made by Microsoft Execution Containers (MXC). You need:

- Windows 11 24H2 or newer with all updates. Older Windows has no AI agents.
- [Git for Windows](https://git-scm.com/download/win).

The installer of CodeLite brings MXC and the internet gate. You need no Go and no script. Only for a CodeLite that you
build yourself, this script puts them beside `codelite.exe` (it shows what it downloads, asks, and needs
[Go](https://go.dev/dl/)):

```
powershell -ExecutionPolicy Bypass -File scripts\install-agent-tools.ps1 -BinDir <folder of codelite.exe>
```

Before each start, CodeLite looks at the lock from inside. If a file outside of your folders can be read, `.git` can be
changed, the internet or another program of your computer can be reached, or the clipboard can be read or filled,
**nothing starts**.
There is no weaker second way.

What is different from Linux:

- A program in the lock cannot read your clipboard or put text into it, but it can empty it.
- MXC sends some diagnostic data to Microsoft, and this cannot be switched off.
- Other programs on your computer can connect to a server that runs inside the lock. The lock itself cannot connect to them.
- A script of the project cannot be run with internet, and `codelite-tools disassembly` does not work yet.
- Builds run in the lock as on Linux. Some MSYS2 tools may not start there. You can switch off builds in the lock for a
  project in AI > Project AI Settings, when you trust what the AI changed.

## Setup

The easy way: `Tools` > `Set Up This Computer...`, tick `AI agents`, and choose one. The window shows the command for step 1, and does
step 2 for you. See [Set up this computer](../fork/set-up.md). By hand:

**1. The safety tools.** Run this once, in the folder with the source code of CodeLite. It asks for your password, because it
installs packages:

```bash
scripts/install-agent-tools.sh
```

It installs `bubblewrap`, `socat`, `git`, `libsecret-tools` and Go, builds the internet gate
([Smokescreen](https://github.com/stripe/smokescreen), in a fixed version), and allows `bubblewrap` in AppArmor if Ubuntu blocks
it. Without these tools no agent starts.

**2. An agent.** You need at least one:

| Agent | Command | Accounts that CodeLite knows |
|---|---|---|
| [Claude Code](https://claude.com/product/claude-code) | `claude` | its own login, Anthropic key, OpenRouter key |
| [Codex](https://openai.com/codex/) | `codex` | its own login (ChatGPT), OpenRouter key |
| [OpenCode](https://opencode.ai) | `opencode` | OpenRouter, Anthropic, OpenAI or DeepSeek key, OpenCode Zen |

CodeLite finds these programs by itself, also in `~/.local/bin`, `~/.opencode/bin` and the folders of npm. The settings page of the
agent shows which one it found. Fill in `Executable` only to use another one. Each agent starts with its own login; only OpenCode
starts with an OpenRouter key.

**3. A key, if you do not use the login of the agent.** `AI` > `AI Settings...`. Choose the
`AI account` on the page of the agent, and enter the key and the model. `Remove Saved Key` deletes it again. The key goes to the password store of your desktop, not into
a file.

With OpenCode 2, a continued conversation keeps the model that it started with. To change it there, type `/models`.

## Start

Switch AI on once: `AI` > `Use AI`. Then press ++ctrl+shift+c++, or the robot icon below the other icons of the left bar.

1. If no project is open, CodeLite asks for the folder of your project.
2. Choose the agent.
3. The first time in a project, a yellow warning says what can still go wrong. The AI starts only if you accept the risk.
4. Then a window shows which folders the agent gets. Press `Start the Agent`.

The next start continues the last conversation. Claude Code asks once for each folder if you trust it, with `No, exit` selected.
Press ++up++ and then ++enter++.

The agent shows "bypass permissions on" or something similar. This is on purpose: its own questions are off, because the lock
protects you, and not the agent itself.

## What the agent can do

| | |
|---|---|
| **Freely** | Read, change and delete files in the permitted folders. Build. Read errors. Find and rename symbols with the language server. Set breakpoints. Change harmless editor options (about 140), such as the theme, the font of the code or the inlay hints. Use panels, tabs, bookmarks and other harmless menu commands, and open windows for you. While *you* debug: step, continue, pause, and read the variables, the call stack and the threads |
| **After your yes** | Change a keyboard shortcut or the keymap, switch a plugin on or off, choose another compiler or debugger for the project, and a few options such as the terminal program or the local history |
| **After your yes, each time** | One command with internet, for example to download a package. You see the whole command, and also the text of a script that it uses |
| **Only if you allow it in the project** | Start your program, also in the debugger (`Allow run`), with internet, and with the secrets that you tick |
| **Never** | See your other files, use `sudo`, change `.git` (so it cannot commit or push), give the debugger a command or an expression, change its own limits, or change environment variables |

When something is not possible, the agent knows how *you* can do it and explains the steps.

The agent also knows this CodeLite: at each start it gets a list of all options, menus and keys, and the pages of the documentation.
So you can ask it where something is, or "make the editor look like X". Its instructions tell it to do only what you asked for, and to
ask before big changes and before it deletes files. You can tell it in the chat to delete without asking. This is only an instruction: a weak model may do more. `Force Stop` and undo always work.

Questions wait for you. If you answer late, the agent gets the answer later and can go on.

In a CodeLite workspace (a `.workspace` file with C++ projects), the agent also adds its new files to the project, so that they are built.

When the agent starts the debugger, the debugger and the program run in the lock. This needs `gdb-dap`, which is part of GDB 14 and
newer, and works for C, C++ and Rust. For Python, open the file and press ++f5++ yourself: then the agent can step and read the variables.
Your own debugger (++f5++) works as before.

In an [Xmake project](../fork/cpp-projects.md) the agent sees the targets and the missing libraries, searches the list of libraries, and
sees which ones are installed (names and versions only). To add one, it opens the `Add Library` window with the library selected. It cannot
install anything: you decide in the window. It cannot change the selection while the window is open.

A [Rust project](../fork/rust-projects.md#with-an-ai-agent) works in the same way. The agent can also run its tests, and check it with Clippy
(`codelite-tools build clippy`). For a library it opens `Add Library` with the name selected.

The agent can read the assembly of a C, C++ or Rust function (`codelite-tools disassembly <function>`). This reads the built
program and does not start it, so build first. It can also give your program arguments when it debugs
(`codelite-tools debug <arguments>`), and debug another program of the project, for example one test.

The builds that the agent starts have no internet, unless you tick `With internet` in the project settings.

## Force Stop

++ctrl+alt+shift+x++, the first button above the agent, or `Force Stop` in every question. It ends all agents and every program that they
started, at once. The files stay as they are. Then you can choose:

- `Continue`: the same conversation. The agent is told that it was stopped
- `New Conversation`
- `Show or Undo Changes...`

If files changed since the last safe point, CodeLite shows them before something of the project starts again. The list does not say who
changed a file: it can be the agent, you, or a build.

Closing CodeLite, and even a crash of CodeLite, ends the agents too.

## Switch AI off

- `AI` > `Use AI in This Project`: only for the open project. It is the same as the check box `AI is on for this project` in the
  `Project AI Settings`.
- `AI` > `Use AI`: for everything.

If an agent is running, CodeLite asks first, and then ends it.

## Changes and undo

CodeLite saves a safe point of the permitted folders before the agent starts, before its tasks and while it works. `Show Changes...`
compares the files with a safe point and can bring them all back. The state before the undo is saved too.

Folders that a build or a package manager can make again (for example `node_modules`) and very large files are not in a safe point.

## Project AI Settings

`AI` > `Project AI Settings...`

| Setting | Meaning |
|---|---|
| `AI is on for this project` | Off: no agent, no lock and no question in this project. The same as `AI` > `Use AI in This Project` |
| `Permitted folders` | The agent can do everything in them. Do not keep passwords there |
| `Shared read-only` | Libraries and tools outside of the project |
| `Allow run` | The AI can start your program. `Run` > `Stop Running Program` ends it. Force Stop switches this off again |
| `With internet` | For what the AI runs and builds |
| `Secrets` | Tokens for your program, as environment variables. The AI sees only the names. A ticked secret is also given to the program when the AI runs it |
| `Build in the lock` | Your own builds also see only the project. On by default, because a build file can contain commands of the AI |
| `When I run the program` | Ask the first time, run normally, or run in the lock |

When the start command of the project changes, CodeLite shows the old and the new one before it runs, also for ++f5++. The path of the
debugger and the commands for the debugger in the project settings are part of it.

## Review Buddy

The button with the magnifying glass above the agent starts a second agent in a pane next to it.

- `Review with ...`: it checks the work that is not pushed yet. The first agent fixes what it finds, for at most 5 rounds.
- `Check for Risks with ...`: it looks only for things that could harm you, such as hidden downloads or code that sends files
  away. It changes nothing. CodeLite opens the findings.

Both need a git repository. The files are in `.agents/reviews/`.

## The tab

- A click on a web link opens it in your browser. CodeLite shows the full address and asks first. ++ctrl++ + click opens files and
  folders that the agent prints.
- When the agent wants to open a page itself, for example for the login of Claude Code, CodeLite asks in the same way. After the
  login the page shows a code. Copy it into the tab of the agent.
- The tab shows a spinner while the agent works, and a sign when it waits for you or is done.
- `AI Activity` in the bottom panel lists what the agent asked CodeLite to do, and which addresses were refused. After a restart it
  is in the `...` menu of the panel. `Always Show` in this menu keeps it.
- The agent can put text on the clipboard only directly after you pressed a key or clicked in its tab.
- The colours of Claude Code follow the dark or light colours of CodeLite. `/theme` in Claude Code changes that.

## What it does not protect

Please read this part. The lock stops the usual accidents and simple attacks, not everything.

- **The text of your project goes to the AI company.** This includes every secret in a file of a permitted folder.
- The agent can start programs in its own shell, also yours after it built it. This happens in the lock: without internet, without
  your files and without your secrets. The instructions tell it not to do this, but a weak model may do it.
- **Your own run and debug have all your rights**, unless you choose `Run in the lock`. Look at the changes first.
- If you allow a download command, or run with internet, this command can also send files of the project away.
- While you debug, the AI can read the variables of your program, so they can go to the AI company too.
- The output of your program that the AI reads has the secrets hidden, but a program can print them in another form.
- The agent process can see its own AI key.
- The agent can see the names (not the contents) of other project folders in which you used it before.
- The lock uses the Linux kernel. An unknown hole in the kernel or in `bubblewrap` would open it.

## If it does not start

| Message or problem | What to do |
|---|---|
| A tool is missing, or `bubblewrap` is not allowed | Use `Tools` > `Set Up This Computer...` and tick `AI agents` |
| `... was not found` | Install the agent with the same window. If it is in an unusual folder, choose the program in `AI Settings...` |
| `There is no key for ...` | Enter it in `AI Settings...`, on the page of the agent |
| The agent ends at once | Its last words are shown in the tab. Often the key or the name of the model is wrong |
| A library outside of the project is not found | Add its folder to `Shared read-only` |
