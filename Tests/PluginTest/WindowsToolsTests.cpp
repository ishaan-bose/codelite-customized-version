#include "clWindowsTools.hpp"

#include <doctest.h>

TEST_CASE("The folder of the Windows tools has a simple path")
{
    CHECK(clWindowsTools::GetToolsFolderFor("C:\\Users\\bo\\AppData\\Local") ==
          "C:\\Users\\bo\\AppData\\Local\\CodeLite\\tools");
    CHECK(clWindowsTools::GetToolsFolderFor("C:\\Users\\Bo Li\\AppData\\Local") == "C:\\CodeLiteTools");
    CHECK(clWindowsTools::GetToolsFolderFor(wxString::FromUTF8("C:\\Users\\Jos\xc3\xa9\\AppData\\Local")) ==
          "C:\\CodeLiteTools");
    CHECK(clWindowsTools::GetToolsFolderFor("") == "C:\\CodeLiteTools");
}
