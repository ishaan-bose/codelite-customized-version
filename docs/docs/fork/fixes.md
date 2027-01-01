# List of fixes

Besides the new features, this fork fixes many bugs. Some are bugs of base CodeLite, others came with the new features and were
fixed before you saw them. The list is by area. "Base" marks bugs that base CodeLite has too.

## Freezes and crashes

- Base: a buffer could be written one byte too far when the output of a process filled it.
- Base: the search never ended when a regular expression matched an empty text.
- The first letter on the last line of a saved file could freeze the program.
- The program crashed on a zoom or colour change after a workspace was closed.
- Base: `Close Workspace` and `Reload Workspace` in the right-click menu of the Workspace view could crash the program.
- The Search tab froze the window for more than a minute with 20,000 files.
- A tab with an open peek view could crash when it was closed.
- Base: the help next to the completion list could crash with a wrong index.
- Base: an error answer of a language server with an unknown number could crash the program.

## Files

- Base: a file that was deleted by another program gave no sign, ++ctrl+s++ did nothing, and closing the tab lost the text.
- Base: the refresh could read a file while another program was still writing it.
- Base: the refresh could use another encoding than the one the file was opened with.
- Base: saving a UTF-16 file damaged it: the mark at the start said UTF-16, but the text was written as UTF-8. UTF-16 and UTF-32 files now
  stay what they are, also without a mark. The Copyrights plugin had the same bug.
- Base: files in UTF-16 were not searched.
- `Reload` and `Choose` did nothing for a file with unsaved changes.
- Saving wrote over the changes of another program without asking.
- The "files were modified" question could open twice.
- Replace in Files wrote every file as UTF-8. It now keeps the encoding.
- Base: Replace in Files and Replace All with `^` removed too much.
- `Cancel` in the "save files" question did not stop Replace in Files.
- Base: files that are not UTF-8 were silently not searched.
- New, deleted and replaced files show up in the Explorer and in the editor by themselves.

## Completion and typing

- A new installation had no real completion: the language server plugin was off, and clangd did not start for a single file.
- Base: the position in a line was sent in bytes, so completion was at the wrong place after letters such as é.
- An emoji before the caret doubled a letter.
- A late completion list took the keyboard from the find bar. The list stayed open after a click somewhere else, and blocked the
  mouse wheel.
- ++tab++ jumped to the end of the file after formatting or a refresh, or replaced a new name with another entry.
- Base: ++ctrl+d++ and "select all occurrences" selected wrong text: parts of words, too few letters after é, or nothing when the
  find bar used regular expressions.
- Indent and Outdent changed only the line of one cursor.
- ++ctrl++ + click beside a name added a hidden second cursor when this click means "go to definition".
- Go to definition with the mouse did not work reliably. It now jumps when the button is pressed.

## Editor view

- The symbol highlight misses no uses in files with errors, and it is not skipped when the completion list was open.
- Peek jumped to the last line after formatting. ++escape++ closed peek and not the completion list. Local History inside peek
  used the file behind it.
- Sticky scroll kept its old height after a zoom, and could cover peek.
- The minimap coloured whole lines that had a git, logpoint or run mark.
- Revert in the git window could change another place when the git data was read again at that moment.
- Call Hierarchy stayed on "Loading..." when the language server started again.
- Base: many themes drew the indent guides in the colour of the background.

## Language servers and Problems

- Errors that were not there showed up when the last line of a file has no line break.
- Typing while a server started left it with old text, so the errors were on wrong lines.
- The last letters that you typed were sometimes not sent, so old errors stayed. The same happened after changes in peek, after
  Replace All, and in tabs in the background.
- A restart for C++ removed the Python problems, and the other way round. Now each server keeps its own.
- After a restart, all tabs are sent again.
- Problems of a renamed, moved, deleted or "saved as" file, and of a stopped server, go away.
- Base: one failed request restarted the whole server.
- A server that crashed too often was silent. Now a message has the buttons to repair it.
- A header that another program changed is noticed.
- Late results of the formatter, quick fixes and Rename Symbol are dropped when you typed in the meantime. Base: the text that you
  typed during formatting was lost.
- Build errors stay in the list when a file is closed or a server restarts. Short paths are made complete, so an error is not
  listed twice.
- The Problems list keeps its scroll position and the selected row.
- A failed build of a single file could say "completed successfully".
- ruff formatted also when its setting was off. Other Python servers stayed off after the Python tools were switched off.
- Two Python projects with their own virtual environments disturbed each other.
- An old timer could cut off a new quick fix request.

## Debugger and terminal

- The start commands for gdb in the settings were not used.
- A breakpoint that belongs to several places, for example in a template, did not stay.
- ++f5++ and ++ctrl+f5++ in a folder did nothing, without a message, when the `Program` of the workspace was wrong or had a space
  in its path. Now it runs, or a message says what is wrong.
- The first program that opened the Terminal panel did not get the keyboard, so you could not type into it.
- A terminal closed at once when the folder of the workspace did not exist any more.
- Debugging stopped with a message about a missing terminal program. `xterm` is not needed now.
- ++f5++ on a Python file could start the C++ project.
- Breakpoints were lost when CodeLite closed during a Python or lldb session, or when the debugger crashed.
- Logpoints, conditions and hit counts that were added during a Python session did nothing and were lost. Removed breakpoints still
  stopped the program, and disabled ones came back.
- Base: function breakpoints and watchpoints were deleted by a Python or lldb session.
- Breakpoints follow lines that are added during a session.
- Conditional and hit count breakpoints had no visible mark.
- Stop did nothing while the Python debugger was starting. The window was blocked during this time.
- `Enable All` and `Disable All Breakpoints` did nothing in a session.
- Base: two lines of gdb output could be joined, so the debugger hung at the start or lost a logpoint line.
- Base: a breakpoint on the line of `main()` or on its `{` did nothing. The program ran past it.
- Base: with "raise CodeLite" off, the program was seen as running after a breakpoint.
- Base: a fast second command in the Debug Console lost the first answer.
- Two files with the same name shared one Run tab. Special characters in folder names broke the `cd` command.
- A middle click on a terminal tab could close the wrong one.
- The long name of a terminal was drawn over the next tab. With many terminals, the last tabs could not be reached.
- Old line arrows stayed after fast steps.
- Debug windows could stay empty.
- Base: after a step, the Variables view of a debug adapter could show the registers of the processor under Locals.
- Variables that the debugger cannot read now show a message and not an empty list.

## Keyboard, search and menus

- Base: an open menu or drop-down list stayed on the screen, over the other program, after a change to another window.
- Some commands only had a key that GNOME uses itself, for example ++alt+f7++ for Active Project Settings. Each has a free key now.
- Shortcuts for the code changed the file while you typed in another field.
- Shortcuts and the palette ran commands that were grey in the menu.
- After ++ctrl+k++ and a click, the next letter was lost or ran a command.
- A plain letter was accepted as a shortcut.
- Base: ++f3++ forgot the regular expression. Base: Find did nothing after a click in the side bar.
- ++ctrl+f++ on selected code found nothing with regular expressions on, or with letters such as é (base).
- ++ctrl+h++ after a click in the bottom panel opened with grey buttons.
- The debugger keys did not work while the terminal had the keyboard.
- Base: ++ctrl+p++ did nothing without a workspace. Now it says why.
- On/off commands with your own shortcut only switched off (base).
- In the Search view, letters after ++enter++ went to the start of the text. A folder that does not exist was ignored.
- A new search was cancelled by the end of the old one.
- `Select All Matches` could freeze on a very large file.
- The keyboard went nowhere after a message was closed.
- Shortcuts did nothing when the Problems list had the keyboard and no row was selected. ++slash++ twice in a list added a second
  search bar.
- The Replace buttons were cut after a zoom change.

## Mouse and panels

- On GNOME, dragging a dialog (Settings, message boxes...) dragged the whole CodeLite window with it.
- The title of the window kept the name of the previous file after a click on an already open file in the file list.
- The pale breakpoint circle under the mouse can only be on one line at a time.
- The two-way arrow stayed after the mouse left a border, and on the buttons of the find bar.
- The two-way arrow could also stay over the file list and other parts of the window after a click in the editor.
- A border behind a dialog or a popup changed the mouse pointer, and could take the click.
- Base: a right-click on an inactive tab and `Close` closed the **active** file.
- After a drag over a closed folder, the folder was moved and not the file.
- In a file list that was scrolled to the right, a click did not open the file.
- Hiding the maximised bottom panel left an empty window. A panel that was opened meanwhile disappeared later.
- A saved panel height could cover the editor.
- ++escape++ did not stop a drag. A drag did not end when the release of the button was lost.
- Files that change during a drag cannot crash the file list any more.
- The Explorer and other side bar pages could be empty after the window was maximised.
- ++f2++ did nothing after a click on the icon of a file.
- Base: `Mouse scroll switches tabs` and `Output tabs orientation` did nothing.

## Settings, colours and layout

- Long messages, for example in the corner or in the setup windows, could be one line that was cut at the end.
- A long column title over short values was cut.
- The mouse wheel on the Welcome page could replace all shortcuts.
- `New File` and `Open File...` on the Welcome page did nothing.
- Long texts in table columns, table headers, the status bar and the path bar are shortened in the middle. They cannot cover the
  text beside them.
- A new interface font was lost when the window was closed.
- `Reset Layout` with a hidden side bar left an empty area. Hidden side bars had cut icons after a zoom.
- Base: the layout had two names for the same file, so sizes could be lost at exit.
- Theme and Fonts kept the old colours for one language after a change from dark to light.
- A fixed colour scheme got wrong parts when the desktop changed between dark and light.
- The Settings window opened much too large after a smaller zoom.
- Leaving Zen Mode after a restart showed an empty side bar. The right side bar forgot its state and width.
- The Settings button did not close an open menu.
- Base: impossible numbers were accepted.
- ++escape++ did not close the workspace settings of a folder.
- Text dialogs did not have the keyboard, so letters went into the code. On GNOME their lower part was cut.
- On Wayland the Command Palette shrank and no picture followed a drag. The program uses X11 now.
- ++escape++ did nothing after `Apply`.
- Icons in the file list kept the old colours until a restart. A colour scheme that was deleted is shown correctly in the
  settings, and the "Recent folders" title is gone when its list is empty.
- Long names in the settings are not cut.

## AI agents and what was found while testing them

- The Command Palette did nothing for commands that a plugin handles in its own menu, for example those of the AI agents.
- Base: build output with letters that are not ASCII, such as the quotes of gcc, lost whole parts of an error message.
- The agents were not found when they are in `~/.local/bin`, `~/.opencode/bin` or a folder of npm.
- The login of an agent could not open the browser, and a click on a link in the tab of the agent did nothing.
- A page that opened while the Welcome page was visible stayed behind it.
- `Check for Risks` of Review Buddy did not tell you when it found something and the agent removed it.

- Questions said that the AI had changed the project, also when it had not. Now they say that it may have, and they appear only in projects
  where you started an agent.
- An agent went on in its lock after AI was switched off for the project. Now this ends it.

## Projects and builds

- `Rebuild Project` of an Xmake project always counted 0 warnings.
- Base: `New File` and `New Folder` in the right-click menu of a folder used the folder that was selected before, not the one that you clicked.
- Base: in a project folder, `Stop Build` ended with "build completed successfully". Now it says that you cancelled it.

## Later fixes

- The light bulb menu and the menu of the run icon closed again when the mouse button was released.
- A pinned tab did not show that the file has unsaved changes.
- The horizontal scroll bar stopped before the end of a very long line.
- After a change in `xmake.lua`, a library could show as added and ready while the code said `file not found`.
- The main window could start very small.
- A name from a header of your own project sometimes had only a red error and no offer to include the header. CodeLite now looks in the project's headers itself.
- The AI tab with OpenCode 2 closed at once when `Model` was filled in.
- A hover box closed at the smallest mouse movement.
- `Tab` with part of a line selected deleted the text. Now it indents the line.
- The scroll bar blinked when you clicked a line, and dragging it was jumpy in long files. The setting
  `Auto-adjust horizontal scrollbar width` caused this and is removed: the scroll bar is now as long as the longest line
  you have seen.
- With several cursors, `Enter`, comment toggling, the line commands and accepting a completion worked only at one
  cursor, and typing `)` could delete text at the other cursors.
- The editor split was gone after a restart.
- A double-click or ++f8++ on a build error of an Xmake project did nothing when the line started with `error:`.
- Windows: a zoom step took about 7 seconds. Now it takes about 1 second or less.
- Windows: menus did not grow with the zoom, also right-click menus and submenus.
- Windows: after a change between dark and light, buttons and scroll bars kept the old colours until a restart.
- Windows: files in folders with accented letters in the name were not read correctly.

## Known problems that are still open

- AI agents do not work for projects on another computer (SSH). The limits of the lock are in [AI agents](../AI/agent_host.md).

- Windows: the names in the menu bar (`File`, `Edit`...) do not zoom.
- Windows: with zoom and the dark theme, right-click menus have a white border.
- ++f8++ does nothing when you are already on the only build error.
- lldb ignores logpoints and hit counts.
- A new `pip` package can keep its error mark until a restart.
- Once, after mixed zoom changes and a forced stop, the side bar started too narrow. This could not be repeated.
