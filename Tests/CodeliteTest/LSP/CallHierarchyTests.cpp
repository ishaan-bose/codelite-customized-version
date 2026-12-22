#include "LSP/CallHierarchyItem.hpp"

#include <doctest.h>

TEST_CASE("LSP::CallHierarchyItem keeps all the data of the server")
{
    // The server needs "data" (and everything else that we do not know) to find the calls of the function
    const nlohmann::json json = {
        {"name", "caf\u00e9"},
        {"kind", 6},
        {"detail", "Shop"},
        {"uri", "file:///tmp/shop.cpp"},
        {"range", {{"start", {{"line", 10}, {"character", 0}}}, {"end", {{"line", 20}, {"character", 1}}}}},
        {"selectionRange", {{"start", {{"line", 10}, {"character", 5}}}, {"end", {{"line", 10}, {"character", 9}}}}},
        {"data", "C5DB0A6B8A0B2F0C"}};

    LSP::CallHierarchyItem item;
    item.FromJSON(json);

    CHECK(item.GetName() == wxString::FromUTF8("caf\u00e9"));
    CHECK(item.GetDetail() == "Shop");
    CHECK(item.GetKind() == LSP::kSK_Method);
    CHECK(item.GetLocation().GetPath() == "/tmp/shop.cpp");
    CHECK(item.GetLocation().GetRange() == LSP::Range{{10, 5}, {10, 9}});
    CHECK(item.ToJSON() == json);
}
