#pragma once

/// Linux only: close an open menu, or the open list of a drop-down box, when the user goes to another program. Call it
/// once, when CodeLite starts.
///
/// GTK does not do this when the user goes away with the keyboard or the dock: the menu stays above all other windows
/// (seen on GNOME, also with Wayland, where CodeLite uses XWayland). An open menu holds the mouse and the keyboard, so
/// the main window gets no event about it either.
void CloseMenusWithTheirProgram();
