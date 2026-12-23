# Files and safety

These rules protect your text. In base CodeLite several of these cases lost work without a message.

## Another program changes an open file

| Your tab | What happens |
|---|---|
| Has no changes | It is refreshed by itself, after the other program finished writing |
| Has changes that you did not save | CodeLite asks. **Reload** takes the version of the disk, and one undo brings your text back |

- If you save a file that another program changed after you opened it, CodeLite asks before it overwrites that change.
- If a file cannot be read any more, your text stays in the tab.
- The question is never shown twice at the same time.

## A file is deleted while it is open

The tab shows `(deleted)` and the text stays. ++ctrl+s++ writes the file again. Closing the tab asks first.

## Encodings

- A refresh and a save keep the encoding that the file was opened with.
- If you type a letter that this encoding does not have, CodeLite offers to save as UTF-8.
- Replace in Files follows the same rule for each file.

**Known problem:** saving a file in UTF-16 can damage it. This bug is older than this fork and is not fixed yet.

## Formatting and quick fixes

A result that arrives after you typed is not used. A message tells you, and you can start it again.

## Your settings

| When | Copy |
|---|---|
| The old shortcuts are moved to the new keymaps (once) | `keybindings.conf.v100.bak` |
| Another keymap replaces shortcuts that you made | `keybindings.conf.own-shortcuts.bak` |

Both are in `~/.codelite/config`.

## Breakpoints

They are kept when the debugger crashes, when CodeLite closes during a session, and when no workspace is open.

## A file was saved with a mistake

See [Local history](git-and-history.md#local-history): each save is kept for 30 days.
