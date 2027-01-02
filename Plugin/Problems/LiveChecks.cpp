#include "Problems/LiveChecks.hpp"

#include "LSP/ClangdChecks.hpp"
#include "Problems/SillyChecks.hpp"
#include "fileextmanager.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace LiveChecks
{
namespace
{
bool IsWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

/// The word at or after `from`
std::string WordAt(const std::string& line, size_t from)
{
    while (from < line.size() && !IsWordChar(line[from])) {
        ++from;
    }
    size_t to = from;
    while (to < line.size() && IsWordChar(line[to])) {
        ++to;
    }
    return line.substr(from, to - from);
}

bool HasWord(const std::string& line, const std::string& word)
{
    for (size_t pos = line.find(word); pos != std::string::npos; pos = line.find(word, pos + 1)) {
        if ((pos == 0 || !IsWordChar(line[pos - 1])) &&
            (pos + word.size() >= line.size() || !IsWordChar(line[pos + word.size()]))) {
            return true;
        }
    }
    return false;
}

/// The name that the first cause declares: "Timer t();" -> "t", "Playr p;" -> "p"
std::string DeclaredName(const std::string& line, const LSP::Diagnostic& cause)
{
    if (cause.GetCode() == "-Wvexing-parse") {
        const size_t brackets = line.find("()");
        if (brackets == std::string::npos || brackets == 0) {
            return {};
        }
        size_t from = brackets;
        while (from > 0 && std::isspace(static_cast<unsigned char>(line[from - 1]))) {
            --from;
        }
        size_t start = from;
        while (start > 0 && IsWordChar(line[start - 1])) {
            --start;
        }
        return line.substr(start, from - start);
    }
    // The unknown type is at the column of the problem, the name follows it
    size_t pos = std::min<size_t>(std::max(cause.GetRange().GetStart().GetCharacter(), 0), line.size());
    while (pos < line.size() && IsWordChar(line[pos])) {
        ++pos;
    }
    while (pos < line.size() && (line[pos] == ' ' || line[pos] == '*' || line[pos] == '&')) {
        ++pos;
    }
    return pos < line.size() && IsWordChar(line[pos]) ? WordAt(line, pos) : std::string();
}
} // namespace

void MarkFirstCauses(const std::vector<std::string>& lines, std::vector<LSP::Diagnostic>& diagnostics)
{
    for (auto& cause : diagnostics) {
        if (cause.GetCode() != "-Wvexing-parse" && cause.GetCode() != "unknown_typename") {
            continue;
        }
        const int line = cause.GetRange().GetStart().GetLine();
        if (line < 0 || line >= static_cast<int>(lines.size())) {
            continue;
        }
        const std::string name = DeclaredName(lines[line], cause);
        if (name.empty()) {
            continue;
        }
        bool has_followers = false;
        for (auto& other : diagnostics) {
            const int other_line = other.GetRange().GetStart().GetLine();
            // Only errors that name the same thing, later in the file
            if (other_line <= line || other_line >= static_cast<int>(lines.size()) ||
                other.GetSeverity() != LSP::DiagnosticSeverity::Error || !HasWord(lines[other_line], name)) {
                continue;
            }
            const std::string message = other.GetMessage().ToStdString(wxConvUTF8);
            if (message.find("'" + name + "'") == std::string::npos &&
                other.GetCode() != "member_reference_needs_call") {
                continue;
            }
            other.SetNote(wxString::Format(_("Follows from line %d. Fix that one first"), line + 1), false);
            has_followers = true;
        }
        if (has_followers) {
            cause.SetNote(_("Start here"), true);
        }
    }
}

void Add(const wxString& path, std::vector<LSP::Diagnostic>& diagnostics)
{
    const auto type = FileExtManager::GetType(path);
    if (type != FileExtManager::TypeSourceC && type != FileExtManager::TypeSourceCpp &&
        type != FileExtManager::TypeHeader) {
        return;
    }
    IEditor* editor = clGetManager()->FindEditor(path);
    if (!editor) {
        return;
    }
    const std::string text = editor->GetEditorText().ToStdString(wxConvUTF8);

    if (ClangdChecks::ReadOptions().common_mistakes) {
        for (const auto& finding : SillyChecks::Check(text, type == FileExtManager::TypeHeader)) {
            LSP::Diagnostic diagnostic{LSP::Range{{finding.line, finding.column},
                                                  {finding.line, finding.column + finding.length}},
                                       wxString::FromUTF8(finding.message)};
            diagnostic.SetSeverity(LSP::DiagnosticSeverity::Warning);
            diagnostic.SetCode(wxString::FromUTF8(finding.code));
            diagnostic.SetSource("CodeLite");
            diagnostics.push_back(std::move(diagnostic));
        }
    }

    std::vector<std::string> lines;
    std::istringstream stream{text};
    for (std::string line; std::getline(stream, line);) {
        lines.push_back(std::move(line));
    }
    MarkFirstCauses(lines, diagnostics);
}
} // namespace LiveChecks
