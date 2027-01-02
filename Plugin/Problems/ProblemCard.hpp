#pragma once

#include "codelite_exports.h"

#include <vector>
#include <wx/string.h>

/// A place in a file that a problem names
struct WXDLLIMPEXP_SDK ProblemPlace {
    wxString path;
    int line = 0;   // the first line is 1. 0: not known
    int column = 0; // the first column is 1. 0: not known
    wxString text;  // what the compiler says about it
    wxString code;  // the line of the file
};

/// One problem, as the hover box shows it
struct WXDLLIMPEXP_SDK ProblemCard {
    bool is_error = true;
    ProblemPlace place;
    wxString message;
    wxString hint; // "Try this"
    wxString note; // "Start here", "Follows from line 4"
    bool start_here = false;
    std::vector<ProblemPlace> steps;
    wxString full; // the whole message of the compiler
};
