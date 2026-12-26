# Tabs, side bar and panels

## Editor tabs

- **Preview tabs.** One click on a file in the file list opens it in a tab with an *italic* name. The next file takes its
  place, so your tab bar does not fill up. The tab stays when you edit the file, double-click the file or the tab, move the
  tab, or press ++ctrl+k++ ++enter++ (`Keep Open`).
- **Pinned tabs.** `Pin Tab` in the menu of the tab, or ++ctrl+k++ ++shift+enter++. They stay at the left. `Close All` and a
  middle click do not close them.
- **Drag a tab.** A label follows the mouse and a line shows the new place. Over the code, a blue area shows the result: near
  a side it **splits** the editor, in the middle it moves the tab to this group. ++escape++ cancels.
- **Reopen a closed tab** with ++ctrl+shift+t++.
- Two files with the same name also show their folder, in grey.
- A very long name is shortened in the middle, for example `another_really…he_test.cpp`. Move the mouse over the tab to see
  all of it. The same is true for the tabs of the terminals.
- A dot means that the file has changes. `(deleted)` means that the file is not on the disk any more.
- The close button is larger. A click just beside it selects the tab and never closes it.
- A right-click selects the tab first, so `Close` closes the right file.
- The mouse wheel over the tabs switches tabs, if `Mouse scroll switches tabs` is on. In base CodeLite this setting did
  nothing.

## File list (Explorer)

- A click anywhere on a folder row opens or closes it.
- One click opens a file (preview), a double click keeps it. `Settings` > `Tabs and Search` > `Open files with` changes this to
  double click.
- ++f2++ renames a file or folder in its row. ++enter++ keeps the name, ++escape++ cancels.
- **Drag files or folders** to another folder. The folder under the mouse is marked, a closed folder opens when you wait on it,
  and CodeLite asks before it moves anything. ++ctrl+z++ in the list, or `Undo Move`, moves them back.
- New, deleted and changed files on the disk appear by themselves.
- Open tabs, breakpoints, run configurations and local history follow a file that you rename or move here.
- With no folder open, the list shows buttons (Open Folder, Open Workspace, New Project) and your last folders.
- Drop a folder anywhere on the window to open it. Dropped files open as tabs.

## Side bar

- A click on the active icon hides the side bar. Another click shows it. ++ctrl+b++ does the same.
- Drag an icon to a new place, or to the other side bar. `Reset order` in the menu of the icons brings the first order back.
- The Source Control icon shows the number of changed files.
- It starts 280 pixels wide. The second side bar at the right is hidden while it is empty.
- The width and the hidden state are remembered, for both side bars.

## Bottom panel

- Problems, Output, Terminal, Build and Search are always there as text tabs. Other tabs appear when they are used.
- `...` lists all tabs. `...` > `Always Show` chooses the ones that you always want to see.
- The button with two arrows makes the panel as large as the window, and back. A double click on its tab bar does the same.
- `X` closes it. ++ctrl+j++ shows and hides it.
- With many terminals, arrows at the right of their tabs scroll them. The mouse wheel over the tabs does the same.
- When you open another pane while the panel is large, the other parts of the window come back.

## Sizes

- Panels keep their **share** of the window when the window changes its size.
- The editor always keeps at least 150 pixels.
- `View` > `Reset Layout` brings the default layout back.
- The layout is saved each time it changes, so a crash does not lose it.
- **Zen Mode** (++ctrl+k++ ++z++) hides everything but the code. Leaving it shows only the panes that it hid.

## Location bar

A thin line above the code shows the folders, the file and the function at the caret. Click a part to see its menu. Switch:
`View` > `Appearance` > `Navigation Bar`.

## Status bar

The fields are only as wide as their text. A click changes what the field shows:

| Field | Click |
|---|---|
| Errors and warnings | Opens the Problems tab |
| Build result | Opens the build log |
| Debugging | Opens the debugger |
| Line and column | Go to a line |
| Spaces or tab size | Tabs or spaces, convert the indentation |
| Encoding | Change the encoding of the file |
| Line endings | Change or convert them |
| Language | Change the language or the colours |

## Window title

The default title is `file - project - CodeLite`. Change it in `Settings` > `Appearance` > `Additional` > `Frame title`.

## Welcome page

The page has the style of the app: links to make or open a file, your recent files and workspaces, and lists to choose the **colours** and the
**keymap**. The mouse wheel does not change these lists. CodeLite asks before a keymap replaces shortcuts that you made, and
keeps a copy of them.

The left side panel starts projects: `Open Folder...`, `Open Workspace...` and `Other Project Types...`, and below them
`New C++ Project...` and `New Rust Project...`.

On the first start it asks `New to C++?`. `Yes, Help Me Start` opens the window for a new project. The question does not come back.
