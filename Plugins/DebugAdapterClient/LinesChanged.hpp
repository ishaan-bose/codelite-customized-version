#pragma once

#include <algorithm>

/// `lines_added` lines were added (or removed, when it is negative) in `line`. Return the new number of
/// `old_line`. All the lines start from 0. The result is the same as for a marker of the editor
inline int GetNewLine(int old_line, int line, bool is_line_start, int lines_added)
{
    if (old_line > line || (old_line == line && is_line_start && lines_added > 0)) {
        return std::max(line, old_line + lines_added);
    }
    return old_line;
}
