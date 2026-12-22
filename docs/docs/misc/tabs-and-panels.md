# Tabs, side bar and panels

## Tabs

- **Preview tabs**: one click on a file in the file list opens it in a preview tab. Its name is in *italic*. The next
  file that you click takes its place. The tab stays when you edit the file, double-click the file or the tab, move the
  tab, or use `Keep Open` in the menu of the tab.
- **Drag a tab**: a small label with its name follows the mouse. A line shows the new place between the other tabs.
  Above the code, a coloured area shows what happens: near a side = split, in the middle = move the tab to this
  group. Press ++esc++ to cancel.
- **Pin a tab**: `Pin Tab` in the menu of the tab. Pinned tabs stay at the left, and `Close All` does not close them.
- Two files with the same name also show their folder, in grey.
- A dot in the tab means that the file has changes that are not saved.

The settings are in `Settings` > `Tabs and Search`: `Use preview tabs`, `Open files with` (single click or
double click) and `Mouse scroll switches tabs`, and in `Settings` > `Appearance`: `Output tabs orientation` and
`Dir parts in tab label`.

## File list

- A click anywhere on the row of a folder opens or closes the folder.
- ++f2++ renames a file or a folder in its row. ++enter++ keeps the new name, ++esc++ cancels.
- Drag files or folders to another folder to move them. CodeLite asks first, and `Undo Move` in the menu (or
  ++ctrl+z++ in the list) moves them back.
- When no folder is open, the list shows buttons to open one, and the last folders.
- Drop a folder anywhere on the window to open it. Dropped files open as tabs.

## Side bar

- A click on the icon of the visible view hides the side bar, the next click shows it again.
- Drag an icon to change the order, or drag it to the other side bar. `Reset order` in the menu of the icons
  restores the first order.
- A number on the Source Control icon is the number of the changed files.

## Bottom panel

- The buttons at the right are: more tabs (`...`), maximise and close. A double click on the tabs maximises too.
- Problems, Output, Terminal, Build and Search are always visible. The other tabs become visible when they are used.
  The `...` menu has all of them. Choose the ones that you want to see in `...` > `Always Show`.
- The colours of the terminal are in the `...` menu of the Terminal tab.

## Location bar, status bar and window title

- The location bar has the folders, the file and the function at the caret. Click a part to see its menu. Turn it off
  with `View` > `Appearance` > `Navigation Bar`.
- A click on a part of the status bar changes the setting that it shows.
- The title of the window is in `Settings` > `Appearance` > `Additional` > `Frame title`. Use `$filename`, `$project`,
  `$fullpath`, `$workspace` and `$user`.
