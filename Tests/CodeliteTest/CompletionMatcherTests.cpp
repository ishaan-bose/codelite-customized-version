#include "../CodeLite/CompletionMatcher.hpp"

#include <doctest.h>

using namespace CompletionMatcher;

namespace
{
/// The kind of match (without the small bonus for the same case), or -1
int Kind(std::string_view filter, std::string_view text)
{
    const auto score = Match(filter, text);
    return score ? *score / 100 * 100 : -1;
}
} // namespace

TEST_CASE("CompletionMatcher: the kinds of match")
{
    CHECK(Match("", "anything") == 0);
    CHECK(Kind("size", "size") == kExact);
    CHECK(Kind("push", "push_back") == kPrefix);
    CHECK(Kind("getn", "GetName") == kPrefix);
    CHECK(Kind("map", "unordered_map") == kWordStart);
    CHECK(Kind("name", "GetName") == kWordStart);
    CHECK(Kind("node", "GetXMLNode") == kWordStart);
    CHECK(Kind("pb", "push_back") == kInitials);
    CHECK(Kind("pushb", "push_back") == kInitials);
    CHECK(Kind("um", "unordered_map") == kInitials);
    CHECK(Kind("gcp", "GetCurrentPos") == kInitials);
    CHECK(Kind("getpos", "GetCurrentPos") == kInitials);
    CHECK(Kind("gxn", "GetXMLNode") == kInitials);
    CHECK(Kind("aab", "aa_aab") == kWordStart);
    CHECK(Kind("rdered", "unordered_map") == kSubstring);
    CHECK(Kind("vctr", "vector") == kScattered);
}

TEST_CASE("CompletionMatcher: no match")
{
    CHECK_FALSE(Match("bp", "push_back").has_value());
    CHECK_FALSE(Match("pushx", "push_back").has_value());
    CHECK_FALSE(Match("longer", "long").has_value());
    // Scattered letters must begin at the start of a word
    CHECK_FALSE(Match("eto", "vector").has_value());
    CHECK_FALSE(Match("a", "").has_value());
}

TEST_CASE("CompletionMatcher: the case of the letters")
{
    // Lower case letters match any case
    CHECK(Match("foo", "Foo") == Match("foo", "foo"));
    // Upper case letters prefer the same case
    CHECK(*Match("Foo", "Foobar") > *Match("Foo", "foobar"));
    CHECK(*Match("Foo", "foo") > *Match("Foo", "Foobar"));
}

TEST_CASE("CompletionMatcher: names with multi-byte characters")
{
    CHECK(Kind("\xc3\xa9t", "\xc3\xa9tat") == kPrefix);
    CHECK(Kind("tat", "\xc3\xa9tat") == kSubstring);
}

TEST_CASE("CompletionMatcher: rank")
{
    CHECK(GetRank(3, 0, false) == 3);
    CHECK(GetRank(3, 0, true) < GetRank(0, 0, false));
    CHECK(GetRank(5, 2, false) < GetRank(0, 0, false));
    // The usage count has a limit, a popular name does not always win
    CHECK(GetRank(100, 1000, true) > GetRank(0, 0, false));
}
