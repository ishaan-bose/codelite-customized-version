# Keyboard shortcuts

## Four keymaps

| Keymap | For whom |
|---|---|
| **VS Code** (default) | Most people |
| **Visual Studio** | Users of Microsoft Visual Studio |
| **CLion** | Users of the JetBrains editors |
| **CodeLite Classic** | The shortcuts of base CodeLite |

Change it in one of these places:

- `File` > `Preferences` > `Keyboard Shortcuts...` > **Defaults**, then `OK`
- the `Keyboard shortcuts` list on the Welcome page

A keymap replaces all shortcuts. If you made your own, CodeLite asks first and saves a copy as
`keybindings.conf.own-shortcuts.bak`. A command that the keymap does not know keeps its CodeLite shortcut, if that key is free.

## Coming from base CodeLite

The first start moves your shortcuts to the new keymap once. Shortcuts that you changed are kept. The old file is saved as
`~/.codelite/config/keybindings.conf.v100.bak`.

## Several shortcuts, and two steps

- A command can have more than one shortcut. The menus show the first one.
- A shortcut can have **two steps**, for example ++ctrl+k++ ++ctrl+s++. Press the first, release, press the second.
- The status bar shows that CodeLite waits for the second key. ++escape++, a click, a menu, another window or 5 seconds end the
  waiting.
- To change a shortcut, double-click the command in the shortcuts window: change, add another, add one with two steps, or remove.

## Safety rules

- The window asks when another command already uses the shortcut, and warns about clashes when you press `OK`.
- A letter without ++ctrl++ or ++alt++ cannot be a shortcut, because then you could not type it.
- Shortcuts that change the code do **nothing** when the keyboard is in another field, for example in the search box.
- A command that is not available now shows a message in the status bar.
- Shortcuts are always written like `Ctrl+Shift+P`.

## All keys

`-` means no default shortcut. You can still run the command from the menu or the Command Palette, and give it a key. These
tables were made from the source code, for Linux.

### Find and go to

| Command | VS Code | Visual Studio | CLion | CodeLite Classic |
|---|---|---|---|---|
| Command Palette | `Ctrl+Shift+P`, `F1`, `Ctrl+Shift+A` | `Ctrl+Q` | `Ctrl+Shift+A` | `Ctrl+Shift+P` |
| Go to File | `Ctrl+P` | `Ctrl+T` | `Ctrl+Shift+N` | `Ctrl+Shift+R` |
| Go to Symbol in Workspace | `Ctrl+T` | - | `Ctrl+Alt+Shift+N` | - |
| Go to Symbol in File | `Ctrl+Shift+O` | `Alt+\` | `Ctrl+F12` | `Ctrl+Shift+O` |
| Go To Line | `Ctrl+G` | `Ctrl+G` | `Ctrl+G` | `Ctrl+G` |
| Go to Definition | `F12` | `F12` | `Ctrl+B` | `Alt+G` |
| Go to Implementation | `Ctrl+F12` | `Ctrl+F12` | `Ctrl+Alt+B` | - |
| Find References | `Shift+F12` | `Shift+F12` | `Alt+Shift+F7`, `Alt+F7` | - |
| Peek Definition | `Alt+F12` | `Alt+F12` | `Ctrl+Shift+I` | - |
| Peek References | `Alt+Shift+F12` | `Alt+Shift+F12` | `Alt+Shift+F12`, `Ctrl+Alt+F7` | - |
| Show Call Hierarchy | `Alt+Shift+H` | `Ctrl+K Ctrl+T` | `Ctrl+Alt+H` | - |
| Switch Header/Source | `Alt+O` | `Ctrl+K Ctrl+O`, `Alt+O` | `Ctrl+Alt+Home` | `F12` |
| Back | `Alt+Left` | `Alt+Left` | `Alt+Shift+Left`, `Ctrl+Alt+Left` | `Ctrl+,` |
| Forward | `Alt+Right` | `Alt+Right` | `Alt+Shift+Right`, `Ctrl+Alt+Right` | `Ctrl+.` |
| Next Problem | `F8` | `F8` | `F2` | `F4` |
| Previous Problem | `Shift+F8` | `Shift+F8` | `Shift+F2` | - |
| Next git change | `Alt+PageDown`, `Alt+F5` | - | `Alt+PageDown`, `Ctrl+Alt+Shift+Down` | - |
| Previous git change | `Alt+PageUp`, `Alt+Shift+F5` | - | `Alt+PageUp`, `Ctrl+Alt+Shift+Up` | - |
| Toggle Bookmark | `Ctrl+K Ctrl+K` | `Ctrl+K Ctrl+K` | `F11` | `Ctrl+B` |
| Next Bookmark | `Ctrl+K Ctrl+N` | `Ctrl+K Ctrl+N` | - | `F2` |
| Previous Bookmark | `Ctrl+K Ctrl+P` | `Ctrl+K Ctrl+P` | - | `Shift+F2` |
| Go to Bracket | `Ctrl+Shift+\` | `Ctrl+]` | `Ctrl+Shift+M` | `Ctrl+]` |

### Code

| Command | VS Code | Visual Studio | CLion | CodeLite Classic |
|---|---|---|---|---|
| Quick Fix | `Ctrl+.`, `Alt+Enter` | `Ctrl+.`, `Alt+Enter` | `Alt+Enter` | `Alt+Enter` |
| Rename Symbol | `F2`, `Shift+F6` | `F2`, `Ctrl+R Ctrl+R` | `Shift+F6` | - |
| Show the Refactor Menu | `Ctrl+Shift+R` | - | `Ctrl+Alt+Shift+T` | - |
| Show the Generate Menu | `Alt+Insert` | - | `Alt+Insert` | - |
| Format Document | `Alt+Shift+F`, `Ctrl+Alt+L` | `Ctrl+K Ctrl+D` | `Ctrl+Alt+L` | `Ctrl+I` |
| Format Selection | `Ctrl+K Ctrl+F` | `Ctrl+K Ctrl+F` | - | - |
| Code Completion | `Ctrl+Space` | `Ctrl+Space` | `Ctrl+Space` | `Ctrl+Space` |
| Complete Word | - | - | - | `Ctrl+Enter` |
| Show Parameter Info | `Ctrl+Shift+Space` | `Ctrl+Shift+Space` | `Ctrl+P` | `Ctrl+Shift+Space` |
| Insert Comment Block | - | `Ctrl+Shift+D` | `Ctrl+Shift+D` | `Ctrl+Shift+D` |

### AI agents

| Command | All keymaps |
|---|---|
| Launch an AI Agent | `Ctrl+Shift+C` |
| Force Stop | `Ctrl+Alt+Shift+X` |

### Editing

| Command | VS Code | Visual Studio | CLion | CodeLite Classic |
|---|---|---|---|---|
| Undo | `Ctrl+Z` | `Ctrl+Z` | `Ctrl+Z` | `Ctrl+Z` |
| Redo | `Ctrl+Y`, `Ctrl+Shift+Z` | `Ctrl+Y` | `Ctrl+Shift+Z` | `Ctrl+Y` |
| Cut | `Ctrl+X` | `Ctrl+X` | `Ctrl+X` | `Ctrl+X` |
| Copy | `Ctrl+C` | `Ctrl+C` | `Ctrl+C` | `Ctrl+C` |
| Paste | `Ctrl+V` | `Ctrl+V` | `Ctrl+V` | `Ctrl+V` |
| Toggle Line Comment | `Ctrl+/`, `Ctrl+K Ctrl+C`, `Ctrl+K Ctrl+U` | `Ctrl+K Ctrl+C`, `Ctrl+K Ctrl+U`, `Ctrl+/` | `Ctrl+/` | `Ctrl+/` |
| Toggle Block Comment | `Alt+Shift+A` | `Ctrl+Shift+/` | `Ctrl+Shift+/` | `Ctrl+Shift+/` |
| Duplicate Selection / Line | `Alt+Shift+Down` | `Ctrl+D` | `Ctrl+D` | `Ctrl+D` |
| Delete Line | `Ctrl+Shift+K` | `Ctrl+Shift+L` | `Ctrl+Y` | `Ctrl+L` |
| Cut Line | - | `Ctrl+L` | - | - |
| Move Line Up | `Alt+Up` | `Alt+Up` | `Alt+Shift+Up` | `Ctrl+Shift+Up` |
| Move Line Down | `Alt+Down` | `Alt+Down` | `Alt+Shift+Down` | `Ctrl+Shift+Down` |
| Insert Line Below | `Ctrl+Enter` | `Ctrl+Shift+Enter` | `Ctrl+Enter` | - |
| Insert Line Above | `Ctrl+Shift+Enter` | `Ctrl+Enter` | `Ctrl+Alt+Enter` | - |
| Indent Line | `Ctrl+]` | - | - | - |
| Outdent Line | `Ctrl+[` | - | - | - |
| Transpose Lines | - | `Alt+Shift+T` | `Ctrl+T` | `Ctrl+T` |
| Make Uppercase | - | `Ctrl+Shift+U` | `Ctrl+Shift+U` | `Ctrl+Shift+U` |
| Make Lowercase | - | `Ctrl+U` | `Ctrl+U` | `Ctrl+U` |
| Revert the git change | `Ctrl+K Ctrl+R` | - | `Ctrl+Alt+Z` | - |

### Selection and cursors

| Command | VS Code | Visual Studio | CLion | CodeLite Classic |
|---|---|---|---|---|
| Select All | `Ctrl+A` | `Ctrl+A` | `Ctrl+A` | `Ctrl+A` |
| Select Line | `Ctrl+L` | - | - | - |
| Expand Selection | `Alt+Shift+Right` | `Alt+Shift+=` | `Ctrl+W` | `Alt+Shift+Right` |
| Shrink Selection | `Alt+Shift+Left` | `Alt+Shift+-` | `Ctrl+Shift+W` | `Alt+Shift+Left` |
| Add Next Occurrence | `Ctrl+D` | `Alt+Shift+.` | `Alt+J` | `Ctrl+K` |
| Select All Occurrences | `Ctrl+Shift+L` | `Alt+Shift+;` | `Ctrl+Alt+Shift+J` | `Ctrl+Shift+K` |
| Add Cursor Above | `Ctrl+Shift+Up`, `Ctrl+Alt+Up` | `Ctrl+Shift+Up`, `Ctrl+Alt+Up` | - | - |
| Add Cursor Below | `Ctrl+Shift+Down`, `Ctrl+Alt+Down` | `Ctrl+Shift+Down`, `Ctrl+Alt+Down` | - | - |
| Split selection into lines | `Alt+Shift+I` | - | `Alt+Shift+G` | `Ctrl+Shift+L` |
| Select to Bracket | - | `Ctrl+Shift+]` | `Ctrl+Shift+E` | `Ctrl+Shift+E` |

### Search

| Command | VS Code | Visual Studio | CLion | CodeLite Classic |
|---|---|---|---|---|
| Find | `Ctrl+F` | `Ctrl+F` | `Ctrl+F` | `Ctrl+F` |
| Replace | `Ctrl+H` | `Ctrl+H` | `Ctrl+R` | `Ctrl+H` |
| Find Next | `F3` | `F3` | `F3` | `F3` |
| Find Previous | `Shift+F3` | `Shift+F3` | `Shift+F3` | `Shift+F3` |
| Find in Files (Search view) | `Ctrl+Shift+F` | `Ctrl+Shift+F` | `Ctrl+Shift+F` | `Ctrl+Shift+F` |
| Replace in Files | `Ctrl+Shift+H` | `Ctrl+Shift+H` | `Ctrl+Shift+R` | - |
| Next Search Result | `F4` | - | `Ctrl+Shift+Down`, `Ctrl+Alt+Down` | `F8` |
| Previous Search Result | `Shift+F4` | `Ctrl+F8` | `Ctrl+Shift+Up`, `Ctrl+Alt+Up` | `Ctrl+F8` |
| Search Selection in the Current File | - | `Ctrl+Shift+G` | `Ctrl+Shift+G` | `Ctrl+Shift+G` |
| Search Selection on the Web | `Ctrl+Shift+W` | `Ctrl+Shift+W` | - | `Ctrl+Shift+W` |

### Files and tabs

| Command | VS Code | Visual Studio | CLion | CodeLite Classic |
|---|---|---|---|---|
| New File | `Ctrl+N` | `Ctrl+N` | `Ctrl+N` | `Ctrl+N` |
| Open File | `Ctrl+O` | `Ctrl+O` | `Ctrl+O` | `Ctrl+O` |
| Open Folder | `Ctrl+K Ctrl+O` | `Ctrl+Alt+Shift+O` | - | - |
| Open Recent | `Ctrl+R` | - | `Ctrl+E` | - |
| Save File | `Ctrl+S` | `Ctrl+S` | `Ctrl+S` | `Ctrl+S` |
| Save As | `Ctrl+Shift+S` | - | `Ctrl+Shift+S` | `Ctrl+Shift+S` |
| Save All | `Ctrl+K S` | `Ctrl+Shift+S` | - | - |
| Reload File | - | - | - | `Ctrl+R` |
| Close | `Ctrl+W`, `Ctrl+F4` | `Ctrl+F4` | `Ctrl+F4` | `Ctrl+W` |
| Reopen Closed Tab | `Ctrl+Shift+T` | `Ctrl+K Ctrl+Z` | - | - |
| Keep Preview Tab Open | `Ctrl+K Enter` | - | - | - |
| Pin or Unpin Tab | `Ctrl+K Shift+Enter` | - | - | - |
| Split Editor | `Ctrl+\` | - | - | - |
| Next tab | `Ctrl+PageDown` | `Ctrl+Alt+PageDown` | `Alt+Right` | `Ctrl+PageDown`, `Ctrl+Alt+Right` |
| Previous tab | `Ctrl+PageUp` | `Ctrl+Alt+PageUp` | `Alt+Left` | `Ctrl+PageUp`, `Ctrl+Alt+Left` |
| Show Recent Tabs Dialog | `Ctrl+Tab` | `Ctrl+Tab` | `Ctrl+Tab` | `Ctrl+Tab` |
| Move Tab Left | `Ctrl+Shift+PageUp` | `Ctrl+Shift+PageUp` | `Ctrl+Shift+PageUp` | `Ctrl+Shift+PageUp` |
| Move Tab Right | `Ctrl+Shift+PageDown` | `Ctrl+Shift+PageDown` | `Ctrl+Shift+PageDown` | `Ctrl+Shift+PageDown` |
| Copy Path Relative to Workspace | `Ctrl+Alt+Shift+C` | `Ctrl+Alt+Shift+C` | `Ctrl+Alt+Shift+C` | `Ctrl+Alt+Shift+C` |
| Open Terminal | - | `Ctrl+Shift+T` | `Ctrl+Shift+T` | `Ctrl+Shift+T` |
| Open Containing Folder | `Ctrl+Alt+Shift+T` | `Ctrl+Alt+Shift+T` | - | `Ctrl+Alt+Shift+T` |
| Print | - | `Ctrl+P` | - | `Ctrl+P` |
| Exit | `Ctrl+Q` | `Alt+X` | `Ctrl+Q` | `Alt+X` |

### Views and window

| Command | VS Code | Visual Studio | CLion | CodeLite Classic |
|---|---|---|---|---|
| Side Bar | `Ctrl+B` | `Ctrl+Alt+W` | `Ctrl+Alt+W` | `Ctrl+Alt+W` |
| Explorer | `Ctrl+Shift+E` | `Ctrl+Alt+L` | `Alt+1` | - |
| Source Control | `Ctrl+Shift+G` | `Ctrl+0 Ctrl+G` | `Alt+9` | - |
| Run and Debug | `Ctrl+Shift+D` | `Alt+5`, `Ctrl+Alt+D` | `Alt+5` | `Alt+5`, `Ctrl+Alt+D` |
| Problems | `Ctrl+Shift+M` | `Ctrl+\ Ctrl+E` | `Alt+6` | - |
| Output | `Ctrl+J` | `Ctrl+Alt+O` | `Alt+4` | `` Ctrl+` `` |
| Terminal | `` Ctrl+` `` | `` Ctrl+` `` | `Alt+F12` | `F6` |
| Zen Mode | `Ctrl+K Z` | - | `Ctrl+M` | `Ctrl+M` |
| Full Screen | - | `Alt+Shift+Enter` | - | - |
| Navigation Bar | `Ctrl+Alt+N` | `Ctrl+Alt+N` | `Ctrl+Alt+N` | `Ctrl+Alt+N` |
| Menu Bar | `` Alt+` `` | `` Alt+` `` | `` Alt+` `` | `` Alt+` `` |
| Minimap | `Alt+M` | `Alt+M` | `Alt+M` | `Alt+M` |
| Plugins Toolbar | - | `F1` | `F1` | `F1` |
| Word Wrap | `Alt+Z` | `Ctrl+E Ctrl+W` | - | - |
| Fold | `Ctrl+Shift+[` | `Ctrl+M Ctrl+S` | `Ctrl+-` | - |
| Unfold | `Ctrl+Shift+]` | `Ctrl+M Ctrl+E` | `Ctrl+=` | - |
| Toggle Current Fold | - | `Ctrl+M Ctrl+M` | `Ctrl+.` | `Alt+Right` |
| Toggle All Folds | - | `Ctrl+M Ctrl+L` | `Ctrl+Shift+-` | - |
| Zoom In (whole app) | `Ctrl+=` | `Ctrl+=` | `Ctrl+Alt+=` | `Ctrl+=` |
| Zoom Out (whole app) | `Ctrl+-` | `Ctrl+-` | `Ctrl+Alt+-` | `Ctrl+-` |
| Reset Zoom (whole app) | `Ctrl+Alt+0` | `Ctrl+Alt+0` | `Ctrl+Alt+0` | `Ctrl+Alt+0` |
| Reset Zoom (code editor) | `Ctrl+0` | - | `Ctrl+0` | `Ctrl+0` |
| Whitespace: invisible | `Alt+Shift+F1`, `Alt+F1` | `Alt+Shift+F1`, `Alt+F1` | `Alt+Shift+F1`, `Alt+F1` | `Alt+Shift+F1`, `Alt+F1` |
| Whitespace: show always | `Alt+Shift+F2`, `Alt+F2` | `Alt+Shift+F2`, `Alt+F2` | `Alt+Shift+F2`, `Alt+F2` | `Alt+Shift+F2`, `Alt+F2` |
| Whitespace: visible after first indent | `Alt+F3` | `Alt+F3` | `Alt+F3` | `Alt+F3` |
| Settings | `Ctrl+,` | - | `Ctrl+Alt+S` | `Alt+O` |
| Keyboard shortcuts | `Ctrl+K Ctrl+S` | - | - | - |
| Environment Variables | - | `Ctrl+Shift+V` | `Ctrl+Shift+V` | `Ctrl+Shift+V` |

### Build, run and debug

| Command | VS Code | Visual Studio | CLion | CodeLite Classic |
|---|---|---|---|---|
| Build Workspace | `Ctrl+Shift+B` | `Ctrl+Shift+B` | `Ctrl+F9` | `Ctrl+Shift+B` |
| Build Project | `F7` | `F7` | - | `F7` |
| Compile Current File | `Ctrl+F7` | `Ctrl+F7` | `Ctrl+Shift+F9` | `Ctrl+F7` |
| Compile Current File's Project | `Ctrl+Shift+F7` | `Ctrl+Shift+F7` | `Ctrl+Shift+F7` | `Ctrl+Shift+F7` |
| Build and Run Project | `Ctrl+F9` | `Ctrl+F9` | - | `Ctrl+F9` |
| Active Project Settings | `Ctrl+Alt+,`, `Alt+F7` | `Ctrl+Alt+,`, `Alt+F7` | - | `Ctrl+Alt+,`, `Alt+F7` |
| Run Without Debugging | `Ctrl+F5` | `Ctrl+F5` | `Shift+F10` | `Ctrl+F5` |
| Run Current File | - | - | `Ctrl+Shift+F10` | - |
| Debug Current File | - | - | `Alt+Shift+F9` | - |
| Run Configurations | - | - | `Alt+Shift+F10` | - |
| Start / Continue Debugging | `F5` | `F5` | `F9` | `F5` |
| Stop debugger | `Shift+F5` | `Shift+F5` | `Ctrl+F2` | `Shift+F5` |
| Restart Debugger | `Ctrl+Shift+F5` | `Ctrl+Shift+F5` | `Ctrl+F5` | `Ctrl+Shift+F5` |
| Attach to process | - | `Ctrl+Alt+P` | `Alt+Shift+F5`, `Ctrl+Alt+F5` | - |
| Toggle Breakpoint | `F9` | `F9` | `Ctrl+F8` | `F9` |
| Step Over | `F10` | `F10` | `F8` | `F10` |
| Step Into | `F11` | `F11` | `F7` | `F11` |
| Step Out | `Shift+F11` | `Shift+F11` | `Shift+F8` | `Shift+F11` |
| Step Over Instruction | `Ctrl+F10` | - | `Ctrl+F10` | `Ctrl+F10` |
| Run to Cursor | - | `Ctrl+F10` | `Alt+F9` | - |
## Mouse with keys

| Action | Result |
|---|---|
| ++ctrl++ + click | Add a cursor |
| ++alt++ + click | Go to definition |

You can change this in `Settings` > `Code` > `Go to definition with`.

## Good to know

- GNOME uses some keys itself, for example ++alt+f7++ to move a window, and CodeLite never gets them. The first shortcut of a
  command is always one that GNOME leaves free. The key of other editors stays as the second one, for other desktops. If you
  already used this fork, the first start adds the new keys to your shortcuts.
- These keys are reserved for features that do not exist yet: extract function, extract variable, surround with, insert snippet
  and complete statement. They do nothing, and the commands have no menu entry.
- The cscope plugin uses ++ctrl+0++ to ++ctrl+4++. In the CLion and CodeLite Classic keymaps ++ctrl+0++ is then used twice.
- The plugins add their own keys, for example ++ctrl+alt+c++ (New File Comparison).
