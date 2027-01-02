#include "Problems/ErrorText.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace ErrorText
{
namespace
{
// std::regex is recursive: a very long line can use the whole stack
constexpr size_t kMaxLineLength = 2000;

void ReplaceAll(std::string& text, const std::string& what, const std::string& with)
{
    for (size_t pos = text.find(what); pos != std::string::npos; pos = text.find(what, pos + with.length())) {
        text.replace(pos, what.length(), with);
    }
}

/// The position after the ">" that closes the "<" at `open`, or npos
size_t FindClose(const std::string& text, size_t open)
{
    int depth = 0;
    for (size_t i = open; i < text.length(); ++i) {
        if (text[i] == '<') {
            ++depth;
        } else if (text[i] == '>' && text[i - 1] != '-' && --depth == 0) {
            return i + 1;
        }
    }
    return std::string::npos;
}

/// Remove ", std::allocator<...>" and friends: they are the default, nobody wrote them
void RemoveDefaultArgument(std::string& text, const std::string& name)
{
    size_t pos = 0;
    while ((pos = text.find(name, pos)) != std::string::npos) {
        const size_t open = pos + name.length() - 1;
        const size_t close = FindClose(text, open);
        if (close == std::string::npos) {
            return;
        }
        size_t start = pos;
        while (start > 0 && text[start - 1] == ' ') {
            --start;
        }
        if (start == 0 || text[start - 1] != ',') {
            pos = close;
            continue; // it is not an argument
        }
        --start;
        size_t end = close;
        // "> >" of old compilers
        if (end + 1 < text.length() && text[end] == ' ' && text[end + 1] == '>') {
            ++end;
        }
        text.erase(start, end - start);
        if (text.compare(start, 2, " >") == 0) {
            text.erase(start, 1);
        }
        pos = start;
    }
}

std::string ShortNames(std::string text)
{
    ReplaceAll(text, "std::__cxx11::", "std::");
    ReplaceAll(text, "std::__1::", "std::");
    ReplaceAll(text, "__gnu_cxx::__normal_iterator", "iterator");
    static const std::pair<const char*, const char*> strings[] = {
        {"basic_string<char, std::char_traits<char>, std::allocator<char> >", "string"},
        {"basic_string<char, std::char_traits<char>, std::allocator<char>>", "string"},
        {"basic_string<char>", "string"},
        {"basic_string<wchar_t>", "wstring"},
        {"basic_string_view<char>", "string_view"},
        {"basic_ostream<char>", "ostream"},
        {"basic_istream<char>", "istream"},
        {"basic_ostream<char, std::char_traits<char> >", "ostream"},
        {"basic_istream<char, std::char_traits<char> >", "istream"},
    };
    for (const auto& [from, to] : strings) {
        const std::string long_name = from;
        const std::string short_name = to;
        ReplaceAll(text, "std::" + long_name, "std::" + short_name);
        // clang drops the "std::" in "aka" texts
        for (size_t pos = text.find(long_name); pos != std::string::npos; pos = text.find(long_name, pos)) {
            text.replace(pos, long_name.length(), "std::" + short_name);
        }
    }
    for (const char* name : {"std::allocator<", "std::char_traits<", "std::default_delete<"}) {
        RemoveDefaultArgument(text, name);
    }
    ReplaceAll(text, "> >", ">>");
    for (const char* name : {"string", "wstring", "string_view", "ostream", "istream"}) {
        ReplaceAll(text, std::string("std::") + name + " >", std::string("std::") + name + ">");
    }
    return text;
}

std::string WithoutStd(std::string text)
{
    ReplaceAll(text, "std::", "");
    ReplaceAll(text, " ", "");
    return text;
}

std::string Trim(const std::string& text)
{
    const size_t from = text.find_first_not_of(" \t\r");
    if (from == std::string::npos) {
        return {};
    }
    return text.substr(from, text.find_last_not_of(" \t\r") + 1 - from);
}

bool IsWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

/// GCC quotes with ‘...’ and the C locale with '...'
std::string NormalQuotes(std::string text)
{
    ReplaceAll(text, "\xE2\x80\x98", "'");
    ReplaceAll(text, "\xE2\x80\x99", "'");
    ReplaceAll(text, "`", "'");
    return text;
}

std::vector<std::string> Quoted(const std::string& text)
{
    std::vector<std::string> parts;
    size_t from = text.find('\'');
    while (from != std::string::npos) {
        const size_t to = text.find('\'', from + 1);
        if (to == std::string::npos) {
            break;
        }
        parts.push_back(text.substr(from + 1, to - from - 1));
        from = text.find('\'', to + 1);
    }
    return parts;
}
} // namespace

std::string ShortTypeNames(const std::string& message)
{
    std::string text = ShortNames(message);
    // "'std::string' (aka 'std::string')" and "'const std::string' (aka 'const std::string')"
    size_t pos = 0;
    while ((pos = text.find(" (aka '", pos)) != std::string::npos) {
        const size_t end = text.find("')", pos + 7);
        if (end == std::string::npos || pos == 0 || text[pos - 1] != '\'') {
            pos += 7;
            continue;
        }
        const size_t open = text.rfind('\'', pos - 2);
        if (open == std::string::npos) {
            pos += 7;
            continue;
        }
        const std::string name = text.substr(open + 1, pos - open - 2);
        const std::string aka = text.substr(pos + 7, end - pos - 7);
        // An aka with a long template name inside says nothing that helps
        if (WithoutStd(name) == WithoutStd(aka) ||
            (name.find("std::string") != std::string::npos && aka.find("string<") != std::string::npos)) {
            text.erase(pos, end + 2 - pos);
        } else {
            pos = end + 2;
        }
    }
    return text;
}

std::string CleanMessage(const std::string& message)
{
    std::string text = message;
    ReplaceAll(text, " (fix available)", "");
    ReplaceAll(text, " (fixes available)", "");
    if (text.starts_with("In template: ")) {
        text.erase(0, 13);
        if (!text.empty()) {
            text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
        }
    }
    return ShortTypeNames(text);
}

std::string LineAndColumn(int line, int column)
{
    if (line <= 0) {
        return {};
    }
    std::string text = "line " + std::to_string(line);
    if (column > 0) {
        text += ", col " + std::to_string(column);
    }
    return text;
}

std::string PlainHint(const std::string& code, const std::string& message_in, const std::string& source_line)
{
    const std::string message = NormalQuotes(message_in);
    const auto quoted = Quoted(message);
    const auto first = [&quoted]() { return quoted.empty() ? std::string() : quoted.front(); };
    const auto has = [&message](const char* part) { return message.find(part) != std::string::npos; };

    if (code == "ovl_deleted_init" || has("use of deleted function")) {
        if (has("unique_ptr")) {
            return "A unique_ptr cannot be copied. std::move() hands it over, and leaves the old one empty.";
        }
        return {};
    }
    if (code == "member_function_call_bad_cvr" || has("discards qualifiers")) {
        return "This object is read-only here (const), but the function wants to change it. Add const after the "
               "function's () if it changes nothing.";
    }
    if (code == "abstract_type_in_decl" || code == "allocation_of_abstract_type" || has("is an abstract class") ||
        (has("cannot declare variable") && has("abstract type"))) {
        return "A function that is '= 0' in the base class has no match here. Check its name, its arguments and "
               "'const'.";
    }
    if ((code == "typecheck_invalid_operands" || has("invalid operands")) &&
        (has("const char[") || has("const char *") || has("const char*"))) {
        return "Text in quotes cannot be added with +. Make the first one a string: std::string(\"a\") + \"b\".";
    }
    if (code == "deduced_class_template_ctor_no_viable" || has("class template argument deduction failed") ||
        has("use of class template")) {
        return "Say what goes in it, between < and >, for example Box<int>.";
    }
    if (code == "access" || has("is a private member") || has("is private within this context")) {
        std::string name = first();
        if (!name.empty()) {
            return "Only the class itself can use '" + name + "', because it is private.";
        }
        return {};
    }
    if (code == "ovl_no_viable_function_in_call" || code == "ovl_no_viable_member_function_in_call" ||
        has("no matching function for call")) {
        return "Check the number and the types of the arguments against the function's declaration.";
    }
    if (code == "-Wvexing-parse" || has("empty parentheses were disambiguated")) {
        return "This line declares a function, not an object. Remove the ().";
    }
    if (code == "unknown_typename" || has("does not name a type")) {
        return "The type is not known here: check the spelling, or add the #include that declares it.";
    }
    if (code == "expected_semi_declaration" || code == "expected_semi_after_expr" ||
        message.starts_with("expected ';'") || message.starts_with("Expected ';'")) {
        return "A ; is missing at the end of the statement before this spot.";
    }
    if (code == "-Wreturn-type" || has("no return statement")) {
        return "Some way through this function ends without 'return'.";
    }
    if (code == "-Wshadow" || has("shadows a")) {
        return "This new variable hides another one with the same name. Rename it, or drop the type to use the other.";
    }
    if (code == "-Wimplicit-fallthrough" || has("fall through") || has("fall-through")) {
        return "This case runs on into the next one. Add 'break;', or [[fallthrough]]; if that is meant.";
    }
    if (code == "typecheck_member_reference_suggestion" || has("did you mean to use '->'")) {
        return "This is a pointer: use -> instead of .";
    }
    (void)source_line;
    return {};
}

bool IsSystemFile(const std::string& file_in)
{
    std::string file = file_in;
    std::replace(file.begin(), file.end(), '\\', '/');
    for (const char* part : {"/include/c++/",
                             "/lib/gcc/",
                             "/lib/clang/",
                             "/mingw64/include/",
                             "/mingw32/include/",
                             "/clang64/include/",
                             "/ucrt64/include/",
                             "/Program Files",
                             "/Xcode.app/"}) {
        if (file.find(part) != std::string::npos) {
            return true;
        }
    }
    return file.starts_with("/usr/");
}

namespace
{
const std::regex& PlaceRegex()
{
    // "file:line:column: text", "file:line: text". A Windows path starts with a drive
    static const std::regex re{R"(^((?:[A-Za-z]:)?[^:]+):(\d{1,8}):(?:(\d{1,8}):)?\s*(.*)$)"};
    return re;
}

bool ParsePlace(const std::string& line, Place& place)
{
    std::smatch match;
    if (line.length() > kMaxLineLength || !std::regex_match(line, match, PlaceRegex())) {
        return false;
    }
    place.file = Trim(match.str(1));
    place.line = std::stoi(match.str(2));
    place.column = match[3].matched ? std::stoi(match.str(3)) : 0;
    place.text = match.str(4);
    return true;
}

bool IsErrorLine(const std::string& line)
{
    return line.find(": error:") != std::string::npos || line.find(": warning:") != std::string::npos ||
           line.find(": fatal error:") != std::string::npos || line.starts_with("error:");
}

/// A line that GCC prints before the error that it belongs to
bool IsContextLine(const std::string& line)
{
    for (const char* part : {"required from",
                             "required by",
                             "In instantiation of",
                             "In substitution of",
                             "In member function",
                             "In function",
                             "In constructor",
                             "In lambda function",
                             "At global scope",
                             "In file included from",
                             "In destructor"}) {
        if (line.find(part) != std::string::npos) {
            return true;
        }
    }
    return Trim(line).starts_with("from ");
}

std::string TemplateArgument(const std::string& context, const char* name)
{
    // "[with _Tp = Point]" or "[with _Key = Point; ...]"
    const std::string key = std::string(name) + " = ";
    const size_t from = context.find(key);
    if (from == std::string::npos) {
        return {};
    }
    const size_t to = context.find_first_of(";]", from + key.length());
    return to == std::string::npos ? std::string() : context.substr(from + key.length(), to - from - key.length());
}

void ExplainSystemError(const std::string& error, const std::string& context, BuildExplanation& result)
{
    const auto has = [&error](const char* part) { return error.find(part) != std::string::npos; };
    const auto in_context = [&context](const char* part) { return context.find(part) != std::string::npos; };

    const bool is_ordering = has("operator<'") || has("operator<' (") || has("('const Point' and") ||
                             (has("invalid operands") && in_context("std::less"));
    if (is_ordering && (has("operator<") || in_context("std::less"))) {
        std::string type = TemplateArgument(context, "_Tp");
        if (type.empty()) {
            type = TemplateArgument(context, "_Key");
        }
        if ((in_context("std::map") || in_context("std::set") || in_context("stl_map") || in_context("stl_set") ||
             in_context("__tree")) &&
            !type.empty()) {
            result.message = ShortTypeNames(type) + " cannot be a key of a map or a set: it has no operator <.";
            result.hint = "Write bool operator<(const " + ShortTypeNames(type) + "& a, const " + ShortTypeNames(type) +
                          "& b), or use std::unordered_map with a hash.";
        } else if (!type.empty()) {
            result.message = ShortTypeNames(type) + " cannot be compared with <.";
        }
        return;
    }
    if (has("operator-'") && (in_context("std::sort") || in_context("__sort") || in_context("std::__lg"))) {
        result.message = "std::sort cannot sort this container: it needs one that can jump to any item.";
        result.hint = "A std::list has its own sort: list.sort(). Or copy the items to a std::vector first.";
        return;
    }
    if (has("operator<<'") && has("no match")) {
        result.message = "This value cannot be printed with <<: its type has no operator <<.";
        return;
    }
    if (has("use of deleted function") && has("unique_ptr")) {
        result.message = "A unique_ptr was copied, and it cannot be.";
        result.hint = "std::move() hands it over, and leaves the old one empty.";
    }
}
} // namespace

BuildExplanation ExplainBuildError(const std::vector<std::string>& lines, size_t index)
{
    BuildExplanation result;
    if (index >= lines.size()) {
        return result;
    }
    const std::string error = NormalQuotes(lines[index]);
    Place at;
    if (!ParsePlace(error, at)) {
        return result;
    }

    // The lines before (GCC) and after (clang) the error
    constexpr size_t kMaxContext = 200;
    size_t from = index;
    while (from > 0 && index - from < kMaxContext && !IsErrorLine(lines[from - 1]) && IsContextLine(lines[from - 1])) {
        --from;
    }
    size_t to = index + 1;
    while (to < lines.size() && to - index < kMaxContext && !IsErrorLine(lines[to])) {
        if (IsContextLine(lines[to]) && lines[to].find(": note:") == std::string::npos && !lines[to].starts_with(" ")) {
            break; // the next error starts here
        }
        ++to;
    }

    std::string context;
    for (size_t i = from; i < to; ++i) {
        context += NormalQuotes(lines[i]) + "\n";
        if (i == index) {
            continue;
        }
        Place place;
        if (!ParsePlace(NormalQuotes(lines[i]), place)) {
            continue;
        }
        const bool is_step = place.text.find("required") != std::string::npos ||
                             place.text.find("requested here") != std::string::npos ||
                             place.text.find("in instantiation of") != std::string::npos;
        if (is_step) {
            result.steps.push_back(std::move(place));
        }
    }
    for (size_t i = from; i < to; ++i) {
        result.full += lines[i] + "\n";
    }

    if (!IsSystemFile(at.file)) {
        return result;
    }
    // The user's line that is the nearest to the error: the innermost step that is not in a library
    const auto iter = std::find_if(
        result.steps.begin(), result.steps.end(), [](const Place& place) { return !IsSystemFile(place.file); });
    if (iter != result.steps.end()) {
        result.place = *iter;
    }
    if (result.place.line > 0) {
        ExplainSystemError(at.text, context, result);
        if (result.message.empty()) {
            std::string text = at.text;
            for (const char* prefix : {"error: ", "warning: "}) {
                if (text.starts_with(prefix)) {
                    text.erase(0, std::string(prefix).length());
                }
            }
            result.message = "The standard library cannot do this: " + ShortTypeNames(text);
        }
    }
    return result;
}

namespace
{
/// "Enemy::attack(int) const" -> "Enemy", "twice<int>(int)" -> "twice"
std::string OwnerName(const std::string& symbol)
{
    std::string name = symbol.substr(0, symbol.find('('));
    if (const size_t space = name.rfind(' ', name.find('<')); space != std::string::npos) {
        name.erase(0, space + 1); // the return type
    }
    if (const size_t colons = name.rfind("::"); colons != std::string::npos) {
        name.erase(colons);
        if (const size_t before = name.rfind("::"); before != std::string::npos) {
            name.erase(0, before + 2);
        }
    }
    return name.substr(0, name.find('<'));
}

std::string LibraryOfSymbol(const std::string& symbol)
{
    static const std::pair<const char*, const char*> libraries[] = {{"SDL_", "SDL2/SDL.h"},
                                                                    {"curl_", "curl/curl.h"},
                                                                    {"sqlite3_", "sqlite3.h"},
                                                                    {"glfw", "GLFW/glfw3.h"},
                                                                    {"deflate", "zlib.h"},
                                                                    {"inflate", "zlib.h"},
                                                                    {"compress", "zlib.h"},
                                                                    {"SSL_", "openssl/ssl.h"},
                                                                    {"EVP_", "openssl/evp.h"}};
    for (const auto& [prefix, header] : libraries) {
        if (symbol.starts_with(prefix)) {
            return header;
        }
    }
    return {};
}
} // namespace

BuildExplanation ExplainLinkerError(const std::vector<std::string>& lines, size_t index)
{
    BuildExplanation result;
    if (index >= lines.size() || lines[index].length() > kMaxLineLength) {
        return result;
    }
    const std::string line = NormalQuotes(lines[index]);
    // GNU ld: "undefined reference to 'X'" and "multiple definition of 'X'". lld: "undefined symbol: X"
    static const std::regex re_undefined{R"((?:undefined reference to '(.+?)'\s*$)|(?:undefined symbol: (.+)$))"};
    static const std::regex re_multiple{R"((?:multiple definition of '(.+?)';)|(?:duplicate symbol: (.+)$))"};
    std::smatch match;
    const bool is_multiple = std::regex_search(line, match, re_multiple);
    if (!is_multiple && !std::regex_search(line, match, re_undefined)) {
        return result;
    }
    result.symbol = match[1].matched ? match.str(1) : match.str(2);

    // The place: "/path/main.cpp:5: undefined ...", also behind the name of the linker
    static const std::regex re_place{
        R"((?:^|[\s:])((?:[A-Za-z]:(?=[\\/]))?[^:()\s][^:()]*\.(?:c|cc|cpp|cxx|c\+\+|h|hh|hpp|hxx)):(?:\(\.[^)]*\)|(\d{1,8})))"};
    const auto find_place = [](const std::string& text) {
        Place place;
        std::smatch found;
        if (std::regex_search(text, found, re_place) && found[2].matched) {
            place.file = Trim(found.str(1));
            place.line = std::stoi(found.str(2));
        }
        return place;
    };
    result.place = find_place(line.substr(0, match.position(0)));
    // lld names the places in the next lines: ">>> referenced by a.cpp:3"
    for (size_t i = index + 1; i < lines.size() && i < index + 6 && lines[i].starts_with(">>>"); ++i) {
        if (const Place place = find_place(lines[i]); place.line > 0) {
            if (result.place.line == 0) {
                result.place = place;
            } else {
                result.steps.push_back(place);
            }
        }
    }

    const std::string& symbol = result.symbol;
    const std::string owner = OwnerName(symbol);
    if (is_multiple) {
        // "...; a.o:/path/a.cpp:3: first defined here"
        if (Place first = find_place(line.substr(match.position(0) + match.length(0))); first.line > 0) {
            first.text = "first defined here";
            result.steps.push_back(first);
        }
        result.message =
            "'" + symbol + "' is defined in two places. If it is in a header that two files include, " +
            (symbol.find('(') == std::string::npos ? "write 'inline' before it."
                                                   : "write 'inline' before it, or move its body to one .cpp file.");
        return result;
    }
    for (const char* prefix : {"vtable for ", "typeinfo for "}) {
        if (symbol.starts_with(prefix)) {
            result.class_name = symbol.substr(std::string(prefix).length());
            result.message = "A virtual function of " + result.class_name +
                             " has no body. Give every virtual function a body, or write = 0 after it.";
            return result;
        }
    }
    const std::string name = symbol.substr(0, symbol.find('('));
    result.library = LibraryOfSymbol(name);
    if (name.find('<') != std::string::npos) {
        result.class_name = owner.empty() ? name.substr(0, name.find('<')) : owner;
        const std::string shown = name.substr(0, name.find('<'));
        result.message = "The body of the template '" + shown.substr(shown.rfind(' ') + 1) +
                         "' is not seen where it is used. Move the body from the .cpp file to the header.";
    } else if (!result.library.empty()) {
        result.message = "'" + name +
                         "' is a function of a library that is not linked. Add the library with Add "
                         "Library.";
    } else if (name == "main") {
        result.message = "The program has no main() function.";
    } else {
        result.class_name = owner;
        result.message = "'" + name +
                         "' is declared, but no file that is built has its body. Write the body, or add "
                         "its .cpp file to the project.";
    }
    return result;
}
} // namespace ErrorText
