#pragma once

#include <algorithm>
#include <vector>

/// Finds the lines that sticky scroll shows at the top of the editor. This is a pure class.
///
/// `Document` must have these methods:
///   int LineAtRow(int row)             : the document line that is shown `row` rows below the top of the editor
///   std::vector<int> GetScopes(int line): the first lines of the blocks that contain `line`, the outer block first.
///                                         Only blocks that start before `line`
class StickyScopes
{
public:
    /// Return the lines to show, the outer block first. At most `max_rows` lines
    template <typename Document>
    static std::vector<int> Find(const Document& document, int max_rows)
    {
        // The rows that we add hide lines of the document, so the first line that the user can see changes with the
        // number of rows. Add rows until the line below them has no more blocks than rows
        std::vector<int> scopes;
        int rows = 0;
        while (true) {
            scopes = document.GetScopes(document.LineAtRow(rows));
            if (static_cast<int>(scopes.size()) <= rows || rows >= max_rows) {
                break;
            }
            ++rows;
        }
        if (static_cast<int>(scopes.size()) > rows) {
            scopes.resize(rows);
        }
        return scopes;
    }
};
