#include "HeaderIncludes.hpp"

#include <algorithm>
#include <ctime>
#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/regex.h>
#include <wx/tokenzr.h>

namespace HeaderIncludes
{
namespace
{
/// A big project must not freeze the editor
constexpr size_t kMaxHeaders = 4000;
constexpr wxFileOffset kMaxFileSize = 1024 * 1024;
constexpr int kMaxFolderDepth = 12;
constexpr size_t kMaxOffers = 5;

struct Token {
    wxString text; ///< an identifier, "::", or one character
    bool is_name = false;
};

bool IsNameChar(wxUniChar c) { return c == '_' || wxIsalnum(c); }

/// The tokens of `text` without comments, strings and preprocessor lines. The names of macros go to `macros`
std::vector<Token> Tokenize(const wxString& text, std::vector<wxString>* macros)
{
    std::vector<Token> tokens;
    std::vector<wxChar> chars(text.begin(), text.end()); // wxString is slow to index on some systems
    chars.push_back(0);
    chars.push_back(0);
    const size_t length = chars.size() - 2;
    bool line_start = true;
    wxString guard; // the name of the last "#ifndef"
    size_t i = 0;
    const auto skip_to = [&](const wxString& end) {
        for (; i < length; ++i) {
            size_t k = 0;
            while (k < end.length() && i + k < length && chars[i + k] == end[k]) {
                ++k;
            }
            if (k == end.length()) {
                i += k;
                return;
            }
        }
    };
    const auto read_name = [&] {
        while (i < length && (chars[i] == ' ' || chars[i] == '\t')) {
            ++i;
        }
        wxString name;
        while (i < length && IsNameChar(chars[i])) {
            name << chars[i++];
        }
        return name;
    };
    while (i < length) {
        const wxChar c = chars[i];
        const wxChar next = chars[i + 1];
        if (c == '\n') {
            line_start = true;
            ++i;
        } else if (wxIsspace(c)) {
            ++i;
        } else if (c == '/' && next == '/') {
            skip_to("\n");
            line_start = true;
        } else if (c == '/' && next == '*') {
            i += 2;
            skip_to("*/");
        } else if (c == '#' && line_start) {
            ++i;
            const wxString directive = read_name();
            if (directive == "ifndef") {
                guard = read_name();
            } else if (directive == "define") {
                const wxString name = read_name();
                if (macros && !name.empty() && name != guard) {
                    macros->push_back(name);
                }
            }
            // The rest of the directive, also over lines that end with "\"
            while (i < length && chars[i] != '\n') {
                if (chars[i] == '\\' && (chars[i + 1] == '\n' || chars[i + 1] == '\r')) {
                    i += chars[i + 1] == '\r' ? 3 : 2;
                } else if (chars[i] == '/' && chars[i + 1] == '*') {
                    i += 2;
                    skip_to("*/");
                } else {
                    ++i;
                }
            }
        } else if (c == '"' || c == '\'') {
            line_start = false;
            // 1'000'000 is a number
            if (c == '\'' && i > 0 && wxIsxdigit(chars[i - 1]) && wxIsxdigit(next) && chars[i + 2] != '\'') {
                ++i;
                continue;
            }
            for (++i; i < length && chars[i] != c && chars[i] != '\n'; ++i) {
                if (chars[i] == '\\') {
                    ++i;
                }
            }
            ++i;
            tokens.push_back({"\"", false});
        } else if (IsNameChar(c)) {
            line_start = false;
            wxString word;
            while (i < length && IsNameChar(chars[i])) {
                word << chars[i++];
            }
            if (chars[i] == '"' && word.EndsWith("R") && word.length() <= 3) {
                // R"x( ... )x"
                ++i;
                wxString delimiter;
                while (i < length && chars[i] != '(') {
                    delimiter << chars[i++];
                }
                skip_to(")" + delimiter + "\"");
                tokens.push_back({"\"", false});
            } else {
                tokens.push_back({word, !wxIsdigit(word[0])});
            }
        } else {
            line_start = false;
            if (c == ':' && next == ':') {
                tokens.push_back({"::", false});
                i += 2;
            } else {
                tokens.push_back({wxString(c), false});
                ++i;
            }
        }
    }
    return tokens;
}

/// After the bracket that closes the one at `i`
size_t SkipBlock(const std::vector<Token>& tokens, size_t i, const wxString& open, const wxString& close)
{
    int depth = 0;
    for (; i < tokens.size(); ++i) {
        if (tokens[i].text == open) {
            ++depth;
        } else if (tokens[i].text == close && --depth == 0) {
            return i + 1;
        }
    }
    return i;
}

using Statement = std::vector<Token>;

/// Without "template <...>", [[...]] and the like, which can stand before a declaration
Statement Strip(const Statement& statement)
{
    Statement result;
    for (size_t i = 0; i < statement.size(); ++i) {
        const wxString& text = statement[i].text;
        const wxString next = i + 1 < statement.size() ? statement[i + 1].text : wxString();
        if (text == "template" && next == "<") {
            i = SkipBlock(statement, i + 1, "<", ">") - 1;
        } else if (text == "[" && next == "[") {
            i = SkipBlock(statement, i, "[", "]") - 1;
        } else if ((text == "__declspec" || text == "__attribute__" || text == "alignas") && next == "(") {
            i = SkipBlock(statement, i + 1, "(", ")") - 1;
        } else {
            result.push_back(statement[i]);
        }
    }
    return result;
}

bool IsTypeKey(const wxString& text)
{
    return text == "class" || text == "struct" || text == "union" || text == "enum";
}

/// The index of the first of `texts` outside of all brackets, or the size
size_t FindOutside(const Statement& statement, std::initializer_list<const char*> texts)
{
    int depth = 0;
    for (size_t i = 0; i < statement.size(); ++i) {
        const wxString& text = statement[i].text;
        if (depth == 0 && std::ranges::any_of(texts, [&text](const char* t) { return text == t; })) {
            return i;
        }
        if (text == "(" || text == "[" || text == "<") {
            ++depth;
        } else if ((text == ")" || text == "]" || text == ">") && depth > 0) {
            --depth;
        }
    }
    return statement.size();
}

wxString LastName(const Statement& statement, size_t end)
{
    for (size_t i = std::min(end, statement.size()); i > 0; --i) {
        if (statement[i - 1].is_name && statement[i - 1].text != "final") {
            return statement[i - 1].text;
        }
    }
    return {};
}

/// The name of the function whose "(" is at `paren`. Empty for "Foo::bar(", operators and "decltype(...)"
wxString FunctionName(const Statement& statement, size_t paren)
{
    // A pointer to a function: "void (*name)(int)"
    if (paren + 3 < statement.size() && statement[paren + 1].text == "*" && statement[paren + 2].is_name) {
        return statement[paren + 2].text;
    }
    if (paren < 2 || !statement[paren - 1].is_name || statement[paren - 2].text == "::" ||
        statement[paren - 2].text == "operator") {
        return {}; // a macro call has no type before it
    }
    return statement[paren - 1].text;
}

/// The name that a statement without a body declares: "using X = ...", a typedef, a function or a variable
wxString DeclaredName(const Statement& statement)
{
    if (statement.size() < 2 || statement[0].text == "friend" || statement[0].text == "static_assert") {
        return {};
    }
    if (statement[0].text == "using" || statement[0].text == "concept") {
        return statement.size() > 2 && statement[2].text == "=" ? statement[1].text : wxString();
    }
    const size_t paren = FindOutside(statement, {"(", "="});
    if (paren < statement.size() && statement[paren].text == "(") {
        return FunctionName(statement, paren);
    }
    if (IsTypeKey(statement[0].text) && statement.size() == 2) {
        return {}; // a forward declaration
    }
    const size_t end = FindOutside(statement, {"=", "[", ","});
    if (end < 2 || (statement[end - 2].text == "::")) {
        return {};
    }
    return LastName(statement, end);
}

/// The namespace that "namespace a::b" opens, "" for an anonymous one
wxString NamespaceName(const Statement& statement, size_t keyword)
{
    wxString name;
    for (size_t i = keyword + 1; i < statement.size(); ++i) {
        if (statement[i].text == "::") {
            name << "::";
        } else if (statement[i].is_name && statement[i].text != "inline") {
            name << statement[i].text;
        }
    }
    return name;
}

wxString Join(const std::vector<wxString>& scopes)
{
    wxString result;
    for (const wxString& scope : scopes) {
        if (!scope.empty()) {
            result << (result.empty() ? "" : "::") << scope;
        }
    }
    return result;
}

/// Read the declarations at namespace level. `open` gets the namespaces that are open at the end
std::vector<Symbol>
Parse(const std::vector<Token>& tokens, std::vector<wxString>* open, std::set<wxString>* using_namespaces)
{
    std::vector<Symbol> symbols;
    std::vector<wxString> scopes; // one entry for each open "{" of a namespace or of extern "C"
    Statement statement;
    const auto add = [&](const wxString& name) {
        if (!name.empty()) {
            symbols.push_back({name, Join(scopes)});
        }
    };
    for (size_t i = 0; i < tokens.size(); ++i) {
        const wxString& text = tokens[i].text;
        if (text == "{") {
            const Statement head = Strip(statement);
            const size_t space = FindOutside(head, {"namespace"});
            const size_t paren = FindOutside(head, {"(", "="});
            const size_t key = FindOutside(head, {"class", "struct", "union", "enum"});
            if (space < head.size()) {
                scopes.push_back(NamespaceName(head, space));
                statement.clear();
                continue;
            }
            if (head.size() == 2 && head[0].text == "extern" && head[1].text == "\"") {
                scopes.emplace_back();
                statement.clear();
                continue;
            }
            if (key < head.size() && paren == head.size()) {
                // class EXPORT Name final : public Base {
                const size_t colon = FindOutside(head, {":", "<"});
                if (colon == head.size() || head[colon].text == ":") { // "<": a specialisation
                    const wxString name = LastName(head, colon);
                    if (!IsTypeKey(name)) {
                        add(name);
                    }
                }
                i = SkipBlock(tokens, i, "{", "}") - 1;
                // "typedef struct { ... } Name;" and "struct { ... } name;"
                statement.clear();
                for (++i; i < tokens.size() && tokens[i].text != ";"; ++i) {
                    if (tokens[i].is_name && (statement.empty() || statement.back().text == ",")) {
                        add(tokens[i].text);
                    }
                    statement.push_back(tokens[i]);
                }
                statement.clear();
                continue;
            }
            const bool is_function = paren < head.size() && head[paren].text == "(";
            if (is_function) {
                add(FunctionName(head, paren));
            } else {
                add(DeclaredName(head)); // a variable with "{...}"
            }
            i = SkipBlock(tokens, i, "{", "}") - 1;
            statement.clear();
        } else if (text == "}") {
            if (!scopes.empty()) {
                scopes.pop_back();
            }
            statement.clear();
        } else if (text == ";") {
            const Statement whole = Strip(statement);
            if (whole.size() > 2 && whole[0].text == "using" && whole[1].text == "namespace") {
                if (using_namespaces) {
                    using_namespaces->insert(NamespaceName(whole, 1));
                }
            } else {
                add(DeclaredName(whole));
            }
            statement.clear();
        } else {
            statement.push_back(tokens[i]);
            if (text == ":" && statement.size() == 2) {
                statement.clear(); // "public:"
            }
        }
    }
    if (open) {
        *open = scopes;
    }
    return symbols;
}

wxString ReadFile(const wxString& path)
{
    wxFFile file(path, "rb");
    if (!file.IsOpened() || file.Length() > kMaxFileSize) {
        return {};
    }
    wxString text;
    if (!file.ReadAll(&text, wxConvUTF8) || (text.empty() && file.Length() > 0)) {
        file.Seek(0);
        file.ReadAll(&text, wxConvISO8859_1); // not UTF-8: the names are still readable
    }
    return text;
}

bool IsHeader(const wxString& path)
{
    const wxString extension = wxFileName(path).GetExt().Lower();
    return extension == "h" || extension == "hpp" || extension == "hh" || extension == "hxx" || extension == "h++";
}

/// Folders with generated or downloaded files
bool IsSkippedFolder(const wxString& name)
{
    return name.StartsWith(".") || name == "build" || name.StartsWith("cmake-build") || name.StartsWith("build-") ||
           name == "node_modules" || name == "target" || name == "vcpkg_installed" || name == "__pycache__";
}

void ListHeaders(const wxString& folder, int depth, std::vector<wxString>& headers)
{
    if (depth > kMaxFolderDepth || headers.size() >= kMaxHeaders) {
        return;
    }
    wxDir dir;
    if (!wxDir::Exists(folder) || !dir.Open(folder)) {
        return;
    }
    wxString name;
    for (bool more = dir.GetFirst(&name, wxEmptyString, wxDIR_FILES | wxDIR_NO_FOLLOW); more;
         more = dir.GetNext(&name)) {
        if (IsHeader(name) && headers.size() < kMaxHeaders) {
            headers.push_back(folder + wxFILE_SEP_PATH + name);
        }
    }
    for (bool more = dir.GetFirst(&name, wxEmptyString, wxDIR_DIRS | wxDIR_NO_FOLLOW); more;
         more = dir.GetNext(&name)) {
        if (!IsSkippedFolder(name)) {
            ListHeaders(folder + wxFILE_SEP_PATH + name, depth + 1, headers);
        }
    }
}

/// The symbols of a header, read again only when the file changed
const std::vector<Symbol>& GetSymbols(const wxString& path)
{
    struct Entry {
        time_t time = 0;
        wxULongLong size;
        std::vector<Symbol> symbols;
    };
    static std::map<wxString, Entry> cache;
    const wxFileName file(path);
    const time_t time = wxFileModificationTime(path);
    const wxULongLong size = file.GetSize();
    Entry& entry = cache[path];
    if (entry.time != time || entry.size != size) {
        entry = {time, size, ParseSymbols(ReadFile(path))};
    }
    return entry.symbols;
}

/// The include folders (-I) that the project is compiled with
std::vector<wxString> GetIncludeDirs(const wxString& root_dir)
{
    wxArrayString folders;
    folders.Add(root_dir);
    wxDir dir;
    if (dir.Open(root_dir)) {
        wxString name;
        for (bool more = dir.GetFirst(&name, wxEmptyString, wxDIR_DIRS | wxDIR_HIDDEN); more;
             more = dir.GetNext(&name)) {
            if (name.Contains("build")) {
                folders.Add(root_dir + wxFILE_SEP_PATH + name);
            }
        }
    }
    static const wxRegEx flag(
        R"x(-(I|isystem|iquote)(\\"|",[[:space:]]*"|[[:space:]]+|"|)([^"\\[:space:]]+))x", wxRE_ADVANCED);
    std::set<wxString> dirs;
    for (const wxString& folder : folders) {
        for (const char* name : {"compile_commands.json", "compile_flags.txt"}) {
            const wxString path = folder + wxFILE_SEP_PATH + name;
            if (!wxFileName::FileExists(path)) {
                continue;
            }
            wxString text = ReadFile(path);
            text.Replace("\\\\", "/"); // Windows paths in JSON
            if (path.EndsWith(".txt")) {
                text.Replace("\\", "/");
            }
            for (size_t from = 0; from < text.length() && flag.Matches(text.Mid(from));) {
                const wxString rest = text.Mid(from);
                size_t start = 0, length = 0;
                if (!flag.GetMatch(&start, &length, 0)) {
                    break;
                }
                wxFileName include = wxFileName::DirName(flag.GetMatch(rest, 3));
                include.MakeAbsolute(folder);
                // Only folders of the project: the headers that are looked for are nowhere else
                wxFileName inside = include;
                if (inside.MakeRelativeTo(root_dir) && (inside.GetDirCount() == 0 || inside.GetDirs()[0] != "..")) {
                    dirs.insert(include.GetPath());
                }
                from += start + length;
            }
        }
    }
    return {dirs.begin(), dirs.end()};
}

wxString Relative(const wxString& header, const wxString& folder)
{
    wxFileName name(header);
    if (!name.MakeRelativeTo(folder)) {
        return {};
    }
    return name.GetFullPath(wxPATH_UNIX);
}

/// The text between the quotes of the #include
wxString Spell(const wxString& header, const wxString& file, const std::vector<wxString>& include_dirs)
{
    const wxString near_file = Relative(header, wxFileName(file).GetPath());
    wxString best = near_file.StartsWith("..") ? wxString() : near_file;
    for (const wxString& dir : include_dirs) {
        const wxString name = Relative(header, dir);
        if (!name.empty() && !name.StartsWith("..") && (best.empty() || name.length() < best.length())) {
            best = name;
        }
    }
    return best.empty() ? near_file : best; // from the folder of the file, this one always works
}

bool IsIncluded(const wxString& text, const wxString& header)
{
    const wxString name = wxFileName(header).GetFullName();
    wxStringTokenizer lines(text, "\n");
    while (lines.HasMoreTokens()) {
        wxString line = lines.GetNextToken().Trim(false);
        if (!line.StartsWith("#") || !line.Mid(1).Trim(false).StartsWith("include")) {
            continue;
        }
        const wxString included = line.AfterFirst('"').BeforeFirst('"');
        if (included == name || included.EndsWith("/" + name)) {
            return true;
        }
    }
    return false;
}
} // namespace

bool ParseMessage(const wxString& message, const wxString& rest, UnknownName* name)
{
    static const wxRegEx member("[Nn]o (member|type|template|type or template) named '([A-Za-z_0-9]+)' in namespace "
                                "'([A-Za-z_0-9:]+)'");
    static const wxRegEx unknown("(Unknown type name|Use of undeclared identifier|No template named|"
                                 "Call to undeclared function|incomplete type) '([A-Za-z_0-9:]+)'");
    *name = {};
    if (member.Matches(message)) {
        *name = {member.GetMatch(message, 2), member.GetMatch(message, 3)};
    } else if (unknown.Matches(message)) {
        name->name = unknown.GetMatch(message, 2);
        if (name->name.Contains("::")) {
            name->scope = name->name.substr(0, name->name.rfind("::"));
            name->name = name->name.substr(name->name.rfind("::") + 2);
        }
    } else {
        return false;
    }
    // "ns::Thing" when "ns" itself is unknown: look for Thing in ns
    static const wxRegEx qualified("^([A-Za-z_][A-Za-z_0-9]*(::[A-Za-z_][A-Za-z_0-9]*)+)");
    if (name->scope.empty() && rest.StartsWith(name->name + "::") && qualified.Matches(rest)) {
        const wxString whole = qualified.GetMatch(rest, 1);
        name->scope = whole.substr(0, whole.rfind("::"));
        name->name = whole.substr(whole.rfind("::") + 2);
    }
    return true;
}

std::vector<Symbol> ParseSymbols(const wxString& text)
{
    std::vector<wxString> macros;
    const auto tokens = Tokenize(text, &macros);
    auto symbols = Parse(tokens, nullptr, nullptr);
    for (const wxString& macro : macros) {
        symbols.push_back({macro, wxString()});
    }
    return symbols;
}

Context ParseContext(const wxString& text)
{
    std::vector<wxString> open;
    Context context;
    Parse(Tokenize(text, nullptr), &open, &context.scopes);
    // Inside "namespace a::b" the names of a and of a::b are visible
    wxString scope;
    wxStringTokenizer parts(Join(open), ":", wxTOKEN_STRTOK);
    while (parts.HasMoreTokens()) {
        scope << (scope.empty() ? "" : "::") << parts.GetNextToken();
        context.scopes.insert(scope);
    }
    return context;
}

int GetIncludeLine(const wxString& text)
{
    // After the last #include before the code, else after "#pragma once" or the include guard, else after the first
    // comment. Includes inside of another "#if" are not used
    const wxArrayString lines = wxSplit(text, '\n', '\0');
    int after_include = -1, after_guard = -1, after_comment = 0;
    int depth = 0, guard_depth = 0;
    bool in_comment = false, only_comments = true;
    wxString guard;
    for (size_t i = 0; i < lines.size(); ++i) {
        wxString line = lines[i];
        line.Trim().Trim(false);
        const int next = static_cast<int>(i) + 1;
        if (in_comment || line.StartsWith("/*")) {
            in_comment = !line.Contains("*/");
        } else if (line.StartsWith("#")) {
            wxString directive = line.Mid(1).Trim(false);
            if (directive.StartsWith("include")) {
                if (depth == guard_depth) {
                    after_include = next;
                }
            } else if (directive.StartsWith("pragma once")) {
                after_guard = next;
            } else if (directive.StartsWith("if")) {
                if (only_comments && directive.StartsWith("ifndef")) {
                    guard = directive.Mid(6).Trim(false);
                }
                ++depth;
            } else if (directive.StartsWith("endif")) {
                --depth;
            } else if (directive.StartsWith("define") && depth == 1 && !guard.empty() &&
                       directive.Mid(6).Trim(false) == guard) {
                after_guard = next;
                guard_depth = 1;
            }
            only_comments = false;
        } else if (line.empty() || line.StartsWith("//")) {
            if (only_comments && !line.empty()) {
                after_comment = next;
            }
            continue;
        } else {
            break; // the code begins
        }
        if (only_comments) {
            after_comment = next;
        }
    }
    return after_include >= 0 ? after_include : (after_guard >= 0 ? after_guard : after_comment);
}

std::vector<wxString>
Find(const wxString& root_dir, const wxString& file, const wxString& file_text, const UnknownName& name, int line)
{
    // The headers of the project, listed again after some seconds
    static wxString listed_root;
    static time_t listed_time = 0;
    static std::vector<wxString> headers;
    if (listed_root != root_dir || time(nullptr) - listed_time > 5) {
        headers.clear();
        ListHeaders(root_dir, 0, headers);
        listed_root = root_dir;
        listed_time = time(nullptr);
    }

    size_t end = 0;
    for (int i = 0; i < line && end != wxString::npos; ++i) {
        end = file_text.find('\n', end);
        end = end == wxString::npos ? end : end + 1;
    }
    const Context context = ParseContext(file_text.substr(0, end));

    const auto is_visible = [&](const wxString& scope) {
        if (name.scope.empty()) {
            return scope.empty() || context.scopes.contains(scope);
        }
        if (scope == name.scope) {
            return true;
        }
        return std::ranges::any_of(
            context.scopes, [&](const wxString& around) { return scope == around + "::" + name.scope; });
    };

    std::vector<wxString> found;
    for (const wxString& header : headers) {
        if (wxFileName(header).SameAs(wxFileName(file))) {
            continue;
        }
        const auto& symbols = GetSymbols(header);
        if (std::ranges::any_of(
                symbols, [&](const Symbol& symbol) { return symbol.name == name.name && is_visible(symbol.scope); }) &&
            !IsIncluded(file_text, header)) {
            found.push_back(header);
        }
    }
    if (found.empty()) {
        return found;
    }

    const auto include_dirs = GetIncludeDirs(root_dir);
    for (wxString& header : found) {
        header = Spell(header, file, include_dirs);
    }
    // The nearest ones first
    std::ranges::stable_sort(
        found, {}, [](const wxString& header) { return std::pair{header.Freq('/'), header.length()}; });
    if (found.size() > kMaxOffers) {
        found.resize(kMaxOffers);
    }
    return found;
}
} // namespace HeaderIncludes
