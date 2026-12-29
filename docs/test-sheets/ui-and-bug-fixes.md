# Test steps: UI and bug fixes (29 December 2026)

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
