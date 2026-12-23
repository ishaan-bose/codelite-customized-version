# Git changes and local history

## Changes in the margin

A thin strip next to the code shows what is different from the last commit (`HEAD`). It is updated while you type, also
before you save.

| Mark | Meaning |
|---|---|
| Green | Added lines |
| Blue | Changed lines |
| Red triangle | Deleted lines |

**Click the strip** to see the old text in a small window with these buttons:

- **Revert**: put the old text back. This is a normal edit, so you can undo it.
- **Copy old text**
- **Previous** and **Next**: go to the other changes in the file.

++escape++ closes the window, and so does a change of the text. The strip gets wider when the mouse is near it.

| Command | Key | Menu |
|---|---|---|
| Next change | ++alt+f5++ | `Go` > `Next Change` |
| Previous change | ++alt+shift+f5++ | `Go` > `Previous Change` |
| Show the old text | - | `Tools` > `Git` |
| Revert the change at the caret | ++ctrl+k++ ++ctrl+r++ | `Tools` > `Git` |

Switch: `Settings` > `Editor` > `Git changes in the margin` (on by default).

**Limits:** files that git does not track, and remote files, have no marks.

## Source Control view

- ++ctrl+shift+g++ opens it in the side bar.
- The number on its icon is the number of changed files.
- Its toolbar is now at the top of the view, with the main buttons: Commit, Push, Pull, Add File, Reset File and Refresh.
  The rest is in the `...` menu: Rebase, Commit History, Clear Git Log, Terminate Git Process and Reset Repository.
  These commands are the ones of base CodeLite, only in a new place. `Commit History` was called `Log`.

This fork adds only things that show the state of git, or small safe changes. Merges, rebases and conflicts are better done
in a terminal.

## Local history

CodeLite keeps a copy of a file **each time you save it**. This does not need git.

**To see or restore an older version:** `File` > `Local History` > `Versions of the Current File...`, or right-click in
the editor.

- **Compare** shows the version next to the current text.
- **Restore** puts the version into the editor. The file is not saved yet, and one undo brings your text back.
- `Before a save` means the file as it was on the disk before CodeLite wrote it. `Saved` means the file after the save.

**To bring back a deleted file:** `File` > `Local History` > `Restore a Deleted File...`, or right-click a folder in the
Explorer to see only the files of this folder. An existing file is never overwritten.

| Rule | Value |
|---|---|
| Oldest version | 30 days |
| Versions for each file | 100 |
| Size of all copies together | 200 MB |
| Largest file | 2 MB |

- The history follows a file or a folder that you rename or move in CodeLite.
- It knows only files that were saved in CodeLite. Remote files are not copied.
- The copies are in `~/.codelite/local-history`.
- Switch: `Settings` > `Files and Saving` > `Keep a local history of the files that I save` (on by default).
