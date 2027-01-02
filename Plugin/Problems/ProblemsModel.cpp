#include "Problems/ProblemsModel.hpp"

#include "Problems/ErrorText.hpp"

#include <algorithm>
#include <iterator>
#include <tuple>

namespace
{
Problem FromDiagnostic(const wxString& path, const LSP::Diagnostic& diagnostic)
{
    Problem problem;
    problem.path = path;
    problem.range = diagnostic.GetRange();
    const std::string message = diagnostic.GetMessage().ToStdString(wxConvUTF8);
    problem.message = wxString::FromUTF8(ErrorText::CleanMessage(message));
    problem.hint = wxString::FromUTF8(
        ErrorText::PlainHint(diagnostic.GetCode().ToStdString(wxConvUTF8), message, std::string()));
    problem.note = diagnostic.GetNote();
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
           message == other.message && source == other.source && hint == other.hint &&
           note == other.note;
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
    ReplaceBuildProblems(path, problems);
    m_live[path] = std::move(problems);
}

void ProblemsModel::ClearLive(const wxString& path)
{
    m_live.erase(path);
    m_replaced.erase(path);
}

void ProblemsModel::ForgetLive(const wxString& path)
{
    m_live.erase(path);
    if (auto iter = m_replaced.find(path); iter != m_replaced.end()) {
        m_build.insert(m_build.end(), iter->second.begin(), iter->second.end());
        m_replaced.erase(iter);
    }
}

void ProblemsModel::ForgetLive()
{
    m_live.clear();
    for (const auto& [_, problems] : m_replaced) {
        m_build.insert(m_build.end(), problems.begin(), problems.end());
    }
    m_replaced.clear();
}

void ProblemsModel::SetBuild(std::vector<Problem> problems)
{
    m_build = std::move(problems);
    m_replaced.clear();
    for (const auto& [path, live] : m_live) {
        ReplaceBuildProblems(path, live);
    }
}

void ProblemsModel::SetRun(std::vector<Problem> problems) { m_run = std::move(problems); }

void ProblemsModel::SetCheck(std::vector<Problem> problems) { m_check = std::move(problems); }

void ProblemsModel::ReplaceBuildProblems(const wxString& path, const std::vector<Problem>& live)
{
    auto has_live_problem = [&live](const Problem& build) {
        return std::ranges::any_of(live, [&build](const Problem& problem) {
            return problem.path == build.path && problem.GetLine() == build.GetLine() && problem.kind <= build.kind;
        });
    };
    auto& replaced = m_replaced[path];
    // The user fixed these
    std::erase_if(replaced, [&](const Problem& build) { return !has_live_problem(build); });
    std::ranges::copy_if(m_build, std::back_inserter(replaced), has_live_problem);
    std::erase_if(m_build, has_live_problem);
}

std::vector<Problem> ProblemsModel::GetProblems() const
{
    std::vector<Problem> problems = m_build;
    problems.insert(problems.end(), m_run.begin(), m_run.end());
    problems.insert(problems.end(), m_check.begin(), m_check.end());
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
