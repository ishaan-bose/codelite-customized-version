#pragma once

#include "codelite_exports.h"

#include <cstddef>
#include <string>

/// A logpoint is a breakpoint that prints a message and does not stop. The message can contain expressions inside of
/// braces: `sum is {total} after {i} items`. Use `{{` and `}}` for real braces
namespace Logpoint
{
/// Return false when the braces do not match or an expression is empty
WXDLLIMPEXP_SDK bool IsValid(const std::string& message);

/// The arguments of gdb's `-dprintf-insert`, after the location: `"sum is %s\n" "$cl_str(total)"`
WXDLLIMPEXP_SDK std::string ToGdbArguments(const std::string& message);

/// A one line gdb command that defines the `$cl_str(value)` function, which converts any value to a string. The
/// pretty printers of gdb are used, so STL containers are readable
WXDLLIMPEXP_SDK std::string GetGdbHelperCommand();

/// Quote a string for a gdb/MI command
WXDLLIMPEXP_SDK std::string QuoteMI(const std::string& str);
/// The opposite: the content of a quoted gdb/MI string
WXDLLIMPEXP_SDK std::string UnquoteMI(const std::string& str);

/// debugpy: the Debug Adapter client has no log message or hit count for a breakpoint, but a condition can do both.
/// Build one Python expression from the user condition, the hit count (0 or 1: not used) and the log message (can be
/// empty). `key` identifies the breakpoint
WXDLLIMPEXP_SDK std::string
ToPythonCondition(const std::string& condition, size_t hit_count, const std::string& message, const std::string& key);
} // namespace Logpoint
