#include "Problems/ProblemsModel.hpp"

#include <algorithm>
#include <tuple>

namespace
{
Problem FromDiagnostic(const wxString& path, const LSP::Diagnostic& diagnostic)
{
    Problem problem;
    problem.path = path;
    problem.range = diagnostic.GetRange();
    problem.message = diagnostic.GetMessage();
    problem.source = diagnostic.GetSource();
    switch (diagnostic.GetSeverity()) {
    case LSP::DiagnosticSeverity::Error:
        problem.kind = Problem::Kind::ERROR_KIND;
        break;
    case LSP::DiagnosticSeverity::Warning:
        problem.kind = Problem::Kind::WARNING;
        break;
    default:
        problem.kind = Problem::Kind::HINT;
        break;
    }
    return problem;
}

auto SortKey(const Problem& problem)
{
    return std::tuple(problem.kind,
                      problem.path,
                      problem.GetLine(),
                      problem.range.GetStart().GetCharacter(),
                      problem.message,
                      problem.origin);
}
} // namespace

bool Problem::operator==(const Problem& other) const
{
    return kind == other.kind && origin == other.origin && path == other.path && range == other.range &&
           message == other.message && source == other.source;
}

void ProblemsModel::SetLive(const wxString& path, const std::vector<LSP::Diagnostic>& diagnostics)
{
    std::vector<Problem> problems;
    problems.reserve(diagnostics.size());
    for (const auto& diagnostic : diagnostics) {
        // clangd sends the notes of an error also as separate messages without a source. The error has their text
        if (diagnostic.GetSeverity() == LSP::DiagnosticSeverity::Information && diagnostic.GetSource().empty()) {
            continue;
        }
        problems.push_back(FromDiagnostic(path, diagnostic));
    }
    RemoveBuildDuplicates(problems);
    m_live[path] = std::move(problems);
}

void ProblemsModel::ClearLive(const wxString& path) { m_live.erase(path); }

void ProblemsModel::ClearLive() { m_live.clear(); }

void ProblemsModel::SetBuild(std::vector<Problem> problems)
{
    m_build = std::move(problems);
    for (const auto& [_, live] : m_live) {
        RemoveBuildDuplicates(live);
    }
}

void ProblemsModel::SetRun(std::vector<Problem> problems) { m_run = std::move(problems); }

void ProblemsModel::RemoveBuildDuplicates(const std::vector<Problem>& live)
{
    if (live.empty()) {
        return;
    }
    std::erase_if(m_build, [&live](const Problem& build) {
        return std::any_of(live.begin(), live.end(), [&build](const Problem& problem) {
            return problem.path == build.path && problem.GetLine() == build.GetLine() && problem.kind <= build.kind;
        });
    });
}

std::vector<Problem> ProblemsModel::GetProblems() const
{
    std::vector<Problem> problems = m_build;
    problems.insert(problems.end(), m_run.begin(), m_run.end());
    for (const auto& [_, live] : m_live) {
        problems.insert(problems.end(), live.begin(), live.end());
    }
    std::ranges::sort(problems, [](const Problem& a, const Problem& b) { return SortKey(a) < SortKey(b); });
    // An error in a header is printed once for each file that includes it
    const auto last = std::unique(problems.begin(), problems.end());
    problems.erase(last, problems.end());
    return problems;
}

wxString ProblemsModel::GetBuildMessage(const wxString& line)
{
    const wxString lower = line.Lower();
    for (const wxString marker : {" error:", " warning:"}) {
        const int where = lower.Find(marker);
        if (where != wxNOT_FOUND) {
            wxString message = line.Mid(where + marker.length());
            message.Trim().Trim(false);
            if (!message.empty()) {
                return message;
            }
        }
    }
    // An error of the linker has the names of its files first
    const int where = line.Find("undefined reference to");
    wxString message = where == wxNOT_FOUND ? line : line.Mid(where);
    message.Trim().Trim(false);
    return message;
}

bool ProblemsModel::IsBuildNote(const wxString& line)
{
    return line.Contains(": note: ") || line.StartsWith("In file included from") ||
           (line.StartsWith("make") && line.Contains("***"));
}
