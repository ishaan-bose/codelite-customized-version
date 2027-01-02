#pragma once

#include "LSP/basic_types.h"
#include "codelite_exports.h"

#include <map>
#include <vector>
#include <wx/string.h>

/// An error, a warning or a hint, for the "Problems" tab
struct WXDLLIMPEXP_SDK Problem {
    enum class Kind { ERROR_KIND, WARNING, HINT };
    enum class Origin { LIVE, BUILD, RUN, CHECK };

    Kind kind = Kind::ERROR_KIND;
    Origin origin = Origin::LIVE;
    wxString path;
    LSP::Range range; // the first line is 0. A line of -1 means that it is not known
    wxString message;
    wxString source; // who found it, for example "clang-tidy"
    wxString hint;   // "Try this"
    wxString note;   // "Start here", "Follows from line 4"

    // Linker errors: where to look when the linker gives no place, and a library that can be added
    wxString symbol;
    wxString class_name;
    wxString library;
    /// the tool named a line, but no column
    bool no_column{false};

    // Only for the errors of a build. The plugins may need them to find the file
    wxString build_dir;
    wxString project;

    int GetLine() const { return range.GetStart().GetLine(); }
    bool operator==(const Problem& other) const;
};

/// All the problems: the ones that the language servers report while the user types, the ones of the last build and the
/// ones of the last program that ran
class WXDLLIMPEXP_SDK ProblemsModel
{
public:
    /// Replace the live problems of a file
    void SetLive(const wxString& path, const std::vector<LSP::Diagnostic>& diagnostics);
    /// The file has no live problems any more: the user fixed them
    void ClearLive(const wxString& path);
    /// The live problems are not known any more. The problems of the build that they replaced come back
    void ForgetLive(const wxString& path);
    void ForgetLive();
    void SetBuild(std::vector<Problem> problems);
    void SetRun(std::vector<Problem> problems);
    /// The problems of "Check My Code"
    void SetCheck(std::vector<Problem> problems);

    /// The problems, without duplicates: the errors first, then sorted by file and by line
    std::vector<Problem> GetProblems() const;

    /// The text of a compiler message: "a.cpp:1:2: error: no x" -> "no x"
    static wxString GetBuildMessage(const wxString& line);
    /// The build log also marks lines that only explain an error, or that say that `make` stopped
    static bool IsBuildNote(const wxString& line);

private:
    /// A live problem replaces the problem of the build on the same line. It goes away when the user fixes the code,
    /// and it comes back as a problem of the build when the file is closed
    void ReplaceBuildProblems(const wxString& path, const std::vector<Problem>& live);

    std::map<wxString, std::vector<Problem>> m_live; // by path
    std::vector<Problem> m_build;
    std::map<wxString, std::vector<Problem>> m_replaced; // the problems of the build that have a live one, by path
    std::vector<Problem> m_run;
    std::vector<Problem> m_check;
};
