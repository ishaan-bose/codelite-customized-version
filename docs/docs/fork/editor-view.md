# Editor view

Most switches are in `Settings` > `Editor`. Everything here is on by default.

## Sticky scroll

When you scroll into a long function, the lines that start the class, the function and the blocks stay at the top.

- Click one of these lines to go to it.
- At most 5 lines are shown, and never more than a third of the editor.
- Switch: `Keep the current function and blocks at the top`.

## Bracket colours

Each nesting level of `()`, `[]` and `{}` has its own colour. There are three colours, then they repeat. A closing bracket
that has no partner gets its own colour.

- The colours fit dark and light schemes.
- Files larger than 5 MB are not coloured.
- Switch: `Bracket pairs, a colour for each level`.

## Indent guides

Base CodeLite has them, but many themes drew them in the colour of the background. Now you can see them in all themes.
Switch: `Indentation lines`.

## Inlay hints

Small grey text at the end of a line shows what the code does not say:

```cpp
auto n = add(1, true);    // n: int, count: 1, verbose: true
```

- They show the names of the arguments and the types that `auto` stands for.
- All the hints of a line are together at its end, because the editor component cannot draw text inside a line.
- Long hints are cut. Files larger than 2 MB have no hints.
- While you debug, the values of the variables are shown in this place.
- Switches: `View` > `Appearance` > `Inlay Hints`, or `Parameter names and types` in the settings.

## Grey unused code

Variables, functions and includes that nothing uses are grey. It works for C, C++ and Python.

- For C and C++, CodeLite gives `-Wunused` to clangd, so it also works in a project that does not use `-Wall`.
- A hint that only says "unused" has no arrow in the margin.
- Switch: `Settings` > `Code` > `Show unused code in grey`.

## Symbol at the caret

Rest the caret on a name for a moment: every use of it in the file is highlighted. The places where its value changes have
another colour. This also works when the file has errors.

Switch: `View` > `Additional` > `Highlight Selected Word`.

## Margins

From left to right:

| Margin | What it shows | What a click does |
|---|---|---|
| Folding | An arrow at each open block, when the mouse is over the margins. Closed blocks always show it | Closes or opens the block |
| Line numbers | | Selects the line. Drag to select more lines |
| Git changes | Green, blue and red marks | Shows the [old text](git-and-history.md#changes-in-the-margin) |
| Breakpoints and bookmarks | A faint red dot where a click adds a breakpoint | Adds or removes a breakpoint. **Drag** a breakpoint to move it |
| Light bulb | A bulb when there is a fix or another [code action](problems-and-language-tools.md#quick-fixes) | Opens the menu with them |
| Run icon | A green arrow next to `main()` | Opens the [run menu](run-and-debug.md#the-run-icon) |

- A right-click in the margin has the breakpoint, logpoint and hit count commands.
- ++ctrl+shift+bracket-left++ folds and ++ctrl+shift+bracket-right++ unfolds the block at the caret. These two are new.
- The symbols are not drawn in the minimap, so they do not colour its lines.

## Hover tip

The tip with the type and the documentation stays open while you move the mouse into it.

## Peek definition and references

Peek shows other code **below the current line**, so you do not leave the file.

| Command | Key |
|---|---|
| Peek Definition | ++alt+f12++ |
| Peek References | ++alt+shift+f12++ |

- Both are also in the `Go` menu and in the right-click menu of the editor.
- You can **edit in the view**. The first change opens the file in a tab in the background, so save (++ctrl+s++) and undo
  work as usual.
- ++escape++ closes the view.
- Commands that would change the file behind the view do nothing while the view has the keyboard.
- When you undo everything in a file that was not open before, the first typed letter is a separate undo step.

## Call hierarchy

++alt+shift+h++ (or `Go` > `Show Call Hierarchy`) opens a tab in the bottom panel with two groups:

- the functions that **call** this function
- the functions that this function **calls**

Open an entry with its arrow to load the next level. Right-click an entry for `Go to Call`, `Go to Function` and `Show Call
Hierarchy of This Function`. If the language server gives no answer in 30 seconds, the tab says so. Close and open the
entry to try again.

**Limits**

- The functions that a function calls need clangd 20 or newer. The callers work with older versions too.
- Without a workspace or a `compile_commands.json` file, clangd knows only the files whose tab was opened once.
- When files of different programs are open together, clangd can mix up their `main()` functions.
