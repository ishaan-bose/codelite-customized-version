#include "../CodeLite/CommandMatcher.hpp"

#include <doctest.h>

using namespace CommandMatcher;

namespace
{
int Score(const wxString& query, const wxString& name, const wxString& path = {}, const wxArrayString& aliases = {})
{
    return Match(query, name, path, aliases).value_or(-1);
}
} // namespace

TEST_CASE("CommandMatcher: edit distance")
{
    CHECK(EditDistance("theme", "theme", 2) == 0);
    CHECK(EditDistance("tehme", "theme", 2) == 1); // two letters swapped
    CHECK(EditDistance("thme", "theme", 2) == 1);
    CHECK(EditDistance("themme", "theme", 2) == 1);
    CHECK(EditDistance("terminal", "theme", 2) == 3); // stops above the limit
}

TEST_CASE("CommandMatcher: typing errors are forgiven")
{
    CHECK(Score("tehme", "Theme and Fonts...") > 0);
    CHECK(Score("formt", "Format Document") > 0);
    CHECK(Score("xyzzy", "Format Document") == -1);
}

TEST_CASE("CommandMatcher: the order of the words and the case do not matter")
{
    CHECK(Score("DOCUMENT format", "Format Document") > 0);
    CHECK(Score("zoom appearance", "Zoom In", "View > Appearance") > 0);
    CHECK(Score("format workspace", "Format Document", "Code") == -1);
}

TEST_CASE("CommandMatcher: the best match has the highest score")
{
    // The name is better than the path, and correct text is better than a typing error
    CHECK(Score("build", "Build Project", "Build") > Score("build", "Configuration Manager...", "Build"));
    CHECK(Score("find", "Find...", "Edit") > Score("find", "Fold", "View"));
}

TEST_CASE("CommandMatcher: old names")
{
    wxArrayString old_names;
    old_names.Add("Goto Anything");
    CHECK(Score("goto anything", "Command Palette...", "View", old_names) > 0);
    CHECK(Score("goto anything", "Command Palette...", "View") == -1);
}
