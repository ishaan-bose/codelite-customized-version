#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"

#include <string>
#include <vector>

/// Finds the errors of a program in the text that it printed: an uncaught Python exception, a failed `assert()` of C
/// and C++, a panic of Rust and the messages of the undefined behaviour sanitizer
namespace RunErrors
{
struct Error {
    std::string file;
    int line = 0;   // the first line is 1
    int column = 0; // the first column is 1. 0 means that it is not known
    std::string message;
    bool operator==(const Error&) const = default;
};

WXDLLIMPEXP_SDK std::vector<Error> Parse(const std::string& text);
} // namespace RunErrors

/// The output of the program that the user runs changed. GetString() is the end of it. Sent to EventNotifier
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_RUN_OUTPUT_CHANGED, clCommandEvent);
