#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"

/// The user dragged a breakpoint to another line. GetFileName() is the file, GetLineNumber() the old line and GetInt()
/// the new line (both start from 1)
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_DBG_UI_MOVE_BREAKPOINT, clDebugEvent);

// During a debug session the breakpoints can belong to the plugin of the debugger, and the breakpoints manager is
// empty. Send these events with ProcessEvent(). When nobody handles them, use the breakpoints manager.

/// Ask for the breakpoint of a line. GetFileName() is the file and GetLineNumber() the line (starts from 1). The plugin
/// adds it to GetBreakpoints(). When the event is handled and the list is empty, the line has no breakpoint
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_DBG_UI_GET_BREAKPOINT, clDebugEvent);

/// The user added, changed or deleted the breakpoint of a line. GetBreakpoints() has the new breakpoint, and is empty
/// when it was deleted. An empty GetFileName() means a breakpoint without a line, for example of a function
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_DBG_UI_SET_BREAKPOINT, clDebugEvent);

/// Ask for all the breakpoints. The plugin adds them to GetBreakpoints()
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_DBG_UI_GET_ALL_BREAKPOINTS, clDebugEvent);
