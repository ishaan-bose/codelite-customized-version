#pragma once

#include "codelite_exports.h"

#include <string>
#include <utility>
#include <vector>

/// Light source scanning used by "run a single file" and by the inline debugger values. Nothing here needs a compiler,
/// a language server or a workspace. All line numbers are 0 based
namespace SourceScan
{
enum class Language { NONE, C, CXX, PYTHON, RUST };

/// The language of a file, by its extension
WXDLLIMPEXP_SDK Language GetLanguage(const std::string& filename);

/// Return `text` with every comment and string literal (and, for C and C++, every preprocessor line) replaced by
/// spaces. The length and the line breaks do not change
WXDLLIMPEXP_SDK std::string MaskNonCode(const std::string& text, Language lang);

/// Return the line of the program entry point: `main` for C, C++ and Rust, `if __name__ == "__main__"` for Python.
/// -1 when there is none
WXDLLIMPEXP_SDK int FindMainLine(const std::string& text, Language lang);

/// A test function of Rust
struct Test {
    int line = 0;     // of its name
    std::string name; // with the modules of this file, for example "tests::it_works"
};
/// The functions with `#[test]`, or with a similar attribute such as `#[tokio::test]`
WXDLLIMPEXP_SDK std::vector<Test> FindRustTests(const std::string& text);

/// The tests of a Python file, as pytest finds them: functions "test_..." and methods "test_..." of a class whose name
/// begins with "Test" or that is a unittest.TestCase. The name of a method is "Class::method"
WXDLLIMPEXP_SDK std::vector<Test> FindPythonTests(const std::string& text);

/// Variables, as reported by the debugger: name -> value. The first entry of a name wins (the innermost scope)
using Variables_t = std::vector<std::pair<std::string, std::string>>;
/// line -> the text to show at the end of it
using InlineValues_t = std::vector<std::pair<int, std::string>>;

/// Decide which variable values to show, and at the end of which lines, when the program is stopped at `stop_line`.
/// Only the lines of the current function are used, up to the stopped line. On the stopped line itself (which was not
/// executed yet) only variables that were used before it are shown
WXDLLIMPEXP_SDK InlineValues_t GetInlineValues(const std::string& text,
                                               Language lang,
                                               int stop_line,
                                               const Variables_t& variables);
} // namespace SourceScan
