# The libraries of the "Add Library" window

`cpp-libraries.json` is the list. It has one library per line, so you can change it with any text editor. Nothing about a single
library is written in the code of CodeLite.

You can also keep your own entries in `~/.codelite/cpp-libraries.json` (same format, it can be short). An entry with the same
`name` replaces the one from here.

## One entry

```json
{"name": "fmt", "description": "Text formatting", "category": "Text", "headers": ["fmt/format.h"], "header_dirs": ["fmt/"],
 "install": "auto", "package": "fmt", "system_packages": [], "note": "", "tier": 1, "only_for": null, "homepage": "https://fmt.dev"}
```

| Field | What it means |
|---|---|
| `name` | What the window shows. Each name is used once |
| `description`, `category` | One line, both are searched |
| `headers` | What stands between `<` and `>`. This finds the library for a missing `#include` |
| `header_dirs` | Folders that belong to this library only, with `/` at the end. Then all headers in them are found too |
| `install` | `auto`: CodeLite installs it. `none`: part of the compiler or of Linux. `by_hand`: the user does it |
| `package` | The name for `add_requires()`, see below. Can be empty when `copy`, `target_lines` or `system_packages` do the work |
| `system_packages` | Ubuntu packages that must be there first. The user installs them in a terminal |
| `configs` | Switches of the package: `{"asio": true, "build_only": "s3,sqs"}`. Several entries can use the same package with other switches: they come together in one line of `xmake.lua` |
| `parts` | Things that the user can tick: a list of `{"name", "configs", "headers", "default", "target_lines", "system_packages", "needs"}`. A missing header of a part ticks it |
| `needs` | More packages that are downloaded because of the switches. Only for the size |
| `target_lines` | More lines for the target, such as `add_rules("yacc")`. Without a `package`, the first one tells if a project uses the library |
| `root_lines` | Text above the targets: an own `package("name")` or `rule("name")`. The first line must be this call |
| `copy` | The files of the library are copied into `libs/<copy>` of the project. They are listed in `copied-files.json` |
| `system_copy` | `true`: use the copy of the system, do not build another one |
| `links` | Names for `add_syslinks()`, for packages that do not say it themselves |
| `note` | Shown under "Good to know" |
| `tier` | 1 is very well known, 3 is rare. Sorts the search |
| `only_for` | `"linux"`, `"windows"` or `null` |

| `package` | Where it comes from |
|---|---|
| `fmt` | Xmake (`xmake search fmt` finds the name) |
| `vcpkg::muparser` | vcpkg |
| `apt::libhunspell-dev` | A package of Ubuntu. Write it in `system_packages` too |
| `pkgconfig::gstreamer-1.0` | A package of Ubuntu that is found with `pkg-config`. Write the package in `system_packages` |

## The other files

- `download-sizes.json`: how big a download is, where it comes from, and what else it needs. `mb` is `null` when nobody measured
  it. A package that is not in the file works too, the window then says that the size is not known.
- `copied-files.json`: the files of the libraries with `copy`: the address of a fixed version, and for each file its place, its
  SHA-256 and its size. `copy-library.sh` downloads them, and takes only files that are exactly these.
- `linux-libraries.json`: libraries that are taken ready from the packages of Linux instead of being built. `on` says on which
  systems. Elsewhere the entry of `cpp-libraries.json` counts.
- `system-packages.json`: what the Ubuntu packages are on Fedora, openSUSE and Arch. The list itself always has the Ubuntu names. For a
  new package, add the name of its `.pc` file (`pkgconfig`) and its name on Arch (`pacman`). Without an entry, the library is
  `by hand` on these systems.
- `windows-libraries.json`: the list on Windows. Some libraries are taken ready from MSYS2, others can not be installed
  there. `system-packages.json` has the `msys2` names too. Write both again with
  `scripts/windows/make-windows-libraries.py` after a change of the list.
- `check-system-packages.sh`: asks the package manager what is missing. Changes nothing.
- `install-system-packages.sh`: runs in the terminal of the window. The only file that uses `sudo`, after the user pressed Enter.
- `install-library.sh`: runs Xmake, and sets up vcpkg the first time.
- `no-sudo/`: stands first in the `PATH` of `install-library.sh`, so that Xmake and vcpkg cannot ask for a password.

After a change run the unit test `CodeliteTest`: it checks the whole list.
