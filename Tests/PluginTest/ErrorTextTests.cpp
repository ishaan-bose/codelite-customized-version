#include "LSP/ClangdChecks.hpp"
#include "Problems/ErrorText.hpp"
#include "Problems/LiveChecks.hpp"
#include "Problems/RunErrors.hpp"
#include "Problems/SillyChecks.hpp"

#include <doctest.h>

namespace
{
std::vector<std::string> Codes(const std::string& text, bool is_header = false)
{
    std::vector<std::string> codes;
    for (const auto& finding : SillyChecks::Check(text, is_header)) {
        codes.push_back(finding.code);
    }
    return codes;
}
using List = std::vector<std::string>;
} // namespace

TEST_CASE("ErrorText: short type names")
{
    CHECK(ErrorText::ShortTypeNames("'const std::string' (aka 'const basic_string<char>')") == "'const std::string'");
    CHECK(ErrorText::ShortTypeNames("std::__cxx11::basic_string<char>") == "std::string");
    CHECK(ErrorText::ShortTypeNames("std::vector<int, std::allocator<int> >") == "std::vector<int>");
    CHECK(ErrorText::ShortTypeNames("std::vector<std::__cxx11::basic_string<char, std::char_traits<char>, "
                                    "std::allocator<char> > >") == "std::vector<std::string>");
    CHECK(ErrorText::ShortTypeNames("'size_t' (aka 'unsigned long')") == "'size_t' (aka 'unsigned long')");
    CHECK(ErrorText::CleanMessage("In template: no match (fix available)") == "No match");
    CHECK(ErrorText::LineAndColumn(5, 10) == "line 5, col 10");
    CHECK(ErrorText::LineAndColumn(0, 0).empty());
}

TEST_CASE("ErrorText: an error inside a library is shown on the line of the user")
{
    const std::vector<std::string> gcc = {
        "/usr/include/c++/13/bits/stl_function.h: In instantiation of 'bool std::less<_Tp>::operator()(const _Tp&, "
        "const _Tp&) const [with _Tp = Point]':",
        "/usr/include/c++/13/bits/stl_map.h:511:32:   required from 'std::map<_Key, _Tp>::operator[](key_type&&)'",
        "/home/me/b.cpp:5:16:   required from here",
        "/usr/include/c++/13/bits/stl_function.h:408:20: error: no match for 'operator<' (operand types are 'const "
        "Point' and 'const Point')",
    };
    const auto result = ErrorText::ExplainBuildError(gcc, 3);
    CHECK(result.place.file == "/home/me/b.cpp");
    CHECK(result.place.line == 5);
    CHECK(result.place.column == 16);
    CHECK(result.message == "Point cannot be a key of a map or a set: it has no operator <.");

    // An error in the user's own file stays where it is
    CHECK(ErrorText::ExplainBuildError({"/home/me/b.cpp:5:16: error: x"}, 0).place.line == 0);
}

TEST_CASE("ErrorText: linker errors")
{
    auto result = ErrorText::ExplainLinkerError(
        {"/usr/bin/ld: /tmp/b.o:/home/me/b.cpp:3: multiple definition of `counter'; /tmp/a.o:/home/me/a.cpp:3: first "
         "defined here"},
        0);
    CHECK(result.symbol == "counter");
    CHECK(result.place.file == "/home/me/b.cpp");
    CHECK(result.place.line == 3);
    CHECK(result.message.find("inline") != std::string::npos);

    result = ErrorText::ExplainLinkerError({"/home/me/main.cpp:7: undefined reference to `int twice<int>(int)'"}, 0);
    CHECK(result.place.line == 7);
    CHECK(result.class_name == "twice");

    result = ErrorText::ExplainLinkerError(
        {"/usr/bin/ld: x.o:(.data.rel.ro+0x0): undefined reference to `vtable for Enemy'"}, 0);
    CHECK(result.class_name == "Enemy");

    result = ErrorText::ExplainLinkerError(
        {"ld.lld: error: undefined symbol: Player::jump()", ">>> referenced by /home/me/a.cpp:9"}, 0);
    CHECK(result.place.line == 9);
    CHECK(result.class_name == "Player");

    result = ErrorText::ExplainLinkerError({"main.cpp:(.text+0x5): undefined reference to `sqlite3_open'"}, 0);
    CHECK(result.library == "sqlite3.h");
    CHECK(ErrorText::ExplainLinkerError({"main.cpp:5: error: no"}, 0).message.empty());
}

TEST_CASE("SillyChecks: the mistakes")
{
    CHECK(Codes("if (c == 'y' || 'Y') {}") == List{"codelite-always-true"});
    CHECK(Codes("for (i = 0; i <= v.size() - 1; i++) {}") == List{"codelite-size-minus-one"});
    CHECK(Codes("for (auto x : v) x *= 2;") == List{"codelite-change-of-copy"});
    CHECK(Codes("std::map<std::string, int> m; void f() { if (m[\"bob\"] > 0) {} }") == List{"codelite-map-adds"});
    CHECK(Codes("int n; std::cin >> n; std::getline(std::cin, s);") == List{"codelite-getline"});
    CHECK(Codes("using namespace std;\nint total = 0;\n", true) ==
          List{"codelite-using-in-header", "codelite-variable-in-header"});

    const auto findings = SillyChecks::Check("int a;\n  if (c == 'y' || 'Y') {}", false);
    REQUIRE(findings.size() == 1);
    CHECK(findings[0].line == 1);
    CHECK(findings[0].column == 18);
}

TEST_CASE("SillyChecks: correct code is left alone")
{
    CHECK(Codes("if (c == 'y' || c == 'Y') {}") == List{});
    CHECK(Codes("if (x == 1 || 0) {}") == List{});
    CHECK(Codes("for (i = 0; i < v.size(); i++) {}") == List{});
    CHECK(Codes("for (auto& x : v) x *= 2;") == List{});
    CHECK(Codes("for (auto x : v) { x *= 2; print(x); }") == List{});
    CHECK(Codes("for (auto p : points) p->x = 1;") == List{});
    CHECK(Codes("std::map<int, int> m; void f() { if (m.count(1) && m[1] > 0) {} m[2] = 3; }") == List{});
    CHECK(Codes("std::vector<int> v; void f() { if (v[0] > 0) {} }") == List{});
    CHECK(Codes("std::cin >> n; std::cin.ignore(); std::getline(std::cin, s);") == List{});
    CHECK(Codes("std::getline(std::cin >> std::ws, s);") == List{});
    CHECK(Codes("// if (c == 'y' || 'Y')\n\"x <= v.size() - 1\"") == List{});
    CHECK(Codes("inline int a = 1;\nconstexpr int b = 2;\nint f();\nstruct S { int c = 0; };\n"
                "namespace n { void g() { int d = 0; } }\n",
                true) == List{});
}

TEST_CASE("LiveChecks: the first cause")
{
    const auto make = [](int line, int severity, const char* code, const char* message) {
        LSP::Diagnostic diagnostic;
        diagnostic.FromJSON(nlohmann::json{
            {"range", {{"start", {{"line", line}, {"character", 0}}}, {"end", {{"line", line}, {"character", 1}}}}},
            {"message", message},
            {"code", code},
            {"severity", severity}});
        return diagnostic;
    };
    std::vector<LSP::Diagnostic> diagnostics = {
        make(0, 2, "-Wvexing-parse", "Empty parentheses interpreted as a function declaration"),
        make(1, 1, "member_reference_needs_call", "Base of member reference is a function"),
        make(2, 1, "undeclared_var_use", "Use of undeclared identifier 'x'")};
    LiveChecks::MarkFirstCauses({"Timer t();", "t.start();", "x = 1;"}, diagnostics);
    CHECK(diagnostics[0].IsStartHere());
    CHECK(diagnostics[1].GetNote().Contains("line 1"));
    CHECK(diagnostics[2].GetNote().empty());
}

TEST_CASE("RunErrors: crashes")
{
    auto errors = RunErrors::Parse("$ ./a\n"
                                   "==12==ERROR: AddressSanitizer: heap-use-after-free on address 0x1 at pc 0x2\n"
                                   "READ of size 4 at 0x1 thread T0\n"
                                   "    #0 0x55 in main /home/me/a.cpp:7:12\n"
                                   "freed by thread T0 here:\n"
                                   "    #0 0x56 in std::vector<int>::_M_realloc_insert "
                                   "/usr/include/c++/13/bits/vector.tcc:500\n");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].line == 7);
    CHECK(errors[0].column == 12);
    CHECK(errors[0].message.find("container changed") != std::string::npos);

    errors = RunErrors::Parse("terminate called without an active exception\nAborted (core dumped)\n");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message == "A std::thread ended without join() or detach()");
    CHECK(errors[0].line == 0);

    errors = RunErrors::Parse("terminate called after throwing an instance of 'std::out_of_range'\n"
                              "  what():  vector::_M_range_check\n");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message == "Nothing caught the exception std::out_of_range: vector::_M_range_check");
    CHECK(RunErrors::Parse("all is well\n").empty());
}

TEST_CASE("ClangdChecks: common mistakes")
{
    ClangdChecks::Options options;
    const wxString config = ClangdChecks::BuildConfig(options, "");
    CHECK(config.Contains("-Wshadow, -Wno-error=shadow"));
    CHECK(config.Contains("readability-suspicious-call-argument"));
}
