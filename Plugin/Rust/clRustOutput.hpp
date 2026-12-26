#pragma once

#include "codelite_exports.h"

#include <wx/string.h>

/// Finds the errors, the warnings and the test results in the output of Cargo and rustc. A message has several lines:
///
///     error[E0308]: mismatched types
///      --> src/main.rs:4:21
///
/// so this class remembers what came before. Use a new object for each build.
class WXDLLIMPEXP_SDK clRustOutput
{
public:
    enum class Kind {
        kOther,
        kError,
        kWarning,
        kPlace,      // the place of the error or warning before it
        kOtherPlace, // another place that the message is about
    };

    struct Line {
        Kind kind = Kind::kOther;
        wxString file; // as in the output, often relative. Empty: this line has no place
        int line = 0;  // 1 based
        int column = 0;
    };

    /// `text`: the next line, without colours
    Line Add(const wxString& text);

    bool HasTests() const { return m_has_tests; }
    long GetPassedTests() const { return m_passed; }
    long GetFailedTests() const { return m_failed; }

private:
    bool m_is_place_expected = false;
    bool m_has_tests = false;
    long m_passed = 0;
    long m_failed = 0;
};
