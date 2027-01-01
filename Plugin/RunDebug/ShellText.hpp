#pragma once

#include "codelite_exports.h"

#include <string>
#include <utility>
#include <vector>

/// Builds the shell commands that run a single file
namespace ShellText
{
using Environment_t = std::vector<std::pair<std::string, std::string>>;

/// Quote a string for a POSIX shell
WXDLLIMPEXP_SDK std::string Quote(const std::string& str);

/// Parse `NAME=value` lines. Empty lines, comments (#) and lines that have no valid name are ignored
WXDLLIMPEXP_SDK Environment_t ParseEnvironment(const std::string& text);

/// `env NAME='value' <program...> <args>`. The words of `program` are quoted, `args` is used as is: the user can write
/// shell syntax there
WXDLLIMPEXP_SDK std::string
BuildRunCommand(const Environment_t& env, const std::vector<std::string>& program, const std::string& args);

/// The same for cmd.exe: `set "NAME=value" && "program" "word" args`. Windows file names can not contain "
WXDLLIMPEXP_SDK std::string
BuildCmdCommand(const Environment_t& env, const std::vector<std::string>& program, const std::string& args);

/// A shell script that starts `command` (used as is) in `working_dir`. When `tty` is not empty, this terminal is used
/// for the input and for the output
WXDLLIMPEXP_SDK std::string BuildScript(const Environment_t& env,
                                        const std::string& working_dir,
                                        const std::string& command,
                                        const std::string& tty);
} // namespace ShellText
