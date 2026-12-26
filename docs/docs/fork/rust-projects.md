# Rust projects with libraries (Cargo)

[Cargo](https://doc.rust-lang.org/cargo/) is the official tool of Rust. It builds the project and downloads its libraries, and CodeLite uses it for everything on this page.

## Make a project

1. Click **New Rust Project...** in the left side panel, or use `File` > `New Rust Project...`.
2. Give it a name and click `Create`. `Type` is `Program`, or `Library` for code that other programs use.
3. Press ++f5++.

The first time, CodeLite offers to [set up Rust](#set-up-rust).

The new folder has these files:

| File | What it is |
|---|---|
| `Cargo.toml` | The settings of the project, and its libraries |
| `src/main.rs` | Your first file. For a library it is `src/lib.rs` |
| `Cargo.lock` | The exact versions of all libraries. Cargo writes it |

## Work with a project

| You do | What happens |
|---|---|
| ++f5++ | Saves, builds, and starts the program in the debugger |
| ++ctrl+f5++ | Saves, builds, and runs the program in the Terminal panel |
| ++f7++ | Only builds |
| `Run` > `Run All Tests` | Runs the tests of the project |
| `Build` > `Additional` > `Check Rust Code with Clippy` | Clippy, the official checker, looks for likely mistakes |
| `Code` > `Format Document` | Formats the file with `rustfmt` |
| Click the green arrow next to `main()` or next to a test | Runs or debugs only this |
| Choose `Debug` or `Release` in the list above the files | The next build uses it |

- When the build has errors, the program does not start. The errors are in the Build tab and in Problems.
- When a project has several programs, ++f5++ starts the one that the open file belongs to.
- Completion, errors while you type, rename and the other language tools come from rust-analyzer. CodeLite starts it by itself. In a big project
  it first reads all libraries, which can take a minute.

## Add a library

`Build` > `Add Library...` searches [crates.io](https://crates.io), the official list of Rust libraries. Rust calls a library a
"crate". The search is live, so it always shows the newest information. With an empty search you see the libraries that are used most.

1. Type a name, or what you need (`json`, `random numbers`). The list shows the newest version, the downloads and a short description.
2. Choose a library. On the right you see its description, links to its documentation and source code, the licence, and which version of
   Rust it needs. Everything there comes from crates.io.
3. Click `Download and Add`, or `Add` when this version is on this computer already. A green line `Installed: ...` or a red line `Failed: ...` tells you how it ended.

CodeLite then adds the library to `Cargo.toml`, and completion knows it. When something fails, or when you click `Stop`,
`Cargo.toml` and `Cargo.lock` stay as they were. Nothing is downloaded before the click.

A coloured tag below the name tells how much is downloaded. It counts everything that is still missing on your computer, also the
other libraries that it needs. The exact size stands under `What is downloaded`.

| Tag | Download |
|---|---|
| `Nothing to download` (green) | Everything is on your computer already |
| `Lightweight` (green) | Less than 10 MB |
| `Normal` (blue) | 10 to 100 MB |
| `Big` (orange) | 100 to 500 MB |
| `Heavy download` (red) | More than 500 MB |
| `Size unknown` (grey) | Nobody measured one of the parts, or crates.io did not answer |

For the size, CodeLite asks crates.io which other libraries are needed. This downloads no library.

There are faster ways when a name in the code has a red underline because the library is missing, for example in `use rand::Rng;`:

- **The bar above the code** has a button. `Download and Add...` opens the window with this library selected, so that you see what it is
  before anything is downloaded. `Add` is shown when the library is on this computer already, and starts at once if that is the newest
  version. `Ignore` hides the bar for this library in this project. `Settings` > `Code` > `Offer missing libraries` switches it off. When a library is in `Cargo.toml` but not on this computer yet, the button is `Build and Download...`.
- Click the [light bulb](problems-and-language-tools.md#quick-fixes) beside the line, or put the cursor on the name and press
  ++alt+enter++. Then choose `Add the library "rand"...`.

The part `Libraries` below the files of the project lists its libraries and versions, as in
[C++ projects](cpp-projects.md#the-libraries-of-the-project). There you go to the line in `Cargo.toml`.

- **Version**: the newest finished version is selected. If you choose an older one, `Cargo.toml` gets exactly that version.
- **Features** are extra parts of a library. For example, many programs need `derive` of `serde`. If you are not sure, leave them as they are.
  To change them later, choose the library again and click `Download and Change`.
- **Add to**: only shown when the project has several packages.
- An orange text warns you when your Rust is too old for the version, or when only few people use the library. Then check that the name is
  really the right one.

### Where the libraries are

All your projects share one copy of each library, in `~/.cargo` in your home folder. Rust builds the libraries together with your
program, so the first build after adding one takes longer.

Some libraries need packages of your system, for example `libasound2-dev` for sound. crates.io does not know this, so CodeLite has a
small list of the usual ones, for Ubuntu and Debian (`apt`), Fedora (`dnf`), openSUSE (`zypper`) and Arch (`pacman`). The window then opens a terminal with the command in it.
Press ++enter++, type your password, and CodeLite goes on by itself. CodeLite never runs `sudo` itself.

Adding by hand works as always: write `rand = "0.10"` under `[dependencies]` in `Cargo.toml`. At the next build CodeLite
shows what is missing, and asks before anything is downloaded. To remove a library, delete its line.

## Open a project

`File` > `Open Folder...` on a folder with a `Cargo.toml` opens it as a project.

For a project that you did not make in CodeLite, a message asks once if you trust it. rust-analyzer runs parts of a project's code to complete
your code, and a build does it too. This is how Rust works in any editor, not only in CodeLite. Until you choose `Trust It`, there is no
completion for the project. You can still read and change the files. Opening a project never downloads or installs anything.

If the folder also has an `xmake.lua`, it is opened as a C++ project.

## Set up Rust

`Tools` > `Set Up Rust...` shows what will happen and waits for your click. Then it uses `rustup`, the official installer of Rust. It:

1. downloads Rust from static.rust-lang.org (about 170 MB), with rust-analyzer, `rustfmt` and Clippy,
2. puts it into `~/.cargo` and `~/.rustup` in your home folder (about 750 MB),
3. adds one line to `.profile` and to the settings of your shell, so that terminals find Rust.

This needs no password. If only a part is missing, CodeLite adds only that part.

If a C compiler or `gdb` is missing, the window shows the command that installs it, for `apt`, `dnf`, `pacman` or `zypper`. `Write It in a Terminal` writes the
command in a terminal, and **you** press ++enter++.

To get a newer Rust later, run `rustup update` in a terminal. To remove Rust, run `rustup self uninstall`.

## With an AI agent

An agent can build, check, test and run a Rust project, see its programs and libraries, and list the libraries that are downloaded (names and versions, no
folders). Running and testing need `Allow run` in the AI settings of the project, as always. It cannot download a library. It can open
`Add Library` with a library selected: the title then says `suggested by the AI`, and you decide.

When the AI is switched on for a project, your builds and rust-analyzer run in the [lock](../AI/agent_host.md). The lock can read Rust and the shared
libraries, but not change them.

- A library is only downloaded after your click: in `Add Library...`, or when a build asks because a library is missing.
- The download happens outside of the lock. CodeLite writes a small project of its own for it, with only the names, versions and features. It never
  runs code of your project there and does not read its Cargo settings, because the AI can have changed them.
- A library that is not from crates.io (a git address, for example) cannot be downloaded this way. Switch the AI off for the project,
  build once, and switch it on again.
