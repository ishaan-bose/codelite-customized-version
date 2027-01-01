# C++ projects with libraries (Xmake)

This is the recommended way to start a C or C++ project on this fork. [Xmake](https://xmake.io) builds the project and
downloads its libraries. All other project types still work as before, see [below](#other-project-types).

## Make a project

1. Click **New C++ Project...** in the left side panel, or use `File` > `New C++ Project...`.
2. Give it a name and click `Create`.
3. Press ++f5++.

The first time, CodeLite offers to [set up Xmake](#set-up-xmake).

The new folder has these files:

| File | What it is |
|---|---|
| `xmake.lua` | The settings of the project |
| `src/main.cpp` | Your first file. For C it is `src/main.c` |
| `.gitignore` | Keeps the files that Xmake makes out of git |

A project name can have spaces. The program then gets `-` in their place: `My Game` makes `My-Game`.

## Work with a project

| You do | What happens |
|---|---|
| ++f5++ | Saves, builds, and starts the program in the debugger |
| ++ctrl+f5++ | Saves, builds, and runs the program in the Terminal panel |
| ++f7++ | Only builds |
| Click the green arrow next to `main()`, then `Run` or `Debug` | The same as the keys, for the whole project |
| Choose `Debug` or `Release` in the list above the files | The next build uses it |
| Add a new `.cpp` file in `src` | It is a part of the program at the next build, also in a folder inside `src` |
| Change and save `xmake.lua` | Completion follows by itself |

- When the build has errors, the program does not start. The errors are in the Build tab and in Problems.
- When a project makes several programs, ++f5++ starts the one that the open file belongs to. If it belongs to none, the
  first one starts.
- The program starts in the folder of the project. So `data.txt` in your code is the file next to `xmake.lua`.
- A new `.cpp` file outside `src` is not built. A message tells you so.
- To start the open file alone, choose `Current file` in `Run` > `Run Configurations...`.

There is nothing to fill in. If you want something else, open the workspace settings (++ctrl+alt+comma++, then `General`):
an own program or an own `build` command is used in the place of Xmake.

## Add a library

`Build` > `Add Library...` finds and installs a library. The list has 2,165 C and C++ libraries. CodeLite can install 2,114 of
them by itself.

1. Type a name, a header (`fmt/format.h`) or what you need (`json`, `sound`, `window`).
2. Choose a library. On the right you see what will be downloaded, from where, and about how big it is.
3. Click `Download and Add`, or `Add` when the library is on this computer already. A green line `Installed: ...` or a red line `Failed: ...` above the text tells you how it ended.

CodeLite then writes the new lines into `xmake.lua`, installs the library, and completion knows its headers. Nothing is
downloaded before the click. When the installation fails, `xmake.lua` gets its old text back.

For a project that CodeLite did not make, it asks **Do you trust this project?** before the first build and before the
first library, because both run the code in `xmake.lua`.

A coloured tag below the name tells how much is downloaded. It counts everything that is still missing on your computer, also the
other libraries that it needs. The exact size stands under `What is installed`.

| Tag | Download |
|---|---|
| `Nothing to download` (green) | Everything is on your computer already |
| `Lightweight` (green) | Less than 10 MB |
| `Normal` (blue) | 10 to 100 MB |
| `Big` (orange) | 100 to 500 MB |
| `Heavy download` (red) | More than 500 MB |
| `Size unknown` (grey) | Nobody measured one of the parts |

There are faster ways when an `#include` line has a red underline because the file is not found:

- **The bar above the code** names the library, the size of the download and where it comes from. `Download and Add` starts at
  once. The button says `Add` when the library is on this computer already. Three dots at the end of the button mean that the window
  opens for one more step, for example because several libraries have this header, or because Ubuntu packages are needed first.
  `Ignore` hides the bar for this header in this project. The bar only comes in Xmake projects, and only for headers that are in the
  list of libraries. You can switch it off with `Settings` > `Code` > `Offer missing libraries`.
- Click the [light bulb](problems-and-language-tools.md#quick-fixes) beside the line, or put the cursor on the line and press
  ++alt+enter++. Then choose `Add the library for <...>...`.
- Right-click the line and choose `Add Library for "..."...`.

The last two open the window with the libraries that have this header. If there are several, for example GTK 3 and GTK 4 for `gtk/gtk.h`,
you choose. This also works in a project that is not an Xmake project, but there you can only look.

### The libraries of the project

The `Libraries` page of the left side bar (the icon with the books) lists the libraries of the project with their versions.
Orange text means that a library is not ready yet: the next build downloads or builds it, after a question. This can also happen
to a library that is on this computer, when a change in `xmake.lua` needs another build of it.

- `Add Library...` below the list opens the window.
- Double-click a library to see its details, or right-click it to go to its line in `xmake.lua`. To remove a library, delete its
  lines there.

### Where the libraries come from

| Source | Where it goes | What you do |
|---|---|---|
| Xmake | `~/.xmake` in your home folder | Nothing |
| vcpkg, for libraries that Xmake does not have | `~/.local/share/vcpkg` and `~/.xmake` | Nothing. The first time CodeLite downloads vcpkg too (about 90 MB, shown in the list) |
| Packages of your system | The whole computer | The window opens a terminal with the command `sudo apt install ...` in it (or the one for `dnf`, `zypper` or `pacman`). Press ++enter++, type your password, and press ++enter++ once more if it asks. CodeLite goes on by itself |

| Files that are copied | `libs/<name>` in your project | Nothing. This is for small libraries that no package manager has. They are a part of your project, so you can read and change them |

CodeLite never runs `sudo` itself. Most libraries are built on your computer. A small one takes seconds, a very large one (AWS SDK)
can take an hour. Click `Hide` to go on with your work, a message tells you when it is ready. `Stop` ends it.

Some big libraries are not built, CodeLite takes them ready: z3, ICU, RocksDB, OpenCV, GDAL, FFmpeg and v8 are packages of your
system (the version can be older than the newest one). LibTorch (processor only) and DuckDB are downloaded ready from their
makers.

These are packages of your system too: Dlib, OpenBLAS, GMP, gRPC, libvips, poppler, ImageMagick and CGAL on Ubuntu, Debian,
Fedora, openSUSE and Arch. PCL, VTK, ITK and Open CASCADE are taken ready on Ubuntu and Debian only. On the other systems they are
built as before. On Windows nothing changes for these twelve. The window shows the command with `sudo` and how big the download is,
and you run it yourself. A project that got one of them before keeps its line in `xmake.lua` and builds it as before.

Two things to know:

- ITK: to read or write a picture file, first switch its format on, for example `itk::PNGImageIOFactory::RegisterOneFactory();`.
- poppler: only the C++ part (`poppler/cpp/...`) comes with it, not the C part with `poppler.h`.

You can select and copy the texts of the `Add Library` window. On Windows, right-click a text and choose `Copy`.

### Libraries with parts

Some libraries have parts that you can choose, for example the window systems of Dear ImGui, or the services of the AWS SDK. They
stand under `Parts`. What your code needs is ticked already, when CodeLite knows it. To add another part later, choose the library again:
parts that your project has are ticked and grey. To remove one, change `xmake.lua`.

Boost is different in one way: CodeLite downloads its own copy of Boost, also when Ubuntu already has parts of Boost. Without this,
a part that Ubuntu did not have was missing when the program was built.

### Libraries that write code

Some libraries come with a program that writes C or C++ code from other files. Put such a file into `src`, and the build
does the rest: `.proto` (Protocol Buffers, gRPC, protobuf-c), `.capnp` (Cap'n Proto), `.fbs` (FlatBuffers), `.thrift` (Apache
Thrift), `.y` (bison), `.l` (flex). `Good to know` in the window names the header that you include then.

### Special libraries

| Library | Good to know |
|---|---|
| CUDA Toolkit, cuDNN | Your programs need a graphics card of NVIDIA to run. Files with `.cu` are built with the compiler of NVIDIA |
| ROCm HIP | Your programs need a graphics card of AMD that ROCm supports |
| LLVM | From the Ubuntu packages. `libclang` is a part that you can tick |
| gRPC | From the packages of your system. Your `.proto` files go into `src` |
| AWS SDK | Built on your computer, which takes long. Tick only the services that you use |
| TensorFlow (C version) | This is the C version (`tensorflow/c/c_api.h`), not the C++ one. It works in C++ programs too |

### More choices

- `Add to:` at the bottom chooses the program, when the project makes several.
- `Advanced` has a field for the version, for example `2.6.x`, and the choice between static and shared. If you change nothing,
  each library is used in the way it recommends.
- `Copy:` in `Advanced`: all your projects share one copy of a library, so nothing is downloaded two times. Choose
  `A separate one for this project` only when you have a reason. It is downloaded and built again, and no other project uses it.
- `by hand` after a name means: CodeLite cannot install this one (for example a library for Windows). `Good to know` tells you how to
  add it yourself.
- On Fedora, openSUSE and Arch, CodeLite knows the names of most packages, but not of all. The others are `by hand` there, and the text says
  how Ubuntu calls the package.
- Qt and libraries that need Qt are not in the list. CodeLite has no support for Qt projects.
- `built in` means: it is part of the compiler or of Linux, just include it.

### Without the window

Adding by hand works as always. For a library of Xmake, write one line for the library, and one line in the target:

```lua
add_requires("fmt")

target("MyProject")
    set_kind("binary")
    add_files("src/**.cpp")
    add_packages("fmt")
```

At the next build CodeLite shows which libraries are missing, and asks before anything is downloaded. The first time, Xmake also
downloads its list of libraries (about 45 MB).

To remove a library, delete its lines from `xmake.lua`. The downloaded files stay in `~/.xmake` for other projects.

### Your own entries

The list is a plain text file. Put own entries in `~/.codelite/cpp-libraries.json`. The format is described in
`Runtime/cpp-libraries/README.md`.

A library that starts with `apt::` is a package of Ubuntu and needs your password. CodeLite shows the command for it. Run it in a terminal and
build again. On other systems CodeLite writes `pkgconfig::` for such a library. If a project from Ubuntu has `apt::` lines, delete them there
and add the libraries again with `Add Library...`.

## Open a project

`File` > `Open Folder...` on a folder with an `xmake.lua` opens it as a project. If another project is open, CodeLite asks first.

Reading an `xmake.lua` runs the code in it. So for a project that you did not make in CodeLite, a message asks first
(`Read It`). Completion knows the settings of the project after that. A build is also a yes. Opening a project never
downloads or installs anything.

Projects with CMake, makefiles or another build system are never changed.

## Set up Xmake

`Tools` > `Set Up Xmake...` shows what will happen and waits for your click. Then it:

1. downloads Xmake 3.1.3 from its page on GitHub (3.4 MB) and checks that it is the right file,
2. builds it on your computer, in about one minute,
3. puts it into `~/.local` (16 MB).

This needs no password. An older Xmake of your system stays as it is, and CodeLite uses the new one. The `xmake` of Ubuntu 24.04
(2.8.7) is too old for CodeLite.

If a compiler, `git` or another program of the system is missing, the window shows the command that installs it.
`Write It in a Terminal` writes the command in a terminal, and **you** press ++enter++. CodeLite never runs `sudo` by itself.

To remove Xmake, delete `~/.local/bin/xmake`, `~/.local/bin/xrepo`, `~/.local/share/xmake` and `~/.xmake`.

## Files that CodeLite writes in the project

| File | What it is |
|---|---|
| `compile_commands.json` | For completion. Xmake makes it, CodeLite keeps it up to date |
| `<name>.workspace` | The CodeLite settings of the folder |
| `.codelite/` | Open tabs, and a copy of the Xmake settings that CodeLite uses to read the project |

## With an AI agent

An agent can build and run an Xmake project, search the list of libraries, and see the names and versions of the libraries that are
installed (no folders). It cannot install one. It can open `Add Library` with a library selected: the title then says `suggested by the AI`,
and you decide.

When the AI is switched on for a project, your builds run in the [lock](../AI/agent_host.md). The lock uses the same copy of the
libraries as all your other projects, but it can only read them. So the AI and the build can not change or delete a library.

- A library is only installed after your click: in `Add Library...`, or when a build asks because a library is missing.
- This happens outside of the lock. CodeLite gives Xmake only the names, versions and on/off settings of the libraries, and never
  runs the `xmake.lua` of the project there, because the AI can have changed it.
- A library that needs more than that (for example, one that the project describes itself, or one with own compiler flags) is
  installed in the lock, into the folder `build/.packages` of the project.
- Copies that an older version of CodeLite downloaded for the lock are not used any more. You can delete the folders
  `~/.codelite/agent/homes/run-*/.xmake`.

The lock can read which Ubuntu packages are installed (`/var/lib/dpkg`), because Xmake asks for that.

## Other project types

The window of `New C++ Project...` also has the list of the other types: C++ workspace, File System
Workspace (for example for CMake) and the others. They work as before. For Rust, see [Rust projects](rust-projects.md).
