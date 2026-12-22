# Code Completion
---

The code completion functionality is now provided by the [Language Server Plugin][1]. For C and C++ it needs `clangd` (16 or
newer), which CodeLite finds by itself. If the list has no functions or variables of your code, check that
"LanguageServerPlugin" is enabled in the plugins dialog, and that `clangd` is in the language server settings.

## The completion list

- The list opens when you type the first letter of a word. In comments, in strings and in files without a language server
  it opens after three letters. Change the number of letters in the code completion settings.
- You do not have to type the start of the name. `gfn` finds `GetFileName`, and `name` finds it too.
- The word at the end of a row says what the entry is: function, variable, class, macro...
- The best match is first. Names that you used before, and names that are in the lines around the caret, get a higher place.
- When you accept a name that needs a header, the `#include` line is added for you.
- When you type `.` after a pointer and accept a member, the `.` changes to `->`.

## Placeholders

A function or a block of code (`for`, `if`, `while`, `switch`, `class`, `struct`, `enum`...) is inserted with placeholders
for its arguments.

| Key | Action |
|---|---|
| `Tab` | Go to the next placeholder |
| `Shift+Tab` | Go to the previous placeholder |
| `Escape` | Stop |

While you type in a placeholder and the list is open, `Tab` accepts the first entry only when it starts with what you typed.
`Enter` always accepts it.

## Symbol at the caret

When the caret rests on a symbol, all its uses in the file are highlighted. A different colour shows where its value
changes. The "Highlight selected word" menu item turns this on and off.

## Expand and shrink the selection

`Alt+Shift+Right` selects the word, then the expression, the statement, the block, and so on. `Alt+Shift+Left` goes back.
You can change both keys in the keyboard shortcuts dialog, under "Edit".

 [1]: /plugins/lsp
