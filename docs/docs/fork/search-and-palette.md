# Search and Command Palette

## Find bar

++ctrl+f++ opens a bar at the top right of the code. It replaces the small floating window.

| Key or button | Action |
|---|---|
| ++enter++ / ++shift+enter++, or the arrows | Next / previous match |
| ++f3++ / ++shift+f3++ | The same, also when the bar is closed |
| ++alt+c++ | Case sensitive |
| ++alt+w++ | Whole word |
| ++alt+r++ | Regular expression |
| ++alt+l++ | Only in the selected lines |
| ++alt+enter++ | Select all matches (at most 10,000) |
| ++down++ | Recent searches |
| Arrow at the left, or ++ctrl+h++ | Show the replace row |
| ++enter++ / ++ctrl+enter++ in the replace field | Replace / Replace All |
| ++escape++ | Close |

- The bar shows a count, for example `4 of 6`. A pattern that is not correct shows `Bad pattern`.
- The `...` menu has: Highlight All Matches, Mark the Lines with a Bookmark, Select All Matches, Recent Searches.
- Drag the left side of the bar to change its width. ++escape++ cancels the drag.
- Selected text is put into the bar. With the regular expression option on, its special letters are escaped, so `foo(1)`
  finds `foo(1)`.
- `Replace All` is one undo step.
- ++ctrl+f++ and ++f3++ also work when the keyboard is in the side bar.

## Search view

++ctrl+shift+f++ opens the Search view in the side bar.

- Results appear **while you type**, from two letters on. Press ++enter++ to search for one letter.
- One click on a result opens the file at this line.
- The view shows the first 2000 results. `Show in the Search Tab` shows all of them in the bottom panel.
- The buttons: case, whole word, regular expression, more options, search again, collapse all, clear, show in the Search tab.
- The `...` button shows the other options: files to search, folders, encoding, hidden folders, links, comments and strings,
  the `|` filter, and "Save files on Enter".
- In **Search in**, put a semicolon between folders. A minus at the start excludes a folder. A folder that does not exist is
  named, and no other folder is searched.
- Files that are not UTF-8 are searched too. Base CodeLite skipped them silently.
- Remote workspaces (Remoty) keep their own search window.

The old window is still in `Edit` > `More Find Commands` > `Find in Files Window...`.

## Replace in files

++ctrl+shift+h++ opens the same view with a replace field. `Replace...` shows the changes first, and you choose which ones to
make.

- Each file keeps its **own encoding**. If the new text has a letter that the encoding does not have, the file is not
  changed.
- `^` matches only at the real start of a line.
- `Cancel` in the "save files" question stops everything.

## Command Palette

++ctrl+shift+p++ or ++f1++ opens a list at the top of the window. It has every command, with its menu and its shortcut.

- The commands that you used last are first.
- Words can be in any order, and small typing errors are forgiven.
- It also finds **each option of the Settings window**. Choose one, and the window opens at this option.
- Old names from base CodeLite work.
- A command that is not available now is dimmed.
- ++escape++ or a click outside closes the palette.

## Go to file and symbol

| Key | Action |
|---|---|
| ++ctrl+p++ | Go to a file of the workspace |
| ++ctrl+t++ | Go to a symbol of the workspace |
| ++ctrl+shift+o++ | Go to a symbol of the file |
| ++ctrl+g++ | Go to a line |
| ++ctrl+r++ | Open a recent file or workspace |

++ctrl+p++ and ++ctrl+t++ need an open workspace. Without one, a message says so.

## Messages

Messages such as "Set up Python" are in a small box at the bottom right. It moves away from the text cursor, so you can go on
typing. When you close it, the keyboard goes back to where it was.
