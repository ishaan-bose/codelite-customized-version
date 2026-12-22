# Problems and unused code
---

## The Problems tab
---

The `Problems` tab in the bottom pane has one list with:

- the errors, warnings and hints that a language server (for example clangd) finds in the open files while you type
- the errors and warnings of the last build. This is how you see the problems of files that are not open
- the error that stopped the last program that you started with `Run`: an uncaught Python exception, a failed C or C++ `assert()`, or a message of the undefined behaviour sanitizer

Open it with `View` &#8594; `Problems`. Click a line to go to the code, or select it with the arrow keys and press `Enter`.
The buttons above the list hide the errors, the warnings or the hints, or show only the current file. The search box filters by text or by file.
Right click a line to copy it.

## Unused code
---

Unused variables, functions and includes are grey in the editor.

## Extra checks for C and C++
---

Turn them on in `File` &#8594; `Preferences` &#8594; `Settings...`, on the page *Code*, in the section *Checks while you type*. Press `OK`, and clangd starts again with the new checks:

- **Missing includes**: you use a name, but you did not include its header
- **More possible bugs**, **Slow code** and **Modern C++ style**: groups of clang-tidy checks. A few checks that report normal code all the time are left out

You do not need a configuration file. If you have a `~/.config/clangd/config.yaml`, a `.clangd` or a `.clang-tidy` file, clangd still uses it, and CodeLite does not change it.
These switches work on Linux, for local files
