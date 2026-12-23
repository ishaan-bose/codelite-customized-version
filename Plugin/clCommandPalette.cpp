#include "clCommandPalette.hpp"

#include "CommandMatcher.hpp"
#include "Theme/clTheme.hpp"
#include "cl_command_event.h"
#include "codelite_events.h"
#include "event_notifier.h"

#include <algorithm>
#include <wx/dcbuffer.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>
#include <wx/vlbox.h>

namespace
{
constexpr int kWidth = 600;
constexpr int kMaxRows = 12;
} // namespace

/// The list draws its rows itself: the name, where the command is (dimmed), and the shortcut at the right
class clCommandPaletteList : public wxVListBox
{
public:
    clCommandPaletteList(wxWindow* parent, const clCommandPalette::Entries_t& entries)
        : wxVListBox(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
        , m_entries(entries)
    {
        SetBackgroundColour(clTheme::Get(clThemeColour::kPopupBg));
        Bind(wxEVT_MOTION, &clCommandPaletteList::OnMotion, this);
        Bind(wxEVT_LEAVE_WINDOW, &clCommandPaletteList::OnLeave, this);
    }

    void SetRows(std::vector<size_t> rows)
    {
        m_rows = std::move(rows);
        m_hovered = wxNOT_FOUND;
        SetItemCount(m_rows.size());
        if (!m_rows.empty()) {
            SetSelection(0);
        }
        Refresh();
    }

    const clCommandPalette::Entry* GetSelectedEntry() const
    {
        const int selection = GetSelection();
        return selection == wxNOT_FOUND ? nullptr : &m_entries[m_rows[selection]];
    }

    int GetRowHeight() const { return GetCharHeight() + clTheme::Get(clThemeSize::kPadding) + clTheme::Scale(2); }

protected:
    wxCoord OnMeasureItem(size_t WXUNUSED(row)) const override { return GetRowHeight(); }

    void OnDrawBackground(wxDC& dc, const wxRect& rect, size_t row) const override
    {
        clThemeColour colour = clThemeColour::kPopupBg;
        if (IsSelected(row)) {
            colour = clThemeColour::kSelectionBg;
        } else if (static_cast<int>(row) == m_hovered) {
            colour = clThemeColour::kHoverBg;
        }
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(clTheme::Get(colour));
        dc.DrawRectangle(rect);
    }

    void OnDrawItem(wxDC& dc, const wxRect& rect, size_t row) const override
    {
        const clCommandPalette::Entry& entry = m_entries[m_rows[row]];
        const int padding = clTheme::Get(clThemeSize::kPadding);
        const wxColour dim_text = clTheme::Get(clThemeColour::kDimText);
        const wxColour text_colour =
            !entry.is_enabled ? dim_text
                              : clTheme::Get(IsSelected(row) ? clThemeColour::kSelectionText : clThemeColour::kText);
        const wxColour dim_colour = IsSelected(row) ? text_colour : dim_text;
        dc.SetFont(GetFont());

        const auto draw = [&](const wxString& text, int x, const wxColour& colour) {
            dc.SetTextForeground(colour);
            dc.DrawText(text, x, rect.y + (rect.height - dc.GetCharHeight()) / 2);
        };

        // From the right: the shortcut
        int right = rect.GetRight() - padding;
        wxString shortcut = entry.entry.GetKeyboardShortcut();
        if (shortcut.empty() && entry.is_recent) {
            shortcut = _("recently used");
        }
        if (!shortcut.empty()) {
            right -= dc.GetTextExtent(shortcut).x;
            draw(shortcut, right, dim_colour);
            right -= 2 * padding;
        }

        // From the left: a check mark for a command that is switched on, the name, and the path in the room that is
        // left
        int x = rect.x + padding;
        const wxString check_mark = wxString::FromUTF8("\xE2\x9C\x93");
        if (entry.entry.IsCheckable() && entry.entry.IsChecked()) {
            draw(check_mark, x, text_colour);
        }
        x += dc.GetTextExtent(check_mark).x + padding;
        const wxString name = wxControl::Ellipsize(entry.name, dc, wxELLIPSIZE_END, std::max(1, right - x));
        draw(name, x, text_colour);
        x += dc.GetTextExtent(name).x + padding;
        if (!entry.path.empty() && right - x > clTheme::Scale(40)) {
            draw(wxControl::Ellipsize(entry.path, dc, wxELLIPSIZE_MIDDLE, right - x), x, dim_colour);
        }
    }

private:
    void OnMotion(wxMouseEvent& event)
    {
        event.Skip();
        SetHovered(VirtualHitTest(event.GetY()));
    }

    void OnLeave(wxMouseEvent& event)
    {
        event.Skip();
        SetHovered(wxNOT_FOUND);
    }

    void SetHovered(int row)
    {
        if (row != m_hovered) {
            m_hovered = row;
            Refresh();
        }
    }

    const clCommandPalette::Entries_t& m_entries;
    std::vector<size_t> m_rows;
    int m_hovered = wxNOT_FOUND;
};

clCommandPalette* clCommandPalette::m_instance = nullptr;

void clCommandPalette::ShowPalette(wxWindow* parent, Entries_t entries)
{
    if (m_instance) {
        // The shortcut was pressed again
        m_instance->Dismiss();
        return;
    }
    m_instance = new clCommandPalette(parent, std::move(entries));
    m_instance->Show();
    m_instance->Raise();
    m_instance->m_filter->SetFocus();
}

clCommandPalette::clCommandPalette(wxWindow* parent, Entries_t entries)
    : m_entries(std::move(entries))
    , m_oldFocus(wxWindow::FindFocus())
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    wxDialog::Create(parent,
                     wxID_ANY,
                     _("Command Palette"),
                     wxDefaultPosition,
                     wxDefaultSize,
                     wxBORDER_NONE | wxFRAME_NO_TASKBAR | wxFRAME_FLOAT_ON_PARENT | wxWANTS_CHARS);

    const int gap = clTheme::Get(clThemeSize::kPadding);
    m_filter = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
    m_filter->SetHint(_("Type the name of a command or a setting"));
    m_list = new clCommandPaletteList(this, m_entries);

    auto sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(m_filter, 0, wxEXPAND | wxALL, gap);
    sizer->Add(m_list, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, clTheme::Scale(1));
    SetSizer(sizer);

    ApplyFilter();

    Bind(wxEVT_PAINT, &clCommandPalette::OnPaint, this);
    Bind(wxEVT_CHAR_HOOK, &clCommandPalette::OnCharHook, this);
    Bind(wxEVT_ACTIVATE, &clCommandPalette::OnActivate, this);
    m_filter->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { ApplyFilter(); });
    m_filter->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { RunSelected(); });
    // One click is enough: run the command when the button is released on a row
    m_list->Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& event) {
        event.Skip();
        const int row = m_list->VirtualHitTest(event.GetY());
        if (row != wxNOT_FOUND && row == m_list->GetSelection()) {
            CallAfter(&clCommandPalette::RunSelected);
        }
    });
}

clCommandPalette::~clCommandPalette()
{
    if (m_instance == this) {
        m_instance = nullptr;
    }
}

void clCommandPalette::Place()
{
    const wxRect parent = GetParent()->GetScreenRect();
    const int width = std::min(clTheme::Scale(kWidth), parent.width * 9 / 10);
    // Not higher than its list
    const int rows = std::clamp(static_cast<int>(m_list->GetItemCount()), 1, kMaxRows);
    const int rows_height = rows * m_list->GetRowHeight();
    const int height =
        std::min(m_filter->GetBestSize().y + 2 * clTheme::Get(clThemeSize::kPadding) + rows_height + clTheme::Scale(1),
                 parent.height * 8 / 10);
    const wxPoint client = GetParent()->ClientToScreen(wxPoint{0, 0});
    SetSize(parent.x + (parent.width - width) / 2, client.y + clTheme::Get(clThemeSize::kPadding), width, height);
}

void clCommandPalette::ApplyFilter()
{
    const wxString query = m_filter->GetValue();
    std::vector<std::pair<int, size_t>> matches;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const Entry& entry = m_entries[i];
        const auto score = CommandMatcher::Match(query, entry.name, entry.path, entry.aliases);
        if (score) {
            // Between two equal matches, one that the user ran before wins
            matches.emplace_back(*score + (entry.is_recent && *score > 0 ? 20 : 0), i);
        }
    }
    std::stable_sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) { return a.first > b.first; });

    std::vector<size_t> rows;
    rows.reserve(matches.size());
    for (const auto& match : matches) {
        rows.push_back(match.second);
    }
    m_list->SetRows(std::move(rows));
    Place();
}

void clCommandPalette::MoveSelection(int step)
{
    const int count = static_cast<int>(m_list->GetItemCount());
    if (count == 0) {
        return;
    }
    int row = m_list->GetSelection() + step;
    if (step == 1 || step == -1) {
        row = (row + count) % count;
    }
    m_list->SetSelection(std::clamp(row, 0, count - 1));
}

void clCommandPalette::RunSelected()
{
    const Entry* selected = m_list->GetSelectedEntry();
    if (!selected || m_isClosing) {
        return;
    }

    clGotoEvent event(wxEVT_GOTO_ANYTHING_SELECTED);
    event.SetEntry(selected->entry);
    // The command can depend on the focus, so give it back first
    Dismiss();
    EventNotifier::Get()->AddPendingEvent(event);
}

void clCommandPalette::Dismiss()
{
    if (m_isClosing) {
        return;
    }
    m_isClosing = true;
    m_instance = nullptr;
    Hide();
    if (m_oldFocus) {
        m_oldFocus->SetFocus();
    }
    Destroy();
}

void clCommandPalette::OnCharHook(wxKeyEvent& event)
{
    switch (event.GetKeyCode()) {
    case WXK_ESCAPE:
        Dismiss();
        break;
    case WXK_DOWN:
        MoveSelection(1);
        break;
    case WXK_UP:
        MoveSelection(-1);
        break;
    case WXK_PAGEDOWN:
        MoveSelection(kMaxRows - 1);
        break;
    case WXK_PAGEUP:
        MoveSelection(1 - kMaxRows);
        break;
    case WXK_TAB:
        // The focus stays in the text field
        break;
    default:
        event.Skip();
        break;
    }
}

void clCommandPalette::OnActivate(wxActivateEvent& event)
{
    event.Skip();
    if (event.GetActive()) {
        m_wasActive = true;
    } else if (m_wasActive && !m_isClosing) {
        // The user clicked somewhere else: the focus belongs there
        m_oldFocus = nullptr;
        CallAfter(&clCommandPalette::Dismiss);
    }
}

void clCommandPalette::OnPaint(wxPaintEvent& WXUNUSED(event))
{
    wxAutoBufferedPaintDC dc(this);
    dc.SetPen(clTheme::Get(clThemeColour::kInputBorder));
    dc.SetBrush(clTheme::Get(clThemeColour::kPopupBg));
    dc.DrawRectangle(GetClientRect());
}
