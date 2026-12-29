# Test steps: UI fixes, bug fixes and Python (29 December 2026)

Build and install first (`./build.sh --cmake`, then `cd .build-release && sudo make install`).

## Make the two test files (in a terminal)

```bash
mkdir -p /tmp/sheet
printf '#include <cstdio>\n\nstruct Widget {\n    int size;\n};\n\nint main()\n{\n    Widgt w;\n    const int k = 1;\n    k = 2;\n    int zero = 10 / 0;\n    std::printf("%%d\\n", zero)\n    return 0;\n}\n' > /tmp/sheet/colours.cpp
printf '// %s END\n' "$(printf 'x%.0s' {1..2000})" > /tmp/sheet/long.cpp
```

## A. Window, menu and side bar

| # | Do this | You should see |
|---|---|---|
| 1 | Close and start CodeLite five times. | The window is never a tiny box. |
| 2 | Look at the menu bar. | `File`, `Edit`, `Settings`, `Selection`, ... Clicking `Settings` opens the Settings window. |
| 3 | Look at the icons on the left edge. Click the books icon (`Libraries`). | A `Libraries` page. It is no longer under the workspace tree. |
| 4 | Turn on `AI` > `Use AI`. | A robot head icon directly under the other icons. It does not move when you drag the top edge of the bottom panel (Ctrl+J). |

## B. Underlines and light bulb (`File` > `Open File...` > `/tmp/sheet/colours.cpp`)

| # | Do this | You should see |
|---|---|---|
| 1 | Wait a few seconds. | `Widgt` (line 9) and `return` (line 14) magenta, `=` (line 11) red, `/` (line 12) yellow. Lines 3 and 10 have no mark. |
| 2 | Move the mouse onto `Widgt`. | A message about the unknown name, and `Click here for a quick fix (Alt+Enter)`. |
| 3 | Press and release on the light bulb of line 14. | A `Quick Fix` menu with `insert ';'`. It stays open after you release the button. |
| 4 | Press Enter. | The `;` is added after line 13, and the mark and bulb are gone. |
| 5 | Right-click the tab, `Pin Tab`. Type a space in the code. | The tab shows the pin and a small dot (not saved). Ctrl+S removes the dot. |

## C. Another program changes a file

| # | Do this | You should see |
|---|---|---|
| 1 | With `colours.cpp` open and saved, run `echo "// one" >> /tmp/sheet/colours.cpp`, then click CodeLite. | The new line appears. No question window. |
| 2 | Type `// mine` on line 2, do not save. Run `echo "// two" >> /tmp/sheet/colours.cpp`, click CodeLite. | The file is reloaded. The bottom line says `Another program changed ... Ctrl+Z brings your unsaved changes back`. |
| 3 | Press Ctrl+Z. | `// mine` is back. |

## D. Very long line

| # | Do this | You should see |
|---|---|---|
| 1 | Open `/tmp/sheet/long.cpp` (turn word wrap off if it is on). Drag the bottom scroll bar to the far right. | `END` is visible. |

## E. Libraries (needs a C++ project made by CodeLite)

| # | Do this | You should see |
|---|---|---|
| 1 | Open your project with GoogleTest (the one with the LTO line). Open the `Libraries` icon. | The list of libraries. A library that is not built for your current `xmake.lua` settings says `not downloaded yet`. |
| 2 | If `#include "gtest/gtest.h"` is red: read the bar above the code, then press F7. | The bar explains that the library must be built again. After the build the red mark goes. |
| 3 | Click `Add Library...` and type `gSOAP`. | No entry called gSOAP (12 libraries that needed setup by hand are removed). |

Part E step 1 and 2 were NOT run with the real Xmake. Please tell us what you see.

## F. Python: set up and new project

| # | Do this | You should see |
|---|---|---|
| 1 | `Tools` > `Set Up This Computer...`. Tick `Python`, untick the rest, click `Download and Install`. (If Python already says `Ready`, skip this.) | After a minute or so, Python says `Ready`. No password is asked. |
| 2 | `File` > `New Python Project...`. Keep the name `my_project` (or pick a new one) and click `Create`. | `main.py`, `pyproject.toml`, `.gitignore` and `.venv`. A green run icon next to `if __name__ == "__main__"`. |
| 3 | Press Ctrl+F5. | `Hello from Python!` in the terminal. |
| 4 | Click in the line with `print`, press F9, then F5. | The program stops on that line. Press Shift+F5 to stop. Press F9 again. |

## G. Python: libraries

| # | Do this | You should see |
|---|---|---|
| 1 | In `main.py`, type `import requests` and `import cv2` on the first two lines and save. | A bar: `The library requests is not in your project.` |
| 2 | Click `Add...` on the bar, then `Add` in the window. | `requests is in your project now.` and `pyproject.toml` lists it. Close the window. |
| 3 | Look at `main.py`. | `cv2` has a magenta mark and the bar names the library `opencv-python`. |
| 4 | Click on `cv2` and press Alt+Enter. | The first entry is `Add the library "cv2"...`. It opens the window with `opencv-python`. Click `Close`. |
| 5 | Click the `Libraries` icon on the left. | `requests` with its version. |
| 6 | Remove the line `import cv2`, then click the `pyproject.toml` tab (open the file first) and press F5. | `main.py` comes to the front and runs. |

## H. Python: tests

| # | Do this | You should see |
|---|---|---|
| 1 | Make a new file `test_math.py` in the project with the text below this table, and save. | A green run icon next to `def test_add`. |
| 2 | Click the icon, `Run Test`. | A message that pytest is needed. Click `Add pytest...`, then `Add`, then `Close`. |
| 3 | Click the icon, `Run Test` again. | `1 passed` in the terminal. |
| 4 | Click in the `assert` line, press F9, click the icon, `Debug Test`. | It stops on that line. Press Shift+F5. |
| 5 | `Run` > `Run All Tests`. | A `Tests` terminal with `1 passed`. |

```python
def add(a: int, b: int) -> int:
    return a + b


def test_add() -> None:
    assert add(2, 3) == 5
```

## I. A project that you did not make

| # | Do this | You should see |
|---|---|---|
| 1 | In a terminal: `cp -r ~/Projects/my_project ~/py-copy` (change the path if your project is elsewhere). Then `File` > `Open Folder...`, pick `py-copy`, and open its `main.py`. | A question: `... Do you trust this project?` with `Trust It` and `Not Now`. |

## J. Assembly (C++ and Rust)

Use any C++ or Rust project made by CodeLite.

| # | Do this | You should see |
|---|---|---|
| 1 | Open a source file, click in a line inside `main` that does some work, press F9, then F5. | The program stops on that line. |
| 2 | In the debugger panel, click the `Disassemble` tab. | The name of the function, and its assembly from the first instruction: address, `<+number>`, instruction. The current line is marked. Registers on the right. |
| 3 | Press Shift+F5, then F9 on the same line. | The debugger ends and the breakpoint is gone. |

## K. AI on C++ and Rust (needs an AI agent with an account)

Switch on `AI` > `Use AI`, open a C++ or Rust project, build it once (F7) and start an agent from the `AI` menu.

| # | Do this | You should see |
|---|---|---|
| 1 | Ask: `Show me the assembly of the function main and explain it.` (Use any function of your program.) | The agent uses `codelite-tools disassembly` and explains the instructions. It does not start your program. |
| 2 | In `AI` > `Project AI Settings...`, tick `Allow run` and save. Ask: `Debug the program with an argument that it understands and show me the local variables at a breakpoint in main.` | The debugger opens, the agent sets a breakpoint and shows variables. No question window about cancelling the debugger. |
| 3 | (A project with tests.) Ask: `Run the tests. Make one fail first, then debug that one test.` | The agent sees that a test failed, stops inside that test, and fixes it again if you ask. |
| 4 | Open a source file, click into the code and press Ctrl+Alt+Shift+X. | The agent stops (open its tab: `Stopped.`). No strange character appears in the code. |
