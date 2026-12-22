#pragma once

#include "codelite_exports.h"

#include <string>
#include <string_view>
#include <vector>

/// A line based diff between 2 versions of a text: the base (for example, the version of a file in git) and the current
/// one. This is a pure class: it does not use wxWidgets, so it can be tested without a GUI.
namespace LineDiff
{
/// A group of lines that changed. Line numbers are 0 based
struct WXDLLIMPEXP_SDK Hunk {
    enum class Kind {
        kAdded,
        kModified,
        kDeleted,
    };

    /// The first line in the base text, and the number of lines
    int base_start = 0;
    int base_count = 0;
    /// The first line in the current text, and the number of lines. For deleted lines (count is 0), this is the line
    /// that comes after the deleted lines. It can be equal to the number of lines in the current text
    int start = 0;
    int count = 0;

    Kind GetKind() const
    {
        if (base_count == 0) {
            return Kind::kAdded;
        }
        return count == 0 ? Kind::kDeleted : Kind::kModified;
    }
    bool operator==(const Hunk&) const = default;
};

/// Split `text` into lines, without the line endings (LF, CRLF or CR). As in the editor, a text that ends with a line
/// ending has one more empty line. The result points into `text`
WXDLLIMPEXP_SDK std::vector<std::string_view> SplitLines(std::string_view text);

/// Compare 2 texts and return the changes, sorted by line. Line endings are ignored.
WXDLLIMPEXP_SDK std::vector<Hunk> Diff(const std::vector<std::string_view>& base,
                                       const std::vector<std::string_view>& current);

/// Return the index in `hunks` of the hunk that is shown at `line`, or -1. `line_count` is the number of lines in the
/// current text
WXDLLIMPEXP_SDK int FindHunkAt(const std::vector<Hunk>& hunks, int line, int line_count);

/// The line in which the marker of deleted lines is shown
WXDLLIMPEXP_SDK int GetDeletedMarkerLine(const Hunk& hunk, int line_count);
} // namespace LineDiff
