# Mouse

The idea: a click that misses by a few pixels should still do what you meant.

## Borders between panels

- The line is thin, but you can grab it up to 4 pixels beside it. This press never selects text in the editor.
- Drag it far into a panel to close the panel. Move back before you release the button to open it again.
- A double click gives the default size back.
- ++escape++ cancels the drag. This also works for the borders inside dialogs.
- The two-way arrow is shown only at the border, and it goes away when the mouse leaves it.

The splitters in Manage Plugins and in Local History remember their place.

## Trees and lists

- The empty space to the left of an arrow is part of the arrow. Check boxes react over the full height of the row.
- A double click on an arrow only opens and closes the entry.
- A click below the last row clears the selection.
- ++shift++ + click selects from the last clicked row, ++ctrl++ + click adds one row.
- A drag can leave the window and come back. Near the top and the bottom the list scrolls. The nearest folder that can take
  the files is marked. ++escape++ stops the drag.
- When a drop is not possible (for example files and projects together), the reason is in the status bar.
- Borders of column headers are easier to grab. A double click fits the column to its text.

## Editor

- A faint dot shows where a click adds a breakpoint. Drag a breakpoint to move it. A very small movement is still a click.
- The git strip gets wider near the mouse. Fold arrows appear when the mouse is over the margins.
- The tip at a name stays open while you move the mouse into it.
- ++alt++ + click works just beside a name too.

## Buttons and bars

- A button does its work only when you press **and** release on it. Move away before you release to cancel.
- Every button is at least 24 pixels wide and high.
- Status bar tips say what a click does.
- In the build log, a double click anywhere on an error line opens the place.
- The debugger toolbar floats. Drag its left edge to move it.

## Every drag ends

If the program does not get the release of the button (for example, the screen was locked), the drag is cancelled by itself.
The label does not stay on the screen, and the panel does not follow the mouse.
