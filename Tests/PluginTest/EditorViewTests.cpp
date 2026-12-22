#include "Diff/clLineDiff.hpp"
#include "EditorView/BracketScanner.hpp"
#include "EditorView/StickyScopes.hpp"

#include <algorithm>
#include <doctest.h>
#include <random>
#include <string>

using LineDiff::Hunk;
using LineDiff::SplitLines;

namespace
{
std::string Join(const std::vector<std::string>& lines)
{
    std::string text;
    for (size_t i = 0; i < lines.size(); ++i) {
        text += (i > 0 ? "\n" : "") + lines[i];
    }
    return text;
}
} // namespace

TEST_CASE("SplitLines accepts all the line endings")
{
    CHECK(SplitLines("").size() == 1);
    const auto lines = SplitLines("a\r\nb\rc\n");
    REQUIRE(lines.size() == 4);
    CHECK(lines[0] == "a");
    CHECK(lines[1] == "b");
    CHECK(lines[2] == "c");
    CHECK(lines[3].empty());
}

TEST_CASE("Diff ignores line endings and shows a new function as one block")
{
    CHECK(LineDiff::Diff(SplitLines("a\nb\n"), SplitLines("a\r\nb\r\n")).empty());

    const auto hunks = LineDiff::Diff(SplitLines("void a()\n{\n}\n\nvoid c()\n{\n}\n"),
                                      SplitLines("void a()\n{\n}\n\nvoid b()\n{\n}\n\nvoid c()\n{\n}\n"));
    REQUIRE(hunks.size() == 1);
    CHECK(hunks[0].start == 4);
    CHECK(hunks[0].count == 4);
    CHECK(hunks[0].GetKind() == Hunk::Kind::kAdded);
}

TEST_CASE("Reverting all the hunks gives the base text")
{
    std::mt19937 random{1};
    for (int i = 0; i < 5000; ++i) {
        std::vector<std::string> base(1 + random() % 9), current(1 + random() % 9);
        const int letters = 1 + random() % 4;
        for (auto* lines : {&base, &current}) {
            for (auto& line : *lines) {
                line = std::string(1, static_cast<char>('a' + random() % letters));
            }
        }
        const std::string base_text = Join(base);
        const std::string current_text = Join(current);
        const auto hunks = LineDiff::Diff(SplitLines(base_text), SplitLines(current_text));
        for (auto it = hunks.rbegin(); it != hunks.rend(); ++it) {
            const auto where = current.erase(current.begin() + it->start, current.begin() + it->start + it->count);
            const auto first = base.begin() + it->base_start;
            current.insert(where, first, first + it->base_count);
        }
        REQUIRE(current == base);
    }
}

TEST_CASE("The hunk of a line")
{
    // Line 0 was added, and the last line was deleted
    const auto hunks = LineDiff::Diff(SplitLines("b\nc\nd"), SplitLines("a\nb\nc"));
    REQUIRE(hunks.size() == 2);
    CHECK(LineDiff::FindHunkAt(hunks, 0, 3) == 0);
    CHECK(LineDiff::FindHunkAt(hunks, 1, 3) == -1);
    CHECK(LineDiff::FindHunkAt(hunks, LineDiff::GetDeletedMarkerLine(hunks[1], 3), 3) == 1);
}

TEST_CASE("Bracket levels")
{
    BracketScanner scanner;
    CHECK(scanner.Next('{') == 0);
    CHECK(scanner.Next('(') == 1);
    CHECK(scanner.Next('[') == 2);
    CHECK(scanner.Next(']') == 2);
    CHECK(scanner.Next(')') == 1);
    CHECK(scanner.Next(')') == BracketScanner::kUnexpected);
    // A missing ")" does not change the level of "}"
    CHECK(scanner.Next('(') == 1);
    CHECK(scanner.Next('}') == 0);
    CHECK(scanner.GetState().empty());
}

TEST_CASE("Sticky scroll lines")
{
    // Blocks: 0-100, 10-50, 20-30
    struct Document {
        int top = 0;
        int LineAtRow(int row) const { return top + row; }
        std::vector<int> GetScopes(int line) const
        {
            std::vector<int> scopes;
            for (const auto& [first, last] : {std::pair{0, 100}, std::pair{10, 50}, std::pair{20, 30}}) {
                if (line > first && line <= last) {
                    scopes.push_back(first);
                }
            }
            return scopes;
        }
    };
    CHECK(StickyScopes::Find(Document{0}, 5).empty());
    CHECK(StickyScopes::Find(Document{5}, 5) == std::vector<int>{0});
    CHECK(StickyScopes::Find(Document{22}, 5) == std::vector<int>{0, 10, 20});
    CHECK(StickyScopes::Find(Document{22}, 2) == std::vector<int>{0, 10});
    CHECK(StickyScopes::Find(Document{60}, 5) == std::vector<int>{0});
    CHECK(StickyScopes::Find(Document{150}, 5).empty());
}
