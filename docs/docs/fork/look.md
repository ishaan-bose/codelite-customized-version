# Colours, zoom and look

Everything on this page is in `Settings` > `Appearance`, and it changes at once, without a restart.

## Colour schemes

There are **two separate choices**:

- **App colours**: menus, panels, dialogs, lists, toolbars.
- **Code editor colours**: only the code. `Same as app` keeps both together.

The default is **VS Code Dark** for both. `App colours` has two more choices:

- **Follow the system**: uses one scheme for a dark desktop and one for a light desktop. Choose both below
  `When the app follows the system`.
- **Colours of the desktop**: no colour scheme, the program looks like your other programs.

### Eight new schemes

VS Code Dark, VS Code Light, Monokai, Nord, Catppuccin Mocha, Catppuccin Latte, High Contrast Dark, High Contrast Light.

### 41 schemes from base CodeLite

They were editor themes only. Now each of them can also colour the whole app:

Atom One-Dark, One Dark Pro, Atom One Light, Alacritty: dracula, Intellij Dracula, Gruvbox, Gruvbox Material Dark,
Github-Gruvbox-Theme, Tokyo Night, Tokyo Light, Solarized+, Solarized Light (Alternate), Tomorrow Night, Sublime Text 2, Tango
Dark, Xcode inspired, Classic Eclipse, Dark Flash Builder, Emacsen, Clasic Emacs, Gedit Original Oblivion, BlueHippo, My vim
dark, Oblivion, RecognEyes, Retta-light, Roboticket, Vim Desert, Vim Jellybeans Port, Darkside, Darkside-contrast,
Darkside-light, Earthsong, Earthsong-contrast, Earthsong-light, Legacy, Legacy-contrast, Legacy-light, Alacritty: alabaster,
Alacritty: Mariana, Alacritty: ubuntu.

Themes that you import in `File` > `Preferences` > `Theme and Fonts...` can be used too.

If you chose an editor theme in base CodeLite, it is kept as `Code editor colours`. The old defaults (Atom One-Dark and Atom
One Light) become `Same as app`.

## Zoom

| Key | What it does |
|---|---|
| ++ctrl+equal++ | Whole program larger |
| ++ctrl+minus++ | Whole program smaller |
| ++ctrl+alt+0++ | Whole program back to 100% |
| ++ctrl+0++ | Only the code back to its normal size |
| ++ctrl++ + mouse wheel | Only the code larger or smaller |

- The steps are 80, 90, 100, 110, 125, 150, 175 and 200%.
- Text, icons, rows, buttons and spacing change together.
- The commands are in `View` > `Appearance`. The ones for the code start with `Code Editor:`.

## Rows and interface font

- **Row height in lists**: `Compact` or `Comfortable`.
- **Interface font**: the font of menus, lists and buttons (6 to 24 points), with a button to go back to the font of the
  desktop. The font of the **code** is in `Theme and Fonts...`.

## The flat look

- Toolbars, tabs and borders are flat, with one accent colour. No grey gradients and 3D lines.
- Lists have no stripes. The selection is calm, and not strong orange.
- Buttons show when the mouse is over them.
- One set of line icons ([Lucide](https://lucide.dev), free licence in `svgs/line/`). The icons of file types keep their
  colours.
- Menus, tooltips, the completion list and messages have the same colours and borders.
- The Terminal panel follows the app colours.
- Icons follow a scheme change at once.
