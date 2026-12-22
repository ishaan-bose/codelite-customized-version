#include "clBracketColouriser.hpp"

#include "BracketScanner.hpp"
#include "drawingutils.h"

#include <algorithm>

namespace
{
// Indicators 0-7 belong to the lexers, 1-6, 10, 11, 13, 20 and 21 are used by CodeLite
constexpr int kFirstIndicator = 22;
constexpr int kLevelsCount = 3;
constexpr int kUnexpectedIndicator = kFirstIndicator + kLevelsCount;
// Colour a few more lines above and below the visible lines, so a small scroll has nothing to do
constexpr int kExtraLines = 50;
// Do not slow down the editor with huge generated files
constexpr int kMaxDocumentLength = 5 * 1024 * 1024;

std::vector<int> GetBracketStyles(int lexer)
{
    switch (lexer) {
    case wxSTC_LEX_CPP: // Also Java, JavaScript, C#, Go...
        return {wxSTC_C_OPERATOR};
    case wxSTC_LEX_PYTHON:
        return {wxSTC_P_OPERATOR};
    case wxSTC_LEX_RUST:
        return {wxSTC_RUST_OPERATOR};
    case wxSTC_LEX_LUA:
        return {wxSTC_LUA_OPERATOR};
    case wxSTC_LEX_BASH:
        return {wxSTC_SH_OPERATOR};
    case wxSTC_LEX_JSON:
        return {wxSTC_JSON_OPERATOR};
    case wxSTC_LEX_CSS:
        return {wxSTC_CSS_OPERATOR};
    case wxSTC_LEX_PERL:
        return {wxSTC_PL_OPERATOR};
    case wxSTC_LEX_RUBY:
        return {wxSTC_RB_OPERATOR};
    case wxSTC_LEX_SQL:
        return {wxSTC_SQL_OPERATOR};
    case wxSTC_LEX_HTML: // Also PHP
        return {wxSTC_HPHP_OPERATOR, wxSTC_HJ_SYMBOLS};
    default:
        return {};
    }
}
} // namespace

clBracketColouriser::clBracketColouriser(wxStyledTextCtrl* ctrl)
    : m_ctrl(ctrl)
{
    m_ctrl->Bind(wxEVT_STC_MODIFIED, &clBracketColouriser::OnModified, this);
    m_ctrl->Bind(wxEVT_STC_UPDATEUI, &clBracketColouriser::OnUpdateUI, this);
}

clBracketColouriser::~clBracketColouriser()
{
    m_ctrl->Unbind(wxEVT_STC_MODIFIED, &clBracketColouriser::OnModified, this);
    m_ctrl->Unbind(wxEVT_STC_UPDATEUI, &clBracketColouriser::OnUpdateUI, this);
}

void clBracketColouriser::SetEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (m_enabled) {
        UpdateStyles();
    } else {
        Clear(0, m_ctrl->GetLength());
    }
}

void clBracketColouriser::UpdateStyles()
{
    if (!m_enabled) {
        return;
    }

    const bool is_dark = DrawingUtils::IsDark(m_ctrl->StyleGetBackground(wxSTC_STYLE_DEFAULT));
    const std::vector<wxColour> colours =
        is_dark ? std::vector<wxColour>{wxColour("#FFD700"), wxColour("#DA70D6"), wxColour("#4FB4FF")}
                : std::vector<wxColour>{wxColour("#0431FA"), wxColour("#2A7D2A"), wxColour("#7B3814")};
    for (int i = 0; i < kLevelsCount; ++i) {
        m_ctrl->IndicatorSetStyle(kFirstIndicator + i, wxSTC_INDIC_TEXTFORE);
        m_ctrl->IndicatorSetForeground(kFirstIndicator + i, colours[i]);
    }
    m_ctrl->IndicatorSetStyle(kUnexpectedIndicator, wxSTC_INDIC_TEXTFORE);
    m_ctrl->IndicatorSetForeground(kUnexpectedIndicator, is_dark ? wxColour("#FF5555") : wxColour("#D00000"));

    m_bracketStyles = GetBracketStyles(m_ctrl->GetLexer());
    Clear(0, m_ctrl->GetLength());
    m_lineStates.resize(1);
    m_dirty = true;
    Refresh();
}

void clBracketColouriser::OnModified(wxStyledTextEvent& event)
{
    event.Skip();
    constexpr int kFlags = wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT | wxSTC_MOD_CHANGESTYLE;
    if (!m_enabled || (event.GetModificationType() & kFlags) == 0) {
        return;
    }

    // The state at the start of the changed line is still correct
    const int line = std::max(0, m_ctrl->LineFromPosition(event.GetPosition()));
    if (m_lineStates.size() > static_cast<size_t>(line) + 1) {
        m_lineStates.resize(line + 1);
    }
    if (line <= m_lastLine) {
        m_dirty = true;
    }
}

void clBracketColouriser::OnUpdateUI(wxStyledTextEvent& event)
{
    event.Skip();
    Refresh();
}

bool clBracketColouriser::IsBracketStyle(int style) const
{
    return std::find(m_bracketStyles.begin(), m_bracketStyles.end(), style) != m_bracketStyles.end();
}

void clBracketColouriser::Clear(int start_pos, int end_pos)
{
    const int current = m_ctrl->GetIndicatorCurrent();
    for (int i = kFirstIndicator; i <= kUnexpectedIndicator; ++i) {
        m_ctrl->SetIndicatorCurrent(i);
        m_ctrl->IndicatorClearRange(start_pos, end_pos - start_pos);
    }
    m_ctrl->SetIndicatorCurrent(current);
}

void clBracketColouriser::Refresh()
{
    if (!m_enabled || m_bracketStyles.empty() || m_ctrl->GetLength() > kMaxDocumentLength) {
        return;
    }

    const int last_doc_line = m_ctrl->GetLineCount() - 1;
    const int first_row = m_ctrl->GetFirstVisibleLine();
    const int first_visible = m_ctrl->DocLineFromVisible(first_row);
    const int last_visible =
        std::min(last_doc_line, m_ctrl->DocLineFromVisible(first_row + m_ctrl->LinesOnScreen() + 1));
    if (!m_dirty && first_visible >= m_firstLine && last_visible <= m_lastLine) {
        return;
    }

    const int first_line = std::max(0, first_visible - kExtraLines);
    const int last_line = std::min(last_doc_line, last_visible + kExtraLines);
    auto line_start = [this, last_doc_line](int line) {
        return line > last_doc_line ? m_ctrl->GetLength() : m_ctrl->PositionFromLine(line);
    };

    // We need the styles: the lexer may not have reached these lines yet. This can call OnModified()
    const int end_pos = line_start(last_line + 1);
    if (m_ctrl->GetEndStyled() < end_pos) {
        m_ctrl->Colourise(m_ctrl->PositionFromLine(m_ctrl->LineFromPosition(m_ctrl->GetEndStyled())), end_pos);
    }

    const int scan_line = std::min(first_line, static_cast<int>(m_lineStates.size()) - 1);
    const int scan_pos = line_start(scan_line);
    const wxMemoryBuffer buffer = m_ctrl->GetStyledText(scan_pos, end_pos);
    const char* data = static_cast<const char*>(buffer.GetData());
    const int cells = std::min<int>(end_pos - scan_pos, buffer.GetDataLen() / 2);

    struct Bracket {
        int pos;
        int indicator;
    };
    std::vector<Bracket> brackets;
    BracketScanner scanner{m_lineStates[scan_line]};
    for (int line = scan_line; line <= last_line; ++line) {
        if (static_cast<size_t>(line) == m_lineStates.size()) {
            m_lineStates.push_back(scanner.GetState());
        }
        const int line_end = std::min(cells, line_start(line + 1) - scan_pos);
        for (int i = line_start(line) - scan_pos; i < line_end; ++i) {
            const char ch = data[i * 2];
            if (!BracketScanner::IsBracket(ch) || !IsBracketStyle(static_cast<unsigned char>(data[i * 2 + 1]))) {
                continue;
            }
            const int level = scanner.Next(ch);
            if (line >= first_line) {
                brackets.push_back({scan_pos + i,
                                    level == BracketScanner::kUnexpected ? kUnexpectedIndicator
                                                                         : kFirstIndicator + level % kLevelsCount});
            }
        }
    }

    // Changing the indicators sends another wxEVT_STC_UPDATEUI: there is nothing to do when it arrives
    m_firstLine = first_line;
    m_lastLine = last_line;
    m_dirty = false;

    const int current = m_ctrl->GetIndicatorCurrent();
    Clear(line_start(first_line), end_pos);
    for (const auto& bracket : brackets) {
        m_ctrl->SetIndicatorCurrent(bracket.indicator);
        m_ctrl->IndicatorFillRange(bracket.pos, 1);
    }
    m_ctrl->SetIndicatorCurrent(current);
}
