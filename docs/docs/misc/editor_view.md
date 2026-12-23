# Sticky scroll, git changes and local history
---

## Editor view
---

- **Sticky scroll**: the first lines of the current class, function and blocks stay at the top of the editor. Click a line to go to it. At most 5 lines are shown
- **Bracket pairs**: each nesting level of `()`, `[]` and `{}` has its own colour
- **Indentation guides**: the lines are drawn with a colour that you can see in all the themes

You can turn them on or off in the *Editor* page of the Settings window (`File` > `Preferences` > `Settings...`)

## Git changes
---

A strip in the margin of the editor shows what changed since the last commit (HEAD), also before you save the file:

- Green: added lines
- Blue: modified lines
- Red triangle: deleted lines

Click the strip to see the old text. From there you can revert the change, copy the old text or go to the other changes.
The same commands are in the menu `Tools` &#8594; `Git`, and `Next Change` and `Previous Change` are also in the menu `Go`. Remote files have no markers

## Local history
---

CodeLite keeps a copy of a file each time you save it, also when the file is not in git:

- Right click in the editor and select `Local history...` (or use the menu `File` &#8594; `Local History`) to compare or restore an earlier version. After a restore the file is not saved yet, and a single undo brings the text back
- Right click a folder in the Explorer and select `Restore a deleted file...` to bring back a file that you saved in CodeLite before

The copies are in the folder `local-history` of the CodeLite user data folder. Limits: 30 days, 100 versions for each file,
200 MB in total, and only files up to 2 MB. Remote files are not copied. You can turn it off in the *Files and Saving* page of the Settings window
