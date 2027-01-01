# Set up this computer

One window installs what CodeLite needs for C++, Rust, Python and AI agents. It opens by itself the first time that you start CodeLite. Later you
find it in `Tools` > `Set Up This Computer...`, and on the Welcome page.

1. Tick what you want to use. C and C++ is ticked already. Behind each entry you see `Ready` or `Something is missing`.
2. If programs of the system are missing, the window shows **one command** for all of them. `Write It in a Terminal` writes it in a terminal
   in CodeLite. **You** press ++enter++ there and type your password. CodeLite never runs `sudo` by itself. The window sees by itself
   when the programs are there.
3. `Download and Install` gets the rest. It goes into your home folder and needs no password. The window says what it is, from where, and
   how large.

| Entry | From the system (password) | Into your home folder (no password) |
|---|---|---|
| C and C++ | A C++ compiler, `make`, `gdb`, `git`, `curl`, `unzip`, `clangd` (completion) | [Xmake](cpp-projects.md#set-up-xmake) |
| Rust | A C compiler (it links the programs), `gdb` | [Rust with its tools](rust-projects.md#set-up-rust) |
| Python | `curl` and `tar`, if missing | [uv and the Python tools](python.md#set-up) |
| AI agents | The [safety tools](../AI/agent_host.md): `bubblewrap`, `socat`, `git`, `libsecret`, Go, and the internet gate | Claude Code, Codex or OpenCode, with the installer of its maker |

Only what is missing is installed. You can close the window at any time and do it later. To install only one thing, use
`Set Up Xmake...`, `Set Up Rust...` or `Set Up Python...` in the same menu.

AI stays off after this, until you switch it on in the `AI` menu.

## Which Linux

The commands fit to the system that you have:

| System | Command | Tested |
|---|---|---|
| Ubuntu, Debian, Linux Mint... | `apt` | Yes, on Ubuntu 24.04 |
| Fedora and similar | `dnf` | No, only the texts of the commands |
| Arch, Manjaro... | `pacman` | No, only the texts of the commands |
| openSUSE | `zypper` | No, only the texts of the commands |

On other systems the window names the programs, and you install them with your software manager.

## Windows

**Not tried on a real PC yet** (the C and C++ setup runs on GitHub's Windows machines). The window works without a terminal and without a password. It downloads fixed versions, checks them, and
puts them into folders of your user.

| Entry | What is downloaded | Where it goes |
|---|---|---|
| C and C++ | MSYS2 from repo.msys2.org (43 MB), and with it `g++`, `gdb`, `make`, `clangd`, Xmake and Git (about 400 MB) | `%LOCALAPPDATA%\CodeLite\tools` (about 2.5 GB). `C:\CodeLiteTools-` and a number when your user name has spaces or special letters (only you can change it) |
| Rust | Rust for MinGW with `rustup` (about 175 MB) | `.cargo` and `.rustup` in your user folder |
| Python | uv (17 MB), Python if needed, and the Python tools | CodeLite's settings folder |

If a setup fails or you press `Stop`, what it had only partly installed is removed again. Programs that you had before are not touched.

When you uninstall CodeLite, it asks `Also remove the tools CodeLite downloaded?`. `Yes` removes the folder of the tools (with what
Xmake and uv downloaded), the Python tools, and Rust or an AI agent if CodeLite installed it. Logins and conversations of an agent stay.

`Add Library` uses the same tools. Some C and C++ libraries are taken ready from MSYS2. Others have no version for Windows, and the
window says so. Packages of MSYS2 need no password: the command is written in a terminal, and you press ++enter++.
