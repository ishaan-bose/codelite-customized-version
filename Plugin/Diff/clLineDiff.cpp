#include "clLineDiff.hpp"

#include <algorithm>
#include <unordered_map>

namespace LineDiff
{
namespace
{
/// When there are more differences than this, we stop looking for the shortest diff and report one big change. It keeps
/// the time and the memory low when a file is rewritten
constexpr int kMaxEditDistance = 1500;

using Ids = std::vector<int>;

/// Mark the lines that are not part of the longest common sequence (Myers' algorithm)
void MarkChangedLines(const Ids& a,
                      int a_begin,
                      int a_end,
                      const Ids& b,
                      int b_begin,
                      int b_end,
                      std::vector<bool>& a_changed,
                      std::vector<bool>& b_changed)
{
    const int n = a_end - a_begin;
    const int m = b_end - b_begin;

    auto mark_all = [&]() {
        std::fill(a_changed.begin() + a_begin, a_changed.begin() + a_end, true);
        std::fill(b_changed.begin() + b_begin, b_changed.begin() + b_end, true);
    };

    if (n == 0 || m == 0) {
        mark_all();
        return;
    }

    const int max_d = std::min(n + m, kMaxEditDistance);
    const int offset = max_d + 1;
    std::vector<int> v(2 * max_d + 3, 0);
    // trace[d] holds the values of v for the diagonals -d..d, before step d
    std::vector<std::vector<int>> trace;

    int found_d = -1;
    for (int d = 0; d <= max_d && found_d < 0; ++d) {
        trace.emplace_back(v.begin() + (offset - d - 1), v.begin() + (offset + d + 2));
        for (int k = -d; k <= d; k += 2) {
            int x = 0;
            if (k == -d || (k != d && v[offset + k - 1] < v[offset + k + 1])) {
                x = v[offset + k + 1];
            } else {
                x = v[offset + k - 1] + 1;
            }
            int y = x - k;
            while (x < n && y < m && a[a_begin + x] == b[b_begin + y]) {
                ++x;
                ++y;
            }
            v[offset + k] = x;
            if (x >= n && y >= m) {
                found_d = d;
                break;
            }
        }
    }

    if (found_d < 0) {
        // too many differences
        mark_all();
        return;
    }

    // Walk back
    int x = n;
    int y = m;
    for (int d = found_d; d > 0; --d) {
        const auto& prev = trace[d]; // prev[i] is the diagonal: i - d - 1
        auto at = [&prev, d](int diagonal) { return prev[diagonal + d + 1]; };
        const int k = x - y;
        const bool down = (k == -d || (k != d && at(k - 1) < at(k + 1)));
        const int prev_k = down ? k + 1 : k - 1;
        const int prev_x = at(prev_k);
        const int prev_y = prev_x - prev_k;
        if (down) {
            b_changed[b_begin + prev_y] = true;
        } else {
            a_changed[a_begin + prev_x] = true;
        }
        x = prev_x;
        y = prev_y;
    }
}

/// A block of changed lines can often be moved down with the same result. Move it as far as possible, so a new function
/// is shown from its first line to its closing brace, and not from the closing brace of the function above it.
/// `changed` belongs to `ids`. `other_changed` belongs to the other side
void SlideDown(const Ids& ids, std::vector<bool>& changed, const std::vector<bool>& other_changed)
{
    const int size = static_cast<int>(ids.size());
    const int other_size = static_cast<int>(other_changed.size());
    int other = 0;
    int i = 0;
    while (i < size) {
        if (!changed[i]) {
            // skip the changes of the other side, and then the common line
            while (other < other_size && other_changed[other]) {
                ++other;
            }
            ++other;
            ++i;
            continue;
        }

        int begin = i;
        int end = i;
        while (end < size && changed[end]) {
            ++end;
        }

        // Move only a pure addition (or a pure removal): the other side has no changes here
        while (end < size && !changed[end] && ids[begin] == ids[end] && other < other_size && !other_changed[other]) {
            changed[begin] = false;
            changed[end] = true;
            ++begin;
            ++end;
            ++other;
            // The block can touch the next one
            while (end < size && changed[end]) {
                ++end;
            }
        }
        i = end;
    }
}
} // namespace

std::vector<std::string_view> SplitLines(std::string_view text)
{
    std::vector<std::string_view> lines;
    size_t start = 0;
    for (size_t i = 0; i < text.length(); ++i) {
        if (text[i] != '\n' && text[i] != '\r') {
            continue;
        }
        lines.push_back(text.substr(start, i - start));
        if (text[i] == '\r' && i + 1 < text.length() && text[i + 1] == '\n') {
            ++i;
        }
        start = i + 1;
    }
    lines.push_back(text.substr(start));
    return lines;
}

std::vector<Hunk> Diff(const std::vector<std::string_view>& base, const std::vector<std::string_view>& current)
{
    // Compare numbers and not strings
    std::unordered_map<std::string_view, int> table;
    table.reserve(base.size() + current.size());
    auto to_ids = [&table](const std::vector<std::string_view>& lines) {
        Ids ids;
        ids.reserve(lines.size());
        for (const auto& line : lines) {
            ids.push_back(table.try_emplace(line, static_cast<int>(table.size())).first->second);
        }
        return ids;
    };
    const Ids a = to_ids(base);
    const Ids b = to_ids(current);

    // Most of the time only a small part of the file is different
    int begin = 0;
    int a_end = static_cast<int>(a.size());
    int b_end = static_cast<int>(b.size());
    while (begin < a_end && begin < b_end && a[begin] == b[begin]) {
        ++begin;
    }
    while (a_end > begin && b_end > begin && a[a_end - 1] == b[b_end - 1]) {
        --a_end;
        --b_end;
    }

    std::vector<bool> a_changed(a.size(), false);
    std::vector<bool> b_changed(b.size(), false);
    MarkChangedLines(a, begin, a_end, b, begin, b_end, a_changed, b_changed);
    SlideDown(b, b_changed, a_changed);
    SlideDown(a, a_changed, b_changed);

    std::vector<Hunk> hunks;
    size_t i = 0;
    size_t j = 0;
    while (i < a.size() || j < b.size()) {
        const size_t i_start = i;
        const size_t j_start = j;
        while (i < a.size() && a_changed[i]) {
            ++i;
        }
        while (j < b.size() && b_changed[j]) {
            ++j;
        }
        if (i == i_start && j == j_start) {
            ++i;
            ++j;
            continue;
        }
        hunks.push_back({.base_start = static_cast<int>(i_start),
                         .base_count = static_cast<int>(i - i_start),
                         .start = static_cast<int>(j_start),
                         .count = static_cast<int>(j - j_start)});
    }
    return hunks;
}

int GetDeletedMarkerLine(const Hunk& hunk, int line_count) { return std::max(0, std::min(hunk.start, line_count - 1)); }

int FindHunkAt(const std::vector<Hunk>& hunks, int line, int line_count)
{
    int deleted = -1;
    for (size_t i = 0; i < hunks.size(); ++i) {
        const auto& hunk = hunks[i];
        if (hunk.count > 0 && line >= hunk.start && line < hunk.start + hunk.count) {
            return static_cast<int>(i);
        }
        if (hunk.count == 0 && line == GetDeletedMarkerLine(hunk, line_count)) {
            deleted = static_cast<int>(i);
        }
    }
    return deleted;
}
} // namespace LineDiff
