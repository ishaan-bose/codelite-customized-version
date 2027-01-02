#include "Problems/ProblemTipWindow.hpp"

#include "Problems/ErrorText.hpp"
#include "Theme/clTheme.hpp"

#include <algorithm>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/display.h>
#include <wx/filename.h>
#include <wx/tokenzr.h>

wxDEFINE_EVENT(wxEVT_PROBLEM_TIP_GOTO, clCommandEvent);
wxDEFINE_EVENT(wxEVT_PROBLEM_TIP_FIX, clCommandEvent);

namespace
{
constexpr size_t kMaxFullLines = 25;

int Margin() { return clTheme::Scale(10); }
int TextWidth() { return clTheme::Scale(540); }

wxFont BoldFont()
{
    wxFont font = clTheme::UIFont();
    font.SetWeight(wxFONTWEIGHT_BOLD);
    return font;
}

/// Split a text into lines that fit in `width`
wxArrayString Wrap(wxDC& dc, const wxString& text, int width)
{
    wxArrayString lines;
    for (const wxString& paragraph : ::wxStringTokenize(text, "\n", wxTOKEN_RET_EMPTY_ALL)) {
        wxString line;
        wxString rest = paragraph;
        rest.Trim();
        while (!rest.empty()) {
            size_t end = rest.find(' ', 1);
            wxString word = end == wxString::npos ? rest : rest.Mid(0, end);
            if (dc.GetTextExtent(line + word).GetWidth() > width) {
                if (!line.empty()) {
                    lines.Add(line);
                    line.clear();
                    word.Trim(false);
                }
                // A word that is wider than the box, for example a long type name
                while (word.length() > 1 && dc.GetTextExtent(word).GetWidth() > width) {
                    size_t count = word.length() - 1;
                    while (count > 1 && dc.GetTextExtent(word.Left(count)).GetWidth() > width) {
                        --count;
                    }
                    lines.Add(word.Left(count));
                    word.erase(0, count);
                    rest.erase(0, count);
                }
            }
            line << word;
            rest = end == wxString::npos ? wxString() : rest.Mid(end);
        }
        lines.Add(line);
    }
    return lines;
}

wxString PlaceText(const ProblemPlace& place)
{
    return wxFileName(place.path).GetFullName() + "    " +
           wxString::FromUTF8(ErrorText::LineAndColumn(place.line, place.column));
}
} // namespace

ProblemTipWindow::ProblemTipWindow(wxWindow* parent, std::vector<ProblemCard> cards, bool has_fix)
    : CCBoxTipWindow(parent)
    , m_cards(std::move(cards))
    , m_hasFix(has_fix)
{
    Build();
    Resize();
    m_mainPanel->Bind(wxEVT_PAINT, &ProblemTipWindow::OnPaintTip, this);
    m_mainPanel->Bind(wxEVT_LEFT_UP, &ProblemTipWindow::OnLeftUp, this);
    m_mainPanel->Bind(wxEVT_MOTION, &ProblemTipWindow::OnMotion, this);
}

void ProblemTipWindow::AddText(const wxString& text, Style style, int gap, Action action, size_t card)
{
    wxClientDC dc(this);
    dc.SetFont(style == Style::PLACE || style == Style::START_HERE ? BoldFont() : clTheme::UIFont());
    for (const wxString& line : Wrap(dc, text, TextWidth())) {
        Row row;
        row.text = line;
        row.style = style;
        row.action = action;
        row.card = card;
        row.gap = gap;
        gap = 0;
        m_rows.push_back(std::move(row));
    }
}

void ProblemTipWindow::AddPlace(const ProblemPlace& place, const wxString& text, Style style, int gap)
{
    const size_t first = m_rows.size();
    AddText(text, style, gap, place.line > 0 ? Action::GOTO : Action::NONE);
    for (size_t i = first; i < m_rows.size(); ++i) {
        m_rows[i].place = place;
    }
}

void ProblemTipWindow::Build()
{
    m_rows.clear();
    const int small = clTheme::Scale(3);
    const int big = clTheme::Scale(10);
    for (size_t i = 0; i < m_cards.size(); ++i) {
        const ProblemCard& card = m_cards[i];
        const int card_gap = i == 0 ? 0 : clTheme::Scale(18);
        // The place, always first
        if (card.place.line > 0) {
            AddPlace(card.place, PlaceText(card.place), Style::PLACE, card_gap);
        }
        if (card.start_here) {
            AddText(card.note, Style::START_HERE, small);
        }
        AddText(card.message, card.is_error ? Style::ERROR_BAR : Style::WARNING_BAR, big);
        if (!card.start_here && !card.note.empty()) {
            AddText(card.note, Style::DIM, small);
        }
        if (!card.hint.empty()) {
            AddText(_("Try this: ") + card.hint, Style::HINT, big);
        }

        std::vector<const ProblemPlace*> library;
        int gap = big;
        for (const ProblemPlace& step : card.steps) {
            if (ErrorText::IsSystemFile(step.path.ToStdString(wxConvUTF8))) {
                library.push_back(&step);
                continue;
            }
            const bool same_file = step.path == card.place.path;
            wxString label = same_file ? wxString::Format(_("Line %d"), step.line)
                                       : wxString::Format("%s:%d", wxFileName(step.path).GetFullName(), step.line);
            wxString code = step.code;
            code.Trim().Trim(false);
            label << "    " << (code.empty() ? step.text : code);
            AddPlace(step, label, Style::LINK, gap);
            if (!code.empty() && !step.text.empty()) {
                AddText("        " + step.text, Style::DIM, 0);
            }
            gap = small;
        }
        if (!library.empty()) {
            const bool open = m_openSteps.count(i) > 0;
            AddText(
                wxString(open ? L"\u25BE " : L"\u25B8 ") +
                    wxString::Format(
                        wxPLURAL("%zu place inside the libraries", "%zu places inside the libraries", library.size()),
                        library.size()),
                Style::DIM,
                big,
                Action::STEPS,
                i);
            for (const ProblemPlace* step : library) {
                if (open) {
                    AddPlace(*step, "    " + PlaceText(*step) + "    " + step->text, Style::LINK, small);
                }
            }
        }
        if (!card.full.empty()) {
            const bool open = m_openFull.count(i) > 0;
            AddText(wxString(open ? L"\u25BE " : L"\u25B8 ") + _("Full compiler message"),
                    Style::DIM,
                    library.empty() ? big : small,
                    Action::FULL,
                    i);
            if (open) {
                wxArrayString lines = ::wxStringTokenize(card.full, "\n", wxTOKEN_STRTOK);
                if (lines.size() > kMaxFullLines) {
                    lines.resize(kMaxFullLines);
                    lines.Add("...");
                }
                AddText(wxJoin(lines, '\n', 0), Style::DIM, small);
            }
        }
    }
    if (m_hasFix) {
        AddText(_("Click here for a quick fix (Alt+Enter)"), Style::LINK, clTheme::Scale(14), Action::FIX);
    }
}

void ProblemTipWindow::Resize()
{
    wxClientDC dc(this);
    int width = 0;
    int y = Margin();
    for (Row& row : m_rows) {
        dc.SetFont(row.style == Style::PLACE || row.style == Style::START_HERE ? BoldFont() : clTheme::UIFont());
        const wxSize extent = dc.GetTextExtent(row.text.empty() ? wxString("Tp") : row.text);
        const int padding = row.style == Style::PLACE || row.style == Style::START_HERE ? clTheme::Scale(4) : 0;
        const bool bar = row.style == Style::ERROR_BAR || row.style == Style::WARNING_BAR;
        y += row.gap;
        row.rect = wxRect(Margin() + (bar ? clTheme::Scale(9) : 0), y, extent.x + 2 * padding, extent.y + padding);
        y += row.rect.height;
        width = std::max(width, row.rect.GetRight());
    }
    wxSize size{width + Margin(), y + Margin()};
    // The box does not get smaller: the mouse would be outside of it, and it would close
    size.IncTo(m_size);
    const wxRect screen = wxDisplay(this).GetClientArea();
    size.DecTo(screen.GetSize());
    m_size = size;

    wxRect rect{GetPosition(), size};
    SetSizeHints(size);
    SetSize(size);
    if (IsShown()) {
        rect.x = std::clamp(rect.x, screen.x, std::max(screen.x, screen.GetRight() + 1 - size.x));
        rect.y = std::clamp(rect.y, screen.y, std::max(screen.y, screen.GetBottom() + 1 - size.y));
        SetSize(rect);
    }
    Layout();
    m_mainPanel->Refresh();
}

void ProblemTipWindow::OnPaintTip(wxPaintEvent& event)
{
    wxUnusedVar(event);
    wxAutoBufferedPaintDC dc(m_mainPanel);
    const wxColour bg = clTheme::Get(clThemeColour::kPopupBg);
    dc.SetBackground(bg);
    dc.Clear();
    dc.SetPen(clTheme::Get(clThemeColour::kBorder));
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    dc.DrawRectangle(m_mainPanel->GetClientRect());

    const int radius = clTheme::Scale(3);
    const int padding = clTheme::Scale(4);
    for (const Row& row : m_rows) {
        const wxRect& r = row.rect;
        dc.SetFont(row.style == Style::PLACE || row.style == Style::START_HERE ? BoldFont() : clTheme::UIFont());
        wxColour colour = clTheme::Get(clThemeColour::kText);
        int x = r.x;
        int y = r.y;
        switch (row.style) {
        case Style::PLACE:
        case Style::START_HERE: {
            // The highlighted spot that the eye looks for
            const wxColour fill =
                clTheme::Get(row.style == Style::PLACE ? clThemeColour::kAccent : clThemeColour::kWarning);
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(fill);
            dc.DrawRoundedRectangle(r, radius);
            colour = clTheme::Readable(*wxWHITE, fill);
            x += padding;
            y += padding / 2;
            break;
        }
        case Style::ERROR_BAR:
        case Style::WARNING_BAR:
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(clTheme::Get(row.style == Style::ERROR_BAR ? clThemeColour::kError : clThemeColour::kWarning));
            dc.DrawRectangle(Margin(), r.y, clTheme::Scale(3), r.height);
            break;
        case Style::DIM:
            colour = clTheme::Get(clThemeColour::kDimText);
            break;
        case Style::LINK:
            colour = clTheme::Readable(clTheme::Get(clThemeColour::kLink), bg);
            break;
        case Style::HINT:
        case Style::TEXT:
            break;
        }
        dc.SetTextForeground(colour);
        dc.DrawText(row.text, x, y);
    }
}

const ProblemTipWindow::Row* ProblemTipWindow::RowAt(const wxPoint& pt) const
{
    for (const Row& row : m_rows) {
        // Forgiving: the whole line can be clicked
        if (row.action != Action::NONE && pt.y >= row.rect.y && pt.y <= row.rect.GetBottom()) {
            return &row;
        }
    }
    return nullptr;
}

void ProblemTipWindow::OnMotion(wxMouseEvent& event)
{
    event.Skip();
    m_mainPanel->SetCursor(RowAt(event.GetPosition()) ? wxCursor(wxCURSOR_HAND) : wxNullCursor);
}

void ProblemTipWindow::OnLeftUp(wxMouseEvent& event)
{
    const Row* row = RowAt(event.GetPosition());
    if (!row) {
        return;
    }
    switch (row->action) {
    case Action::GOTO: {
        clCommandEvent goto_event{wxEVT_PROBLEM_TIP_GOTO};
        goto_event.SetFileName(row->place.path);
        goto_event.SetLineNumber(row->place.line - 1);
        goto_event.SetInt(std::max(row->place.column - 1, 0));
        GetParent()->GetEventHandler()->AddPendingEvent(goto_event);
        break;
    }
    case Action::FIX: {
        clCommandEvent fix_event{wxEVT_PROBLEM_TIP_FIX};
        GetParent()->GetEventHandler()->AddPendingEvent(fix_event);
        break;
    }
    case Action::STEPS:
    case Action::FULL: {
        auto& open = row->action == Action::STEPS ? m_openSteps : m_openFull;
        const size_t card = row->card;
        if (!open.erase(card)) {
            open.insert(card);
        }
        Build();
        Resize();
        break;
    }
    case Action::NONE:
        break;
    }
}
