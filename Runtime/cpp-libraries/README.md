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
| `package` | The name for `add_requires()`, see below. Only for `auto` |
| `system_packages` | Ubuntu packages that must be there first. The user installs them in a terminal |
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
- `system-packages.json`: what the Ubuntu packages are on Fedora, openSUSE and Arch. The list itself always has the Ubuntu names. For a
  new package, add the name of its `.pc` file (`pkgconfig`) and its name on Arch (`pacman`). Without an entry, the library is
  `by hand` on these systems.
- `check-system-packages.sh`: asks the package manager what is missing. Changes nothing.
- `install-system-packages.sh`: runs in the terminal of the window. The only file that uses `sudo`, after the user pressed Enter.
- `install-library.sh`: runs Xmake, and sets up vcpkg the first time.
- `no-sudo/`: stands first in the `PATH` of `install-library.sh`, so that Xmake and vcpkg cannot ask for a password.

After a change run the unit test `CodeliteTest`: it checks the whole list.
