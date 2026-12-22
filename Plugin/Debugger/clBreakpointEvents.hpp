#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"

/// The user dragged a breakpoint to another line. GetFileName() is the file, GetLineNumber() the old line and GetInt()
/// the new line (both start from 1)
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_DBG_UI_MOVE_BREAKPOINT, clDebugEvent);
