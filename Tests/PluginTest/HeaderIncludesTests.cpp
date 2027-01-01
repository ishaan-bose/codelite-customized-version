#include "LSP/HeaderIncludes.hpp"

#include <algorithm>
#include <doctest.h>
#include <wx/ffile.h>
#include <wx/filename.h>

using namespace HeaderIncludes;

namespace
{
bool Has(const std::vector<Symbol>& symbols, const wxString& name, const wxString& scope = wxString())
{
    return std::ranges::any_of(symbols, [&](const Symbol& s) { return s.name == name && s.scope == scope; });
}

void Write(const wxString& path, const wxString& text)
{
    wxFileName::Mkdir(wxFileName(path).GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    wxFFile(path, "wb").Write(text);
}
} // namespace

TEST_CASE("The names that a header declares")
{
    const auto symbols = ParseSymbols(R"cpp(
#ifndef WIDGET_H
#define WIDGET_H
#define MAX_SIZE(x) ((x) * 2) // "{"
#include <string>
class Forward;
/* struct NotThis {}; */
const char* text = "class NotThat {";
struct Widget : public Base<int> {
    int member;
    void Method() {}
};
class EXPORT_ME Exported final {};
template <class T, int N = (1 > 0)> struct Box {};
typedef struct { int x; } Point;
typedef unsigned long Id;
typedef void (*Callback)(int);
using Alias = std::vector<int>;
enum class Colour : int { Red };
inline int Add(int a, int b = 0) { return a + b; }
std::string Name();
constexpr int kSize = 1'000;
extern int counter;
Foo::Foo() {}
static_assert(sizeof(int) == 4);
namespace outer::inner {
struct Deep {};
}
namespace {
struct Hidden {};
}
extern "C" {
void c_function(void);
}
auto raw = R"x( } struct Raw {}; )x";
struct Last {};
#endif
)cpp");
    for (const char* name : {"MAX_SIZE",
                             "Widget",
                             "Exported",
                             "Box",
                             "Point",
                             "Id",
                             "Callback",
                             "Alias",
                             "Colour",
                             "Add",
                             "Name",
                             "kSize",
                             "counter",
                             "Hidden",
                             "c_function",
                             "Last",
                             "text",
                             "raw"}) {
        CAPTURE(name);
        CHECK(Has(symbols, name));
    }
    CHECK(Has(symbols, "Deep", "outer::inner"));
    for (const char* name :
         {"WIDGET_H", "Forward", "NotThis", "NotThat", "member", "Method", "Foo", "Red", "Raw", "static_assert"}) {
        CAPTURE(name);
        CHECK(!Has(symbols, name));
    }
}

TEST_CASE("The unknown name in a message of clangd")
{
    UnknownName name;
    CHECK(ParseMessage("Unknown type name 'Widget' (fix available)", "Widget w;", &name));
    CHECK(name.name == "Widget");
    CHECK(name.scope.empty());
    CHECK(ParseMessage("Use of undeclared identifier 'ns'", "ns::Inner in;", &name));
    CHECK(name.name == "Inner");
    CHECK(name.scope == "ns");
    CHECK(ParseMessage("No type named 'Thing' in namespace 'a::b'", "Thing t;", &name));
    CHECK(name.name == "Thing");
    CHECK(name.scope == "a::b");
    CHECK(ParseMessage("Variable has incomplete type 'Widget'", "w;", &name));
    CHECK(!ParseMessage("Expected ';' after expression", "x", &name));
}

TEST_CASE("Where a new #include belongs")
{
    CHECK(GetIncludeLine("int x;\n") == 0);
    CHECK(GetIncludeLine("// about this file\n\nint x;\n") == 1);
    CHECK(GetIncludeLine("#pragma once\n\nstruct A {};\n") == 1);
    CHECK(GetIncludeLine("#ifndef A_H\n#define A_H\n\nstruct A {};\n#endif\n") == 2);
    CHECK(GetIncludeLine("#include <a>\n#include \"b\"\n#ifdef X\n#include <c>\n#endif\n\nint x;\n") == 2);
}

TEST_CASE("The headers of a project that declare a name")
{
    const wxString root = wxFileName::CreateTempFileName("codelite_includes");
    wxRemoveFile(root);
    Write(root + "/widget.hpp", "struct Widget {};\n");
    Write(root + "/include/gui/button.hpp", "namespace gui { struct Button {}; }\n");
    Write(root + "/build/generated.hpp", "struct Widget {};\n");
    wxString json_root = root;
    json_root.Replace("\\", "/"); // as CMake writes it
    Write(root + "/compile_commands.json",
          "[{\"command\": \"c++ -I" + json_root + "/include -c main.cpp\", \"file\": \"main.cpp\"}]");
    const wxString main = root + "/src/main.cpp";
    Write(main, "");

    CHECK(Find(root, main, "Widget w;\n", {"Widget", ""}, 0) == std::vector<wxString>{"../widget.hpp"});
    // Already there
    CHECK(Find(root, main, "#include \"../widget.hpp\"\nWidget w;\n", {"Widget", ""}, 1).empty());
    // A name of a namespace needs the namespace
    CHECK(Find(root, main, "Button b;\n", {"Button", ""}, 0).empty());
    CHECK(Find(root, main, "Button b;\n", {"Button", "gui"}, 0) == std::vector<wxString>{"gui/button.hpp"});
    CHECK(Find(root, main, "namespace gui {\nButton b;\n}\n", {"Button", ""}, 1) ==
          std::vector<wxString>{"gui/button.hpp"});
    CHECK(Find(root, main, "using namespace gui;\nButton b;\n", {"Button", ""}, 1) ==
          std::vector<wxString>{"gui/button.hpp"});
    wxFileName::Rmdir(root, wxPATH_RMDIR_RECURSIVE);
}
