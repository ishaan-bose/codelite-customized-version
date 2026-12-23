# Completion and editing

## Completion list

For C and C++ the list comes from `clangd`. CodeLite starts it by itself, also for a single file without a workspace.
Python is described in [Python](python.md).

- **It opens at the first letter.** In comments, in strings and in files without a language server it opens after three
  letters. The number of letters is in the code completion settings (`File` > `Preferences` > `Code Intelligence...`).
- **You do not have to type the start of a name.** `gfn` finds `GetFileName`, `pb` finds `push_back`, `map` finds
  `unordered_map`. Letters that are only scattered in the name match too.
- **The best match is first.** A match at the start of the name is better than one at the start of a later word, then come
  initials, text inside a word, and scattered letters. Between equal matches the order of the language server counts, and
  names that you used before, or that are in the lines around the caret, move up.
- **Each row has an icon and a word** for its kind: function, method, class, variable, macro, snippet and so on.
- **The list asks again while you type** when the language server says that its first answer was not complete.
- ++ctrl+space++ opens the list by hand.

### When you accept an entry

- The arguments of a function become **placeholders** (see below).
- A missing **`#include`** line is added. The old "add include" window is not opened from the list any more.
- `.` changes to `->` when the variable is a pointer.
- All of this is **one undo step**.
- ++enter++ on a word that is already complete starts a new line. It does not accept the entry again.

### When the list closes

- ++escape++ closes it. If the peek view is open too, the list closes first.
- A click somewhere else, or the mouse wheel, closes it.
- If you already went to another place (for example the find bar) before the list was ready, it does not open and it does
  not take the keyboard.

**Limit:** the list does not open by itself while you type with several cursors.

## Placeholders

A function call or a block (`for`, `if`, `while`, `switch`, `class`, `struct`, `enum`) is inserted with fields to fill in.
Fields that have the same number change together.

| Key | Action |
|---|---|
| ++tab++ | Next field |
| ++shift+tab++ | Previous field |
| ++escape++ | Stop |

- While you type in a field and the list is open, ++tab++ accepts the first entry only when it starts with what you typed.
  ++enter++ always accepts it.
- `class`, `struct` and `enum` have an own block, because clangd offers only the keyword.
- The fields end when the whole text is replaced, for example by formatting or by a refresh from the disk.

## Selection

| Key | What it does |
|---|---|
| ++alt+shift+right++ | **Expand Selection**: the word, then the expression, the statement, the block, and so on |
| ++alt+shift+left++ | **Shrink Selection**: one step back |
| ++ctrl+l++ | **Select Line** |
| ++ctrl+a++ | Select all |

Expand and shrink follow the syntax of the language when a language server runs. Without one they use the word, the line
and the file. These two keys replace the column selection with the keyboard.

## Multiple cursors

| Action | What it does |
|---|---|
| ++ctrl++ + click | Add a cursor |
| ++ctrl+d++ | **Add Next Occurrence** of the selected text |
| ++ctrl+shift+l++ | **Select All Occurrences** |
| ++ctrl+alt+up++ / ++ctrl+alt+down++ | **Add Cursor Above / Below**. GNOME can use these keys for workspaces, so ++ctrl+shift+up++ / ++ctrl+shift+down++ work too |
| ++alt+shift+i++ | **Split Selection into Lines**: a cursor on each selected line |

`Add Next Occurrence` works like in VS Code:

- With no selection, the first press selects the word. The next presses select only **whole words** with the same upper
  and lower case. `i` does not match the `i` in `if`.
- With a selection that you made yourself, it finds that text everywhere.
- It never uses the regular expression option of the find bar, and it goes on from the start after the end of the file.
- At most 10,000 matches are selected.

## Lines

| Key | What it does |
|---|---|
| ++alt+up++ / ++alt+down++ | Move the line |
| ++alt+shift+down++ | Duplicate the line or the selection |
| ++ctrl+shift+k++ | Delete the line |
| ++ctrl+enter++ / ++ctrl+shift+enter++ | New: **Insert Line Below / Above**, from any place in the line |
| ++ctrl+bracket-right++ / ++ctrl+bracket-left++ | New: **Indent / Outdent Line**, for the lines of all cursors |
| ++ctrl+slash++ | Line comment on or off |
| ++alt+shift+a++ | Block comment on or off |

## Go to definition with the mouse

Hold ++alt++ over a name: it gets a line below it. Click to go to its definition.

- The setting is `Settings` > `Code` > `Go to definition with`: `Alt+Click` (default), `Ctrl+Click` or `Ctrl+Alt+Click`.
  It replaces the two check boxes of base CodeLite.
- With `Ctrl+Click`, ++alt++ + click adds a cursor.
- A click just beside the word is accepted too.

Other ways to move through the code: ++f12++ (definition), ++ctrl+f12++ (implementation), ++shift+f12++ (references),
++alt+left++ / ++alt+right++ (back and forward), ++alt+o++ (header or source), ++f8++ (next problem), and
[peek and call hierarchy](editor-view.md#peek-definition-and-references).

## Formatting

- ++alt+shift+f++ formats the file, ++ctrl+k++ ++ctrl+f++ formats the selection.
- `Format Selection` works only when the language server is the formatter of the file type. Otherwise a message says so.
- If you type while the formatter works, its result is not used, so your text is never lost.
- See [`.clang-format`](problems-and-language-tools.md#clang-format) for the style.

## Refactor and Generate menus

++ctrl+shift+r++ shows the Refactor menu and ++alt+insert++ shows the Generate menu (setters and getters, function
implementations, comment block) at the caret. The commands are the ones of base CodeLite.
