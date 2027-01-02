#pragma once

#include "codelite_exports.h"

#include <string>
#include <vector>

/// Makes the messages of compilers, linkers and language servers easier to read. Nothing here guesses: a text that is
/// not known stays as it is
namespace ErrorText
{
struct Place {
    std::string file;
    int line = 0;   // the first line is 1. 0: not known
    int column = 0; // the first column is 1. 0: not known
    std::string text;
    bool operator==(const Place&) const = default;
};

/// "const std::__cxx11::basic_string<char>" -> "const std::string". Also removes an "(aka ...)" that says nothing new
/// and the default parts of the containers
WXDLLIMPEXP_SDK std::string ShortTypeNames(const std::string& message);

/// The message as CodeLite shows it: short type names, and without "(fix available)" and "In template: "
WXDLLIMPEXP_SDK std::string CleanMessage(const std::string& message);

/// "line 5, col 10". `line` and `column` count from 1, 0 means that it is not known
WXDLLIMPEXP_SDK std::string LineAndColumn(int line, int column);

/// A sentence that says what to try, for a common mistake. Empty when there is none. `code` is the name that clangd
/// gives the kind of error, it can be empty. `source_line` is the line of the error, it can be empty
WXDLLIMPEXP_SDK std::string
PlainHint(const std::string& code, const std::string& message, const std::string& source_line);

/// Is this a file of the compiler or of an installed library, and not of the user?
WXDLLIMPEXP_SDK bool IsSystemFile(const std::string& file);

/// What the lines around one error of a build say
struct BuildExplanation {
    Place place;              // the line of the user. line 0: keep the place of the compiler
    std::string message;      // empty: keep the message
    std::string hint;         // can be empty
    std::vector<Place> steps; // the other places of the user's code and of the libraries
    std::string full;         // the lines of the compiler about this error
    std::string symbol;       // linker errors: the name that is missing or double
    std::string class_name;   // linker errors: where to look for the declaration or the template
    std::string library;      // a header of Add Library for a missing symbol
};

/// Explain the error (or warning) in `lines[index]`. The lines have no colour codes
WXDLLIMPEXP_SDK BuildExplanation ExplainBuildError(const std::vector<std::string>& lines, size_t index);

/// A linker error in `lines[index]`. The message is empty when the line is not one
WXDLLIMPEXP_SDK BuildExplanation ExplainLinkerError(const std::vector<std::string>& lines, size_t index);
} // namespace ErrorText
