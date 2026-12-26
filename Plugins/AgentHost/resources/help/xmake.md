# Xmake projects
A folder with `xmake.lua` is an Xmake project. CodeLite knows how to build and run it, no command is needed.
- Build: `codelite-tools build`, or `build clean`. Start: `codelite-tools run`, if the user allowed it. Debug or Release: `codelite-tools build-type`. Do not start xmake in your own shell.
- `codelite-tools status` shows the targets, their programs, and the libraries that are not installed.
- Settings of the build are in `xmake.lua`, and you can edit it: `add_files`, `add_includedirs`, `set_languages`, `add_defines`, `add_cxxflags`, a new `target`. CodeLite reads it again by itself. Arguments of the program: `codelite-tools setup-project args="..."`.
- Libraries: `codelite-tools libraries find <words>` searches the list, `libraries installed` shows the names and versions that are there. To add one: `codelite-tools add-library "<name>" "<reason>"`. It opens Build > Add Library for the user with the library selected. Only the user can install it, and the window then writes the lines in `xmake.lua`. Do not write `add_requires` yourself.
- If the build does not start because a library is missing, ask the user to choose Build. CodeLite then shows what it would download.
