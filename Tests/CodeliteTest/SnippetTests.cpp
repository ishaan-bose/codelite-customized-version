#include "../CodeLite/SnippetParser.hpp"
#include "../CodeLite/SnippetSession.hpp"

#include <doctest.h>
#include <string>

namespace
{
using Fields = std::vector<SnippetField>;
using Ranges = std::vector<SnippetRange>;

/// A document with a snippet in it
struct Document {
    std::string text;
    SnippetSession session;

    Document(const std::string& before, const std::string& snippet, const std::string& after)
        : text(before + Snippet::Parse(snippet).text + after)
        , session(Snippet::Parse(snippet), static_cast<int>(before.size()))
    {
    }

    void Insert(int pos, const std::string& what)
    {
        text.insert(pos, what);
        session.OnInserted(pos, static_cast<int>(what.size()));
    }

    void Delete(int pos, int length)
    {
        text.erase(pos, length);
        session.OnDeleted(pos, length);
    }

    /// The user types over the active field
    void Type(const std::string& what)
    {
        auto count = session.GetActive().size();
        for (size_t i = 0; i < count; ++i) {
            const auto range = session.GetActive()[i];
            Delete(range.start, range.end - range.start);
            for (size_t k = 0; k < what.size(); ++k) {
                Insert(session.GetActive()[i].end, what.substr(k, 1));
            }
        }
    }

    std::string Active() const
    {
        const auto range = session.GetActive().front();
        return text.substr(range.start, range.end - range.start);
    }
};
} // namespace

TEST_CASE("Snippet: plain text")
{
    const auto snippet = Snippet::Parse("push_back");
    CHECK(snippet.text == "push_back");
    CHECK(snippet.fields == Fields{{0, {9, 9}}});
    CHECK_FALSE(snippet.HasFields());
}

TEST_CASE("Snippet: fields")
{
    const auto snippet = Snippet::Parse("bar(${1:int x}, ${2:int y})");
    CHECK(snippet.text == "bar(int x, int y)");
    CHECK(snippet.fields == Fields{{1, {4, 9}}, {2, {11, 16}}, {0, {17, 17}}});
    CHECK(snippet.HasFields());

    CHECK(Snippet::Parse("a$1b${2}c$0d").fields == Fields{{1, {1, 1}}, {2, {2, 2}}, {0, {3, 3}}});
    CHECK(Snippet::Parse("static_cast<${1:type}>($0)").text == "static_cast<type>()");
}

TEST_CASE("Snippet: nested fields")
{
    const auto snippet = Snippet::Parse("f(${1:a, ${2:b}})");
    CHECK(snippet.text == "f(a, b)");
    CHECK(snippet.fields == Fields{{1, {2, 6}}, {2, {5, 6}, 0}, {0, {7, 7}}});
}

TEST_CASE("Snippet: the same field more than once")
{
    const auto snippet = Snippet::Parse("for (int ${1:i} = 0; $1 < ${2:n}; ++$1)");
    CHECK(snippet.text == "for (int i = 0; i < n; ++i)");
    CHECK(snippet.fields == Fields{{1, {9, 10}}, {1, {16, 17}}, {2, {20, 21}}, {1, {25, 26}}, {0, {27, 27}}});
}

TEST_CASE("Snippet: escapes, choices, variables and transforms")
{
    CHECK(Snippet::Parse("\\$1 \\} \\\\ \\n").text == "$1 } \\ \\n");
    CHECK(Snippet::Parse("${1:a\\}b}").text == "a}b");
    CHECK(Snippet::Parse("${1|one,two|};").text == "one;");
    CHECK(Snippet::Parse("${1|a\\,b,c|}").text == "a,b");
    CHECK(Snippet::Parse("[${TM_FILENAME:none}$CLIPBOARD]").text == "[none]");
    CHECK(Snippet::Parse("${1/(.*)/${1:/upcase}/}x").text == "x");
}

TEST_CASE("Snippet: what is not valid stays as text")
{
    for (const char* text : {"$", "a $ b", "${", "${1", "${1:abc", "${1|a", "{}", "${}", "$99999999999", "${-}"}) {
        CHECK(Snippet::Parse(text).text == text);
        CHECK_FALSE(Snippet::Parse(text).HasFields());
    }
}

TEST_CASE("Snippet: indentation and line endings")
{
    CHECK(Snippet::Indent("if (${1:c}) {\n\t$0\n}", "\r\n", "  ", "    ") == "if (${1:c}) {\r\n      $0\r\n  }");
    CHECK(Snippet::Indent("a\tb\n\t\tc\td", "\n", "\t", "\t") == "a\tb\n\t\t\tc\td");
}

TEST_CASE("SnippetSession: fill in the fields")
{
    Document doc{"p->", "bar(${1:int x}, ${2:int y})", ";"};
    CHECK(doc.Active() == "int x");
    doc.Type("42");
    CHECK(doc.text == "p->bar(42, int y);");
    doc.session.Next();
    CHECK(doc.Active() == "int y");
    CHECK_FALSE(doc.session.IsLast());
    doc.Type("7");
    doc.session.Previous();
    CHECK(doc.Active() == "42");
    doc.session.Previous();
    CHECK(doc.Active() == "42");
    doc.session.Next();
    doc.session.Next();
    CHECK(doc.session.IsLast());
    CHECK(doc.text == "p->bar(42, 7);");
    CHECK(doc.session.GetActive() == Ranges{{13, 13}});
}

TEST_CASE("SnippetSession: empty fields next to each other")
{
    Document doc{"", "$1$2$0", "end"};
    doc.Type("a");
    doc.session.Next();
    doc.Type("b");
    doc.session.Next();
    CHECK(doc.text == "abend");
    CHECK(doc.session.GetActive() == Ranges{{2, 2}});
    doc.session.Previous();
    doc.session.Previous();
    CHECK(doc.Active() == "a");
}

TEST_CASE("SnippetSession: a field used more than once")
{
    Document doc{"", "for (${1:i}; $1; $1) $0", ""};
    doc.Type("idx");
    CHECK(doc.text == "for (idx; idx; idx) ");
    CHECK(doc.session.GetActive() == Ranges{{5, 8}, {10, 13}, {15, 18}});
}

TEST_CASE("SnippetSession: nested fields")
{
    Document doc{"", "f(${1:a, ${2:b}})", ""};
    doc.session.Next();
    doc.Type("xyz");
    CHECK(doc.text == "f(a, xyz)");
    doc.session.Previous();
    CHECK(doc.Active() == "a, xyz");
}

TEST_CASE("SnippetSession: changes outside of the snippet")
{
    Document doc{"\n", "f(${1:a})", "\n"};
    doc.Insert(0, "#include <map>\n");
    CHECK(doc.Active() == "a");
    CHECK(doc.session.Contains(16));
    CHECK_FALSE(doc.session.Contains(15));
    doc.Insert(static_cast<int>(doc.text.size()), "more");
    CHECK(doc.session.GetRange() == SnippetRange{16, 20});
    // Undo of the whole snippet
    doc.Delete(16, 4);
    CHECK(doc.session.GetRange() == SnippetRange{16, 16});
}

TEST_CASE("SnippetSession: the text around it is replaced")
{
    // A formatter or a reload removes all the text and adds the new one
    Document doc{"int x;\n", "f(${1:a})", "\n"};
    doc.Delete(0, static_cast<int>(doc.text.size()));
    CHECK(doc.session.IsGone());
}

TEST_CASE("SnippetSession: typing over the text is not the end of it")
{
    Document doc{"x = ", "f(${1:a})", ";"};
    doc.Type("foo");
    CHECK_FALSE(doc.session.IsGone());
    // The field is the whole snippet
    Document field{"", "${1:a}", ""};
    field.Type("foo");
    CHECK_FALSE(field.session.IsGone());
    CHECK(field.Active() == "foo");
    // Undo of the insertion
    doc.Delete(4, 6);
    CHECK(doc.session.IsGone());
}

TEST_CASE("SnippetSession: a snippet that starts with a field")
{
    Document doc{"x = ", "${1:a}.b", ";"};
    doc.Type("foo");
    CHECK(doc.text == "x = foo.b;");
    CHECK(doc.Active() == "foo");
    CHECK(doc.session.GetRange() == SnippetRange{4, 9});
}
