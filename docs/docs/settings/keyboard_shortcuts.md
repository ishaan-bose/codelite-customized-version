# Customise keyboard shortcuts

---

1. From the menu bar, click on `File` &#8594; `Preferences` &#8594; `Keyboard Shortcuts...`
2. Search the action that you want to assign / modify its keyboard shortcut

!!! note "TIP"
    The search box accepts partial words separated by spaces
    for example: to assign keyboard shortcut for toggling the main tool bar,
    typing the following in the search box: `bar too` is enough
    
3. Double click on the entry you want to modify and edit its
4. Click `OK` and you are all set

## Several shortcuts, and shortcuts with two steps

- A command can have more than one shortcut. Double click on a command that has a shortcut and choose if you want to
  change it, add another one, or remove one. The menus show the first one
- A shortcut can have two steps, for example ++ctrl+k++ ++ctrl+s++: press ++ctrl+k++, release the keys, and then press
  ++ctrl+s++. The status bar shows that CodeLite waits for the second step. Press ++esc++ to cancel
- When you choose a shortcut that another command uses, CodeLite asks what to do. A shortcut that is the first step of a
  two-step shortcut counts as used

## Keymap presets

CodeLite has 4 keymaps: `VS Code` (the default), `Visual Studio`, `CLion` and `CodeLite Classic` (the shortcuts that
CodeLite had before version 19). To change the keymap, click `Defaults` in the `Keyboard shortcuts` dialog and choose
one. The list is updated, click `OK` to apply it. You can still change any shortcut after that.

A command that the keymap does not know keeps its CodeLite shortcut, if the keymap does not use this shortcut for
something else.

!!! note "Upgrading"
    The first time that this version runs, it moves your shortcuts to the new default keymap. The shortcuts that you
    changed are kept. The old file is saved next to the new one, as `keybindings.conf.v100.bak`

# Useful keyboard shortcuts
---

These are the shortcuts of the default keymap:

 Keyboard Shortcut  | Description
--------------------|--------------
 ++ctrl+shift+p++ or ++f1++ | Command palette: search all the commands and run one of them
 ++ctrl+p++         | Go to a file
 ++ctrl+t++         | Go to a symbol in the workspace
 ++ctrl+shift+o++   | Go to a symbol in the current file
 ++f12++            | Go to definition
 ++shift+f12++      | Find references
 ++f2++             | Rename symbol
 ++ctrl+period++    | Quick fix
 ++ctrl+d++         | Add the next occurrence of the selection as another selection
 ++ctrl+shift+l++   | Select all the occurrences of the selection
 ++ctrl+alt+up++, ++ctrl+alt+down++ | Add a cursor above or below. If your desktop uses these keys, use ++ctrl+shift+up++ and ++ctrl+shift+down++
 ++alt+shift+right++, ++alt+shift+left++ | Expand or shrink the selection
 ++alt+f5++, ++alt+shift+f5++ | Go to the next or previous git change in the file
 ++ctrl+k++ ++ctrl+r++ | Revert the git change at the caret
 ++ctrl+slash++     | Comment or uncomment lines
 ++ctrl+shift+bracket-left++, ++ctrl+shift+bracket-right++ | Fold, unfold
 ++ctrl+shift+f++   | Find in files
 ++ctrl+shift+t++   | Reopen the last closed tab
 ++ctrl+b++         | Show or hide the side bar
 ++ctrl+j++         | Show or hide the output pane
 ++ctrl+grave++     | Show or hide the terminal
 ++ctrl+k++ ++z++   | Zen mode: hide the side bars and the output pane, or show the panes that were hidden
 ++ctrl+k++ ++ctrl+s++ | Open the keyboard shortcuts dialog

!!! Tip
    There are many more useful keyboard shortcuts, you can view them all in the `Keyboard Shortcuts` dialog
