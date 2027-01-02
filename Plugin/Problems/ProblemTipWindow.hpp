#pragma once

#include "Problems/ProblemCard.hpp"
#include "cc_box_tip_window.h"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <set>
#include <vector>
#include <wx/string.h>

/// A click on a place of the hover box: GetFileName(), GetLineNumber() (from 0) and GetInt() (the column, from 0).
/// Queued to the parent of the box
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_PROBLEM_TIP_GOTO, clCommandEvent);
/// A click on "quick fix". Queued to the parent of the box
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_PROBLEM_TIP_FIX, clCommandEvent);

/// The hover box of errors and warnings. The place comes first, highlighted and clickable, then the message with room
/// around it. Long parts are closed until the user opens them
class WXDLLIMPEXP_SDK ProblemTipWindow : public CCBoxTipWindow
{
public:
    ProblemTipWindow(wxWindow* parent, std::vector<ProblemCard> cards, bool has_fix);
    ~ProblemTipWindow() override = default;

private:
    enum class Action { NONE, GOTO, STEPS, FULL, FIX };
    enum class Style { TEXT, DIM, PLACE, LINK, HINT, START_HERE, ERROR_BAR, WARNING_BAR };
    struct Row {
        wxString text;
        Style style = Style::TEXT;
        Action action = Action::NONE;
        ProblemPlace place;
        size_t card = 0;
        int gap = 0; // space above
        wxRect rect;
    };

    void Build();
    void AddText(const wxString& text, Style style, int gap, Action action = Action::NONE, size_t card = 0);
    void AddPlace(const ProblemPlace& place, const wxString& text, Style style, int gap);
    void Resize();
    const Row* RowAt(const wxPoint& pt) const;

    void OnPaintTip(wxPaintEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    void OnMotion(wxMouseEvent& event);

    std::vector<ProblemCard> m_cards;
    bool m_hasFix = false;
    std::vector<Row> m_rows;
    std::set<size_t> m_openSteps;
    std::set<size_t> m_openFull;
    wxSize m_size;
};
