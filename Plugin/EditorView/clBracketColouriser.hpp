#pragma once

#include "codelite_exports.h"

#include <string>
#include <vector>
#include <wx/event.h>
#include <wx/stc/stc.h>

/// Draws matching brackets in the same colour, a different colour for each nesting level.
///
/// The colours are drawn with indicators, so the lexer and its styles are not changed. Only the visible lines are
/// coloured. Brackets in comments, strings and preprocessor lines are ignored.
class WXDLLIMPEXP_SDK clBracketColouriser : public wxEvtHandler
{
public:
    explicit clBracketColouriser(wxStyledTextCtrl* ctrl);
    ~clBracketColouriser() override;

    void SetEnabled(bool enabled);

    /// The lexer or the theme was changed: select the colours again, and refresh
    void UpdateStyles();

private:
    void OnModified(wxStyledTextEvent& event);
    void OnUpdateUI(wxStyledTextEvent& event);
    void Refresh();
    void Clear(int start_pos, int end_pos);
    bool IsBracketStyle(int style) const;

    wxStyledTextCtrl* m_ctrl = nullptr;
    bool m_enabled = false;
    /// The styles that the current lexer uses for brackets in the code
    std::vector<int> m_bracketStyles;
    /// m_lineStates[N] holds the brackets that are open at the start of line N. The lines after the end of the vector
    /// were not scanned yet, or they changed since the last scan
    std::vector<std::string> m_lineStates{std::string{}};
    /// The lines that are coloured now
    int m_firstLine = wxNOT_FOUND;
    int m_lastLine = wxNOT_FOUND;
    bool m_dirty = true;
};
