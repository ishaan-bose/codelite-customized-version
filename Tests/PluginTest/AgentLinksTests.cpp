#include "AgentLinks.hpp"

#include <doctest.h>

using Rows = std::vector<std::u32string>;

TEST_CASE("A web address in the terminal of an agent")
{
    const Rows rows = {
        U"  See https://example.com/a_(b).  ",
        U"no address here",
    };
    CHECK(AgentLinks::FindAt(rows, 0, 10, 80) == U"https://example.com/a_(b)");
    CHECK(AgentLinks::FindAt(rows, 0, 3, 80).empty()); // "See"
    CHECK(AgentLinks::FindAt(rows, 0, 0, 80).empty());
    CHECK(AgentLinks::FindAt(rows, 1, 4, 80).empty());
    CHECK(AgentLinks::FindAt(rows, 7, 4, 80).empty());
    CHECK(AgentLinks::FindAt({U"(http://a.b/c)"}, 0, 3, 80) == U"http://a.b/c");
}

TEST_CASE("A web address that goes on in the next rows")
{
    // The login page of Claude Code, in a window with 30 columns
    const Rows rows = {
        U"  Use the URL below           ",
        U"https://claude.ai/oauth/author",
        U"ize?z-Vf3QmDW1eSBCrWP9_cxnFnhn",
        U"gin92ePXKWy3zrNE8FY           ",
        U"                              ",
        U"  Paste code here if prompted ",
    };
    const std::u32string all = U"https://claude.ai/oauth/authorize?z-Vf3QmDW1eSBCrWP9_cxnFnhngin92ePXKWy3zrNE8FY";
    for (size_t row : {1, 2, 3}) {
        CHECK(AgentLinks::FindAt(rows, row, 5, 30) == all);
    }
    CHECK(AgentLinks::FindAt(rows, 5, 5, 30).empty());

    // A row that is not full ends the address
    CHECK(AgentLinks::FindAt({U"http://a.b/c", U"next line"}, 0, 3, 80) == U"http://a.b/c");
    // In a box
    const Rows box = {U"\u2502 https://a.b/12345 \u2502", U"\u2502 678                \u2502"};
    CHECK(AgentLinks::FindAt(box, 0, 5, 21) == U"https://a.b/12345678");
}

TEST_CASE("The login page of an agent cannot come back into the lock")
{
    const std::string manual = "https://platform.claude.com/oauth/code/callback";
    const std::string fixed = "https://claude.com/cai/oauth/authorize?code=true&redirect_uri=https%3A%2F%2Fplatform."
                              "claude.com%2Foauth%2Fcode%2Fcallback&scope=a";
    const std::string automatic = "https://claude.com/cai/oauth/authorize?code=true&redirect_uri=http%3A%2F%2Flocalhost"
                                  "%3A42585%2Fcallback&scope=a";
    CHECK(AgentLinks::FixLoginAddress(automatic, manual) == fixed);
    CHECK(AgentLinks::FixLoginAddress(fixed, manual) == fixed);
    CHECK(AgentLinks::FixLoginAddress(automatic, "") == automatic);
    CHECK(AgentLinks::FixLoginAddress("https://example.com/?a=1", manual) == "https://example.com/?a=1");
}
