#include "RunDebug/Logpoint.hpp"
#include "RunDebug/ShellText.hpp"
#include "RunDebug/SourceScan.hpp"

#include <doctest.h>
#include <string>

using SourceScan::Language;

namespace
{
/// Join the inline values: "<line>:<text>|<line>:<text>"
std::string InlineValues(const std::string& text, Language lang, int line, const SourceScan::Variables_t& variables)
{
    std::string res;
    for (const auto& [where, what] : SourceScan::GetInlineValues(text, lang, line, variables)) {
        res += (res.empty() ? "" : "|") + std::to_string(where) + ":" + what;
    }
    return res;
}
} // namespace

TEST_CASE("GetLanguage")
{
    CHECK(SourceScan::GetLanguage("/tmp/a.b/main.cpp") == Language::CXX);
    CHECK(SourceScan::GetLanguage("main.C") == Language::CXX);
    CHECK(SourceScan::GetLanguage("main.c") == Language::C);
    CHECK(SourceScan::GetLanguage("run.PY") == Language::PYTHON);
    CHECK(SourceScan::GetLanguage("main.hpp") == Language::NONE);
    CHECK(SourceScan::GetLanguage("/tmp/a.c/Makefile") == Language::NONE);
}

TEST_CASE("MaskNonCode")
{
    const std::string code =
        "#define A \\\n  {\nint a = 1'000; // {\nauto s = R\"x({)\")x\"; char c = '{'; /* {\n{ */ b";
    const std::string masked = SourceScan::MaskNonCode(code, Language::CXX);
    CHECK(masked.length() == code.length());
    CHECK(masked.find('{') == std::string::npos);
    CHECK(masked.find("1'000") != std::string::npos);
    CHECK(masked.back() == 'b');

    const std::string py = SourceScan::MaskNonCode("a = '''x\ny''' # z\nb", Language::PYTHON);
    CHECK(py.find_first_of("xyz") == std::string::npos);
    CHECK(py.back() == 'b');
}

TEST_CASE("FindMainLine")
{
    CHECK(SourceScan::FindMainLine(
              "// int main() {}\nint main();\nint\nmain(int argc, char** argv)\n{\n}", Language::CXX) == 3);
    CHECK(SourceScan::FindMainLine("auto main() -> int { return 0; }", Language::CXX) == 0);
    CHECK(SourceScan::FindMainLine("void domain() {}\nint Foo::main() {}\nint x = main_loop();", Language::CXX) == -1);
    CHECK(SourceScan::FindMainLine("void f() { main(); if(a) {} }", Language::C) == -1);
    CHECK(SourceScan::FindMainLine(
              "import a\n# if __name__ == '__main__':\nif __name__ == \"__main__\":\n  a()", Language::PYTHON) == 2);
    CHECK(SourceScan::FindMainLine("print('main')", Language::PYTHON) == -1);
}

TEST_CASE("Inline values: C++")
{
    const std::string code = "int other(int x) { return x; }\n"  // 0
                             "namespace a {\n"                   // 1
                             "int sum(int n)\n"                  // 2
                             "{\n"                               // 3
                             "    int total = 0; // n\n"         // 4
                             "    for (int i = 0; i < n; ++i)\n" // 5
                             "    {\n"                           // 6
                             "        obj.n = p->total;\n"       // 7
                             "        int next = total + i;\n"   // 8
                             "        total = next;\n"           // 9
                             "    }\n}\n}\n";
    const SourceScan::Variables_t variables = {{"n", "3"}, {"total", "1"}, {"i", "2"}, {"next", "77"}, {"x", "9"}};
    // `next` is not initialised yet on the stopped line
    CHECK(InlineValues(code, Language::CXX, 8, variables) == "2:n = 3|4:total = 1|5:i = 2, n = 3|8:total = 1, i = 2");
    CHECK(InlineValues(code, Language::CXX, 1, variables) == "");
    CHECK(InlineValues(code, Language::CXX, 500, variables) == "");
}

TEST_CASE("Inline values: constructor with a braced member list")
{
    const std::string code = "Foo::Foo(int a)\n    : m_a{a}\n    , m_b{1}\n{\n    int b = a;\n    use(b);\n}\n";
    CHECK(InlineValues(code, Language::CXX, 5, {{"a", "1"}, {"b", "2"}}) == "0:a = 1|1:a = 1|4:b = 2, a = 1|5:b = 2");
}

TEST_CASE("Inline values: the innermost variable wins, long values are cut")
{
    const std::string code = "void f() {\n  int a;\n  g(a);\n}\n";
    CHECK(InlineValues(code, Language::C, 2, {{"a", "1"}, {"a", "2"}}) == "1:a = 1|2:a = 1");
    CHECK(InlineValues(code, Language::C, 2, {{"a", "x\n   y"}}) == "1:a = x y|2:a = x y");
    const std::string cut = "a = " + std::string(60, 'z') + "...";
    CHECK(InlineValues(code, Language::C, 2, {{"a", std::string(100, 'z')}}) == "1:" + cut + "|2:" + cut);
}

TEST_CASE("Inline values: Python")
{
    const std::string code = "n = 5\n"                  // 0
                             "def f(n):\n"              // 1
                             "    total = 0\n"          // 2
                             "\n"                       // 3
                             "    def g(total):\n"      // 4
                             "        return total\n"   // 5
                             "    for i in range(n):\n" // 6
                             "        total += i\n"     // 7
                             "    return total\n"       // 8
                             "k = f(n)\n"               // 9
                             "print(k)\n";              // 10
    CHECK(InlineValues(code, Language::PYTHON, 7, {{"n", "3"}, {"total", "1"}, {"i", "2"}}) ==
          "1:n = 3|2:total = 1|6:i = 2, n = 3|7:total = 1, i = 2");
    CHECK(InlineValues(code, Language::PYTHON, 10, {{"n", "5"}, {"k", "10"}}) == "0:n = 5|9:k = 10, n = 5|10:k = 10");
}

TEST_CASE("Logpoint messages")
{
    CHECK(Logpoint::IsValid("hello"));
    CHECK(Logpoint::IsValid("a {b} {{c}}"));
    CHECK_FALSE(Logpoint::IsValid(""));
    CHECK_FALSE(Logpoint::IsValid("a {b"));
    CHECK_FALSE(Logpoint::IsValid("a }"));
    CHECK_FALSE(Logpoint::IsValid("a { }"));

    CHECK(Logpoint::ToGdbArguments("50% \"q\" i={i}") == R"_("50%% \"q\" i=%s\n" "$cl_str(i)")_");
    CHECK(Logpoint::ToGdbArguments("{m[\"}\"]} {{x}}") == R"_("%s {x}\n" "$cl_str(m[\"}\"])")_");
    CHECK(Logpoint::UnquoteMI("^done,value=\"\\\"a\\\\n\\\"\\n\\303\\251\"") == "\"a\\n\"\n\xC3\xA9");
    CHECK(Logpoint::UnquoteMI(Logpoint::QuoteMI("a \"b\" \\ c\n")) == "a \"b\" \\ c\n");
    // one command, on one line
    CHECK(Logpoint::GetGdbHelperCommand().find('\n') == std::string::npos);
}

TEST_CASE("Python breakpoint conditions")
{
    CHECK(Logpoint::ToPythonCondition("a > 1", 0, "", "k") == "(a > 1)");
    CHECK(Logpoint::ToPythonCondition("", 1, "it's {i}", "k") == "print('it\\'s ', (i), sep='', flush=True)");
    CHECK(
        Logpoint::ToPythonCondition("a", 3, "", "f.py:5") ==
        "(a) and (lambda c, k: (c.update([k]), c[k] >= 3)[1])(__import__('sys').__dict__.setdefault('_codelite_hits', "
        "__import__('collections').Counter()), 'f.py:5')");
}

TEST_CASE("Shell commands")
{
    CHECK(ShellText::Quote("a b'c") == "'a b'\\''c'");

    const auto env = ShellText::ParseEnvironment("# comment\n\n  A=1 2\r\nB=x=y\n3C=no\nD-E=no\nnothing\nF=");
    REQUIRE(env.size() == 3);
    CHECK(env[0].first == "A");
    CHECK(env[0].second == "1 2");
    CHECK(env[1].second == "x=y");
    CHECK(env[2].second == "");

    CHECK(ShellText::BuildRunCommand({}, {"/tmp/a b"}, "") == "'/tmp/a b'");
    CHECK(ShellText::BuildRunCommand({{"A", "1"}}, {"python3", "f.py"}, "x > y") == "env A='1' 'python3' 'f.py' x > y");
    CHECK(ShellText::BuildScript({{"A", "1"}}, "/w d", "python3 x", "/dev/pts/1") ==
          "#!/bin/sh\ncd '/w d' || exit 1\nexport A='1'\nexec python3 x <'/dev/pts/1' >'/dev/pts/1' 2>&1\n");
    // the shell stops at a name that it does not accept
    CHECK(ShellText::BuildScript({{"", ""}, {"BASH_FUNC_x%%", "() { :; }"}, {"1A", "1"}, {"_B2", "2"}}, "", "p", "") ==
          "#!/bin/sh\nexport _B2='2'\nexec p\n");
}

TEST_CASE("Commands for cmd.exe")
{
    CHECK(ShellText::BuildCmdCommand({}, {"C:\\a b\\main.exe"}, "one two") == "\"C:\\a b\\main.exe\" one two");
    CHECK(ShellText::BuildCmdCommand({{"A", "1 & 2"}}, {"py.exe", "m.py"}, "") ==
          "set \"A=1 & 2\" && \"py.exe\" \"m.py\"");
}
