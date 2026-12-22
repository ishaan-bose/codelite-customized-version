# Check that nothing became unreachable

A change of the menus must not lose a command, a menu entry or a setting. These scripts compare two lists.

1. Build and install CodeLite, and enable all the plugins (**Tools > Manage Plugins**).
2. Start it with `CODELITE_DUMP_COMMANDS=/tmp/dump.txt`. It writes its menus, commands and settings to this file.
3. Make the list. This also reads the menus and buttons that are made in the source code:
   `reachability.py collect /tmp/dump.txt /tmp/new.txt`
4. Compare it: `reachability.py compare baseline-before-wave-3.txt /tmp/new.txt moved.txt`

The result must be `0 lost`. An entry that has only a new menu is not lost. If an entry has a new name or is now a part
of another window, add a line to `moved.txt` that says where it is.

Run it with the same plugins as the old list, or the entries of the missing plugins are reported as lost.
