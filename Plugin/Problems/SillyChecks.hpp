#pragma once

#include "codelite_exports.h"

#include <string>
#include <vector>

/// CodeLite's own checks for silly mistakes of C++ that compilers say nothing about. They read the words of the file,
/// not its meaning, so each one reports only a shape that is almost always wrong
namespace SillyChecks
{
struct Finding {
    int line = 0;   // the first line is 0
    int column = 0; // in UTF-16 units, as the language servers count
    int length = 0;
    std::string code;
    std::string message;
};

WXDLLIMPEXP_SDK std::vector<Finding> Check(const std::string& text, bool is_header);
} // namespace SillyChecks
