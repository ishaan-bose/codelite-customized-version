#include "clPropertiesPage.hpp"

#include "ColoursAndFontsManager.h"
#include "EditDlg.h"
#include "Theme/clTheme.hpp"
#include "codelite_events.h"
#include "event_notifier.h"
#include "fileextmanager.h"
#include "globals.h"
#include "macros.h"

#include <algorithm>
#include <wx/app.h>
#include <wx/colordlg.h>
#include <wx/dcbuffer.h>
#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/scrolwin.h>
#include <wx/settings.h>
#include <wx/textctrl.h>
#include <wx/tokenzr.h>

wxDEFINE_EVENT(wxEVT_PROPERTIES_PAGE_MODIFIED, clPropertiesPageEvent);
wxDEFINE_EVENT(wxEVT_PROPERTIES_PAGE_SAVED, clPropertiesPageEvent);
wxDEFINE_EVENT(wxEVT_PROPERTIES_PAGE_ACTION_BUTTON, clPropertiesPageEvent);

/// The data of a line
struct clPropertiesCell {
    LineKind kind = LineKind::UNKNOWN;
    bool additional = false;
    wxString header;      // the header above the group of this row
    wxString label;       // the name of the property
    wxString description; // one or two sentences below the name
    wxString keywords;    // only used by the search
    wxString text;        // the displayed value (also the current selection of a choice)
    wxColour colour;      // for LineKind::COLOUR
    long min = -10000;    // for LineKind::INTEGER
    long max = 10000;
    bool checked = false;
    bool hidden = false; // does not match the search

    /// Text that can also be changed in a large window, with the "..." part of the field
    bool HasMoreButton() const
    {
        return kind == LineKind::TEXT_EDIT || kind == LineKind::FILE_PICKER || kind == LineKind::DIR_PICKER ||
               kind == LineKind::LANGUAGE_PICKER;
    }
};

namespace
{
constexpr int kFirstChoiceId = wxID_HIGHEST + 1;

/// Split a text into lines that are not wider than `width`
std::vector<wxString> WrapText(wxDC& dc, const wxString& text, int width)
{
    std::vector<wxString> lines;
    wxString line;
    for (const wxString& word : wxStringTokenize(text, " ", wxTOKEN_RET_EMPTY)) {
        const wxString longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && dc.GetTextExtent(longer).x > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = longer;
        }
    }
    if (!line.empty() || lines.empty()) {
        lines.push_back(line);
    }
    return lines;
}
} // namespace

/// Draws the rows and finds the row below the mouse
class clPropertiesView : public wxScrolledCanvas
{
public:
    explicit clPropertiesView(clPropertiesPage* page)
        : m_page{page}
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Create(page, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL | wxWANTS_CHARS | wxBORDER_NONE);
        Bind(wxEVT_PAINT, &clPropertiesView::OnPaint, this);
        Bind(wxEVT_SIZE, &clPropertiesView::OnSize, this);
        Bind(wxEVT_MOTION, &clPropertiesView::OnMotion, this);
        Bind(wxEVT_LEAVE_WINDOW, &clPropertiesView::OnLeave, this);
        Bind(wxEVT_LEFT_DOWN, &clPropertiesView::OnLeftDown, this);
        // The second click of two quick clicks
        Bind(wxEVT_LEFT_DCLICK, &clPropertiesView::OnLeftDown, this);
        Bind(wxEVT_LEFT_UP, &clPropertiesView::OnLeftUp, this);
        Bind(wxEVT_KEY_DOWN, &clPropertiesView::OnKeyDown, this);
        Bind(wxEVT_SET_FOCUS, &clPropertiesView::OnFocus, this);
        Bind(wxEVT_KILL_FOCUS, &clPropertiesView::OnFocus, this);
    }

    /// Not a fixed minimum size: this one follows the zoom
    wxSize DoGetBestClientSize() const override { return {clTheme::Scale(360), clTheme::Scale(200)}; }

    /// Compute the position of all the rows again
    void Rebuild()
    {
        CancelEdit();
        m_items.clear();
        const auto size = GetClientSize();
        if (size.x <= 0) {
            return;
        }

        wxClientDC dc(this);
        const int padding = clTheme::Get(clThemeSize::kPadding);
        const int row_padding = padding + clTheme::Get(clThemeSize::kRow) / 4;
        const int margin = 2 * padding;
        const int control_width =
            std::clamp((size.x - 2 * margin) * 2 / 5, clTheme::Scale(120), std::max(clTheme::Scale(300), 1));
        const int control_x = size.x - margin - control_width;
        const int label_width = std::max(control_x - margin - 2 * padding, clTheme::Scale(80));
        const int control_height = GetControlHeight(dc);

        int y = padding;
        auto add_rows = [&](bool additional) {
            wxString header;
            for (size_t line = 0; line < m_page->m_cells.size(); ++line) {
                const clPropertiesCell& cell = *m_page->m_cells[line];
                if (cell.additional != additional || cell.hidden) {
                    continue;
                }
                if (cell.header != header) {
                    header = cell.header;
                    if (!header.empty()) {
                        y += m_items.empty() ? 0 : 2 * padding;
                        dc.SetFont(GetHeaderFont());
                        Item item;
                        item.kind = ItemKind::kHeader;
                        item.label = WrapText(dc, header, size.x - 2 * margin);
                        item.rect = wxRect(margin,
                                           y,
                                           size.x - 2 * margin,
                                           static_cast<int>(item.label.size()) * dc.GetCharHeight() + padding);
                        y += item.rect.height;
                        m_items.push_back(std::move(item));
                    }
                }

                dc.SetFont(GetFont());
                Item item;
                item.kind = ItemKind::kRow;
                item.line = line;
                item.label = WrapText(dc, cell.label, label_width);
                if (!cell.description.empty()) {
                    item.description = WrapText(dc, cell.description, label_width);
                }
                const int text_height =
                    static_cast<int>(item.label.size() + item.description.size()) * dc.GetCharHeight() +
                    (item.description.empty() ? 0 : clTheme::Scale(2));
                item.rect = wxRect(margin - padding,
                                   y,
                                   size.x - 2 * (margin - padding),
                                   std::max(text_height, control_height) + row_padding);
                item.control = wxRect(control_x, 0, control_width, control_height);
                // Next to the first line of the name
                item.control.y = item.description.empty() && item.label.size() == 1
                                     ? item.rect.y + (item.rect.height - control_height) / 2
                                     : item.rect.y + row_padding / 2;
                y += item.rect.height;
                m_items.push_back(std::move(item));
            }
        };

        add_rows(false);
        const bool has_additional =
            std::ranges::any_of(m_page->m_cells, [](const auto& cell) { return cell->additional && !cell->hidden; });
        if (has_additional) {
            Item item;
            item.kind = ItemKind::kAdditional;
            y += m_items.empty() ? 0 : 2 * padding;
            item.rect = wxRect(margin - padding, y, size.x - 2 * (margin - padding), control_height + padding);
            y += item.rect.height;
            m_items.push_back(std::move(item));
            if (IsAdditionalOpen()) {
                add_rows(true);
            }
        }
        y += 2 * padding;

        SetScrollRate(0, clTheme::Scale(12));
        SetVirtualSize(wxSize(size.x, y));
        m_hover = std::min(m_hover, m_items.size());
        if (m_current >= m_items.size() || m_items[m_current].kind == ItemKind::kHeader) {
            m_current = NextRow(NONE, 1);
        }
        Refresh();
    }

    void SetSearch(const wxArrayString& words)
    {
        m_words = words;
        Scroll(0, 0);
        m_current = NONE;
        Rebuild();
    }

    void FocusFirstRow()
    {
        SetFocus();
        m_showFocus = true;
        SetCurrent(NextRow(NONE, 1));
    }

    /// Select a line and scroll to it
    void FocusLine(size_t line, bool additional)
    {
        if (additional && !m_additionalOpen) {
            m_additionalOpen = true;
            Rebuild();
        }
        SetFocus();
        m_showFocus = true;
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (m_items[i].kind == ItemKind::kRow && m_items[i].line == line) {
                SetCurrent(i);
            }
        }
    }

    void RefreshLine(size_t line)
    {
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (m_items[i].kind == ItemKind::kRow && m_items[i].line == line) {
                RefreshItem(i);
            }
        }
    }

    /// The place of the value of a line, in client coordinates
    wxRect GetControlRect(size_t line) const
    {
        for (const Item& item : m_items) {
            if (item.kind == ItemKind::kRow && item.line == line) {
                return ToClient(item.control);
            }
        }
        return {};
    }

    /// Change the value of a line in place
    void Edit(size_t line, const wxString& text)
    {
        EndEdit();
        const wxRect rect = GetControlRect(line);
        if (rect.IsEmpty()) {
            return;
        }
        m_editedLine = line;
        m_edit = new wxTextCtrl(this, wxID_ANY, text, rect.GetPosition(), rect.GetSize());
        m_edit->SetSize(rect);
        m_edit->Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& event) {
            const int key = event.GetKeyCode();
            if (key == WXK_ESCAPE) {
                CancelEdit();
                SetFocus();
            } else if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
                EndEdit();
                SetFocus();
            } else {
                event.Skip();
            }
        });
        m_edit->Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) {
            event.Skip();
            // The menu of the text field takes the focus too, but the field is still in use then
            if (event.GetWindow() || !wxTheApp->IsActive()) {
                CallAfter(&clPropertiesView::EndEdit);
            }
        });
        m_edit->SelectAll();
        m_edit->SetFocus();
    }

    void EndEdit()
    {
        if (!m_edit) {
            return;
        }
        const wxString text = m_edit->GetValue();
        const bool modified = m_edit->IsModified();
        const size_t line = m_editedLine;
        CancelEdit();
        if (!modified || line >= m_page->m_cells.size()) {
            return;
        }
        if (m_page->m_cells[line]->kind == LineKind::INTEGER) {
            m_page->SetNumber(line, text);
        } else {
            m_page->SetText(line, text);
        }
    }

    void CancelEdit()
    {
        if (!m_edit) {
            return;
        }
        // We may be called by an event of the control: delete it later
        wxTextCtrl* edit = m_edit;
        m_edit = nullptr;
        edit->Hide();
        wxTheApp->ScheduleForDestruction(edit);
    }

private:
    static constexpr size_t NONE = static_cast<size_t>(-1);
    enum class ItemKind { kHeader, kRow, kAdditional };

    struct Item {
        ItemKind kind = ItemKind::kRow;
        size_t line = 0;
        wxRect rect; // not scrolled
        wxRect control;
        std::vector<wxString> label;
        std::vector<wxString> description;
    };

    bool IsAdditionalOpen() const { return m_additionalOpen || !m_words.empty(); }

    wxFont GetHeaderFont() const { return GetFont().Bold().Scaled(1.1f); }

    static int GetControlHeight(const wxDC& dc)
    {
        return std::max(dc.GetCharHeight() + clTheme::Get(clThemeSize::kPadding), clTheme::Get(clThemeSize::kButton));
    }

    wxRect ToClient(wxRect rect) const
    {
        rect.SetPosition(CalcScrolledPosition(rect.GetPosition()));
        return rect;
    }

    size_t HitTest(const wxPoint& client) const
    {
        const wxPoint point = CalcUnscrolledPosition(client);
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (m_items[i].kind != ItemKind::kHeader && m_items[i].rect.Contains(point)) {
                return i;
            }
        }
        return NONE;
    }

    /// The next row that can be used, in the direction of `step`. Stays on `from` at the ends
    size_t NextRow(size_t from, int step) const
    {
        const int count = static_cast<int>(m_items.size());
        for (int i = from == NONE ? 0 : static_cast<int>(from) + step; i >= 0 && i < count; i += step) {
            if (m_items[i].kind != ItemKind::kHeader) {
                return i;
            }
        }
        return from;
    }

    void RefreshItem(size_t index)
    {
        if (index < m_items.size()) {
            RefreshRect(ToClient(m_items[index].rect).Inflate(2));
        }
    }

    void SetHover(size_t index)
    {
        if (index != m_hover) {
            RefreshItem(m_hover);
            m_hover = index;
            RefreshItem(m_hover);
            SetCursor(m_hover == NONE ? wxNullCursor : wxCursor(wxCURSOR_HAND));
        }
    }

    void SetCurrent(size_t index)
    {
        RefreshItem(m_current);
        m_current = index;
        RefreshItem(m_current);
        if (m_current >= m_items.size()) {
            return;
        }
        // Make the row visible
        const wxRect rect = ToClient(m_items[m_current].rect);
        int unit = 1;
        GetScrollPixelsPerUnit(nullptr, &unit);
        const int top = GetViewStart().y;
        if (rect.y < 0) {
            Scroll(wxDefaultCoord, top + (rect.y - unit + 1) / unit);
        } else if (rect.GetBottom() > GetClientSize().y) {
            Scroll(wxDefaultCoord, top + (rect.GetBottom() - GetClientSize().y + unit - 1) / unit);
        }
    }

    void Activate(size_t index, bool more)
    {
        if (index >= m_items.size()) {
            return;
        }
        if (m_items[index].kind == ItemKind::kAdditional) {
            m_additionalOpen = !IsAdditionalOpen();
            Rebuild();
        } else {
            m_page->OnActivateLine(m_items[index].line, more);
        }
    }

    void OnSize(wxSizeEvent& event)
    {
        event.Skip();
        if (GetClientSize().x != m_layoutWidth) {
            EndEdit();
            m_layoutWidth = GetClientSize().x;
            Rebuild();
        }
    }

    void OnFocus(wxFocusEvent& event)
    {
        event.Skip();
        RefreshItem(m_current);
    }

    void OnMotion(wxMouseEvent& event)
    {
        event.Skip();
        SetHover(HitTest(event.GetPosition()));
    }

    void OnLeave(wxMouseEvent& event)
    {
        event.Skip();
        SetHover(NONE);
    }

    void OnLeftDown(wxMouseEvent& event)
    {
        m_showFocus = false;
        SetFocus(); // a value that is being typed is saved
        m_pressed = HitTest(event.GetPosition());
        if (m_pressed != NONE) {
            SetCurrent(m_pressed);
        }
    }

    void OnLeftUp(wxMouseEvent& event)
    {
        const size_t pressed = m_pressed;
        m_pressed = NONE;
        const size_t index = HitTest(event.GetPosition());
        if (index == NONE || index != pressed) {
            return;
        }
        // A click on the "..." of a text opens the large editor
        const Item& item = m_items[index];
        const wxPoint point = CalcUnscrolledPosition(event.GetPosition());
        const bool more = item.kind == ItemKind::kRow && point.x >= item.control.GetRight() - item.control.height &&
                          point.x <= item.control.GetRight() && m_page->m_cells[item.line]->HasMoreButton();
        Activate(index, more);
    }

    void OnKeyDown(wxKeyEvent& event)
    {
        size_t target = m_current;
        switch (event.GetKeyCode()) {
        case WXK_UP:
        case WXK_NUMPAD_UP:
            target = NextRow(m_current, -1);
            break;
        case WXK_DOWN:
        case WXK_NUMPAD_DOWN:
            target = NextRow(m_current, 1);
            break;
        case WXK_HOME:
            target = NextRow(NONE, 1);
            break;
        case WXK_END:
            target = NextRow(m_items.size(), -1);
            break;
        case WXK_PAGEUP:
        case WXK_PAGEDOWN: {
            const int step = event.GetKeyCode() == WXK_PAGEUP ? -1 : 1;
            for (int i = 0; i < 5; ++i) {
                target = NextRow(target, step);
            }
            break;
        }
        case WXK_SPACE:
        case WXK_RETURN:
        case WXK_NUMPAD_ENTER:
            Activate(m_current, false);
            return;
        case WXK_TAB:
            Navigate(event.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
            return;
        default:
            event.Skip();
            return;
        }
        m_showFocus = true;
        if (target < m_items.size()) {
            SetCurrent(target);
        }
    }

    /// Draw one line of text. The words of the search have a coloured background
    void DrawLine(wxDC& dc, const wxString& text, int x, int y) const
    {
        const wxString lower = text.Lower();
        for (const wxString& word : m_words) {
            for (size_t where = lower.find(word); where != wxString::npos; where = lower.find(word, where + 1)) {
                const int from = dc.GetTextExtent(text.Left(where)).x;
                const int to = dc.GetTextExtent(text.Left(where + word.length())).x;
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.SetBrush(clTheme::Get(clThemeColour::kMatchBg));
                dc.DrawRectangle(x + from, y, to - from, dc.GetCharHeight());
            }
        }
        dc.DrawText(text, x, y);
    }

    static void DrawChevron(wxDC& dc, const wxPoint& centre, bool down)
    {
        const int size = clTheme::Scale(4);
        dc.SetPen(wxPen(clTheme::Get(clThemeColour::kIcon), std::max(1, clTheme::Scale(3) / 2)));
        const int half = size / 2;
        if (down) {
            dc.DrawLine(centre.x - size, centre.y - half, centre.x, centre.y + half);
            dc.DrawLine(centre.x, centre.y + half, centre.x + size, centre.y - half);
        } else {
            dc.DrawLine(centre.x - half, centre.y - size, centre.x + half, centre.y);
            dc.DrawLine(centre.x + half, centre.y, centre.x - half, centre.y + size);
        }
    }

    void DrawControl(wxDC& dc, const clPropertiesCell& cell, wxRect rect, bool hover) const
    {
        const int padding = clTheme::Get(clThemeSize::kPadding);
        const int radius = clTheme::Get(clThemeSize::kRadius);
        const wxColour border = clTheme::Get(hover ? clThemeColour::kAccent : clThemeColour::kInputBorder);
        const int text_y = rect.y + (rect.height - dc.GetCharHeight()) / 2;

        if (cell.kind == LineKind::CHECKBOX) {
            const int side = clTheme::Scale(16);
            const wxRect box(rect.x, rect.y + (rect.height - side) / 2, side, side);
            const wxColour accent = clTheme::Get(clThemeColour::kAccent);
            dc.SetPen(cell.checked || hover ? accent : clTheme::Get(clThemeColour::kDimText));
            dc.SetBrush(cell.checked ? accent : clTheme::Get(clThemeColour::kInputBg));
            dc.DrawRoundedRectangle(box, radius);
            if (cell.checked) {
                dc.SetPen(wxPen(clTheme::Get(clThemeColour::kAccentText), clTheme::Scale(2)));
                const wxPoint middle(box.x + side * 7 / 16, box.y + side * 11 / 16);
                dc.DrawLine(box.x + side / 4, box.y + side / 2, middle.x, middle.y);
                dc.DrawLine(middle.x, middle.y, box.x + side * 3 / 4, box.y + side * 5 / 16);
            }
            return;
        }

        if (cell.kind == LineKind::BUTTON) {
            rect.width = std::min(rect.width, dc.GetTextExtent(cell.text).x + 4 * padding);
            dc.SetPen(border);
            dc.SetBrush(clTheme::Get(hover ? clThemeColour::kButtonHoverBg : clThemeColour::kButtonBg));
            dc.DrawRoundedRectangle(rect, radius);
            dc.SetTextForeground(clTheme::Get(clThemeColour::kText));
            dc.DrawText(wxControl::Ellipsize(cell.text, dc, wxELLIPSIZE_END, rect.width - 2 * padding),
                        rect.x + 2 * padding,
                        text_y);
            return;
        }

        dc.SetPen(border);
        dc.SetBrush(clTheme::Get(clThemeColour::kInputBg));
        dc.DrawRoundedRectangle(rect, radius);
        dc.SetTextForeground(clTheme::Get(clThemeColour::kText));

        int x = rect.x + padding;
        int right = rect.GetRight() - padding;
        wxString text = cell.text;
        if (cell.kind == LineKind::CHOICE) {
            DrawChevron(dc, wxPoint(rect.GetRight() - rect.height / 2, rect.y + rect.height / 2), true);
            right = rect.GetRight() - rect.height;
        } else if (cell.HasMoreButton()) {
            right = rect.GetRight() - rect.height;
            const wxString dots = wxT("\u2026");
            dc.DrawText(dots, right + (rect.height - dc.GetTextExtent(dots).x) / 2, text_y);
        } else if (cell.kind == LineKind::COLOUR && cell.colour.IsOk()) {
            const int side = rect.height - padding;
            dc.SetPen(clTheme::Get(clThemeColour::kInputBorder));
            dc.SetBrush(cell.colour);
            dc.DrawRectangle(rect.x + padding / 2, rect.y + padding / 2, 2 * side, side);
            x += 2 * side;
            text = cell.colour.GetAsString(wxC2S_HTML_SYNTAX);
        }
        text.Replace("\r", "");
        text.Replace("\n", " ");
        const bool is_path = cell.kind == LineKind::FILE_PICKER || cell.kind == LineKind::DIR_PICKER;
        // Measuring a very long text is slow, and only its start is visible
        dc.DrawText(wxControl::Ellipsize(
                        is_path ? text : text.Left(300), dc, is_path ? wxELLIPSIZE_START : wxELLIPSIZE_END, right - x),
                    x,
                    text_y);
    }

    void OnPaint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc(this);
        const wxColour background = clTheme::Get(clThemeColour::kPanelBg);
        dc.SetBackground(background);
        dc.Clear();

        const int padding = clTheme::Get(clThemeSize::kPadding);
        const wxRect visible = GetUpdateClientRect();
        for (size_t i = 0; i < m_items.size(); ++i) {
            const Item& item = m_items[i];
            const wxRect rect = ToClient(item.rect);
            if (!rect.Intersects(visible)) {
                continue;
            }
            if (item.kind == ItemKind::kHeader) {
                dc.SetFont(GetHeaderFont());
                dc.SetTextForeground(clTheme::Get(clThemeColour::kText));
                int y = rect.y;
                for (const wxString& line : item.label) {
                    DrawLine(dc, line, rect.x, y);
                    y += dc.GetCharHeight();
                }
                continue;
            }

            const bool hover = i == m_hover;
            dc.SetFont(GetFont());
            if (hover || (i == m_current && m_showFocus && HasFocus())) {
                dc.SetPen(i == m_current && m_showFocus && HasFocus() ? wxPen(clTheme::Get(clThemeColour::kAccent))
                                                                      : *wxTRANSPARENT_PEN);
                dc.SetBrush(clTheme::Get(hover ? clThemeColour::kHoverBg : clThemeColour::kPanelBg));
                dc.DrawRoundedRectangle(rect, clTheme::Get(clThemeSize::kRadius));
            }

            if (item.kind == ItemKind::kAdditional) {
                const int middle = rect.y + rect.height / 2;
                DrawChevron(dc, wxPoint(rect.x + padding + clTheme::Scale(4), middle), IsAdditionalOpen());
                dc.SetFont(GetFont().Bold());
                dc.SetTextForeground(clTheme::Get(clThemeColour::kText));
                dc.DrawText(_("Additional"),
                            rect.x + padding + clTheme::Get(clThemeSize::kIcon),
                            middle - dc.GetCharHeight() / 2);
                continue;
            }

            const clPropertiesCell& cell = *m_page->m_cells[item.line];
            const int char_height = dc.GetCharHeight();
            const wxRect control = ToClient(item.control);
            int y = control.y + (control.height - char_height) / 2;
            if (!item.description.empty() || item.label.size() > 1) {
                const int count = static_cast<int>(item.label.size() + item.description.size());
                y = rect.y + (rect.height - count * char_height) / 2;
            }
            dc.SetTextForeground(clTheme::Get(clThemeColour::kText));
            for (const wxString& line : item.label) {
                DrawLine(dc, line, rect.x + padding, y);
                y += char_height;
            }
            y += clTheme::Scale(2);
            dc.SetTextForeground(clTheme::Get(clThemeColour::kDimText));
            for (const wxString& line : item.description) {
                DrawLine(dc, line, rect.x + padding, y);
                y += char_height;
            }
            DrawControl(dc, cell, control, hover);
        }
    }

    clPropertiesPage* m_page = nullptr;
    std::vector<Item> m_items; // from top to bottom
    wxArrayString m_words;     // lower case
    wxTextCtrl* m_edit = nullptr;
    size_t m_editedLine = 0;
    size_t m_hover = NONE;
    size_t m_current = NONE;
    size_t m_pressed = NONE;
    int m_layoutWidth = -1;
    bool m_additionalOpen = false;
    bool m_showFocus = false; // the keyboard is used
};

clPropertiesPage::clPropertiesPage(wxWindow* parent, wxWindowID id)
    : wxPanel(parent, id)
{
    SetSizer(new wxBoxSizer(wxVERTICAL));
    m_view = new clPropertiesView(this);
    GetSizer()->Add(m_view, wxSizerFlags(1).Expand());
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &clPropertiesPage::OnColoursChanged, this);
}

clPropertiesPage::~clPropertiesPage()
{
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &clPropertiesPage::OnColoursChanged, this);
}

void clPropertiesPage::OnColoursChanged(clCommandEvent& event)
{
    event.Skip();
    // The zoom may be new too. The native font of the window follows a bit later
    m_view->CallAfter(&clPropertiesView::Rebuild);
}

void clPropertiesPage::AppendRow(const wxString& label, std::unique_ptr<clPropertiesCell> cell)
{
    cell->label = label;
    cell->header = m_header;
    m_cells.push_back(std::move(cell));
}

wxArrayString clPropertiesPage::GetLabels() const
{
    wxArrayString labels;
    for (const auto& cell : m_cells) {
        labels.Add(cell->label);
    }
    return labels;
}

wxString clPropertiesPage::GetPropertyName(const clPropertiesCell& cell)
{
    return cell.header.empty() ? cell.label : cell.header + " > " + cell.label;
}

wxArrayString clPropertiesPage::GetPropertyNames() const
{
    wxArrayString names;
    for (const auto& cell : m_cells) {
        names.Add(GetPropertyName(*cell));
    }
    return names;
}

std::vector<clSettingInfo> clPropertiesPage::GetProperties() const
{
    std::vector<clSettingInfo> result;
    for (size_t line = 0; line < m_cells.size(); ++line) {
        const clPropertiesCell& cell = *m_cells[line];
        const LineData* data = nullptr;
        if (cell.kind == LineKind::UNKNOWN || cell.kind == LineKind::BUTTON || !GetLineData(line, &data)) {
            continue;
        }
        clSettingInfo info;
        info.name = GetPropertyName(cell);
        info.value = cell.text;
        info.description = cell.description;
        info.keywords = cell.keywords;
        if (cell.kind == LineKind::CHECKBOX) {
            info.value = cell.checked ? "on" : "off";
            info.choices.Add("on");
            info.choices.Add("off");
        } else if (cell.kind == LineKind::CHOICE) {
            data->value.GetAs(&info.choices);
        } else if (cell.kind == LineKind::COLOUR) {
            info.value = cell.colour.IsOk() ? cell.colour.GetAsString(wxC2S_HTML_SYNTAX) : wxString();
        } else if (cell.kind == LineKind::INTEGER) {
            info.is_number = true;
            info.min = cell.min;
            info.max = cell.max;
        }
        result.push_back(info);
    }
    return result;
}

wxString clPropertiesPage::SetProperty(const wxString& name, const wxString& value)
{
    const auto where = std::ranges::find_if(m_cells, [&](const auto& cell) { return GetPropertyName(*cell) == name; });
    if (where == m_cells.end()) {
        return _("There is no such setting");
    }
    const size_t line = where - m_cells.begin();
    clPropertiesCell& cell = **where;
    switch (cell.kind) {
    case LineKind::CHECKBOX: {
        if (value != "on" && value != "off") {
            return _("Use on or off");
        }
        if (cell.checked != (value == "on")) {
            cell.checked = value == "on";
            m_view->RefreshLine(line);
            UpdateLineData(line, LineKind::CHECKBOX, cell.checked, nullptr);
            NotifyChange(line);
            SetModified();
        }
        return {};
    }
    case LineKind::CHOICE: {
        const LineData* data = nullptr;
        wxArrayString choices;
        if (!GetLineData(line, &data) || !data->value.GetAs(&choices)) {
            return _("This can not be changed");
        }
        const auto choice =
            std::ranges::find_if(choices, [&](const wxString& text) { return text.CmpNoCase(value) == 0; });
        if (choice == choices.end()) {
            return _("Possible values: ") + wxJoin(choices, ',', 0);
        }
        SetCellText(line, *choice);
        Commit(line, wxAny(*choice));
        SetModified();
        return {};
    }
    case LineKind::INTEGER: {
        long number = 0;
        if (!value.ToCLong(&number) || number < cell.min || number > cell.max) {
            return wxString::Format(_("Use a number from %ld to %ld"), cell.min, cell.max);
        }
        SetNumber(line, value);
        return {};
    }
    case LineKind::TEXT_EDIT:
        SetText(line, value);
        return {};
    case LineKind::COLOUR: {
        const wxColour colour(value);
        if (!colour.IsOk()) {
            return _("Use a colour like #1e90ff");
        }
        cell.colour = colour;
        m_view->RefreshLine(line);
        UpdateLineData(line, LineKind::COLOUR, colour, nullptr);
        NotifyChange(line);
        SetModified();
        return {};
    }
    default:
        return _("This can not be changed");
    }
}

bool clPropertiesPage::ShowProperty(const wxString& name)
{
    for (size_t line = 0; line < m_cells.size(); ++line) {
        if (GetPropertyName(*m_cells[line]) == name) {
            m_view->FocusLine(line, m_cells[line]->additional);
            return true;
        }
    }
    return false;
}

void clPropertiesPage::SetCellText(size_t line, const wxString& text)
{
    if (line >= m_cells.size()) {
        return;
    }
    m_cells[line]->text = text;
    m_view->RefreshLine(line);
}

void clPropertiesPage::Describe(const wxString& description, const wxString& keywords)
{
    CHECK_COND_RET(!m_cells.empty());
    m_cells.back()->description = description;
    m_cells.back()->keywords = keywords;
}

void clPropertiesPage::MoveToAdditional()
{
    CHECK_COND_RET(!m_cells.empty());
    m_cells.back()->additional = true;
}

void clPropertiesPage::SetRange(long min, long max)
{
    CHECK_COND_RET(!m_cells.empty() && min <= max);
    m_cells.back()->min = min;
    m_cells.back()->max = max;
}

void clPropertiesPage::SetButtonTexts(size_t line, const wxString& button_label, const wxString& description)
{
    CHECK_COND_RET(line < m_cells.size());
    m_cells[line]->text = button_label;
    m_cells[line]->description = description;
    m_view->Rebuild();
}

size_t clPropertiesPage::SetFilter(const wxString& text)
{
    EndEdit();
    const wxArrayString words = wxStringTokenize(text.Lower(), " ", wxTOKEN_STRTOK);
    size_t count = 0;
    for (const auto& cell : m_cells) {
        wxString all;
        all << cell->header << " " << cell->label << " " << cell->description << " " << cell->keywords;
        all.MakeLower();
        cell->hidden = !std::ranges::all_of(words, [&all](const wxString& word) { return all.Contains(word); });
        count += cell->hidden ? 0 : 1;
    }
    m_view->SetSearch(words);
    return count;
}

void clPropertiesPage::SetFocusOnFirstRow() { m_view->FocusFirstRow(); }

void clPropertiesPage::EndEdit() { m_view->EndEdit(); }

void clPropertiesPage::Commit(size_t line, const wxAny& value)
{
    const LineData* data = nullptr;
    if (!GetLineData(line, &data) || !data->callback) {
        return;
    }
    if (m_deferChanges) {
        m_pending[line] = value;
    } else {
        data->callback(m_cells[line]->label, value);
    }
}

void clPropertiesPage::ApplyChanges()
{
    EndEdit();
    const auto pending = std::move(m_pending);
    m_pending.clear();
    for (const auto& [line, value] : pending) {
        m_lines[line].callback(m_cells[line]->label, value);
    }
}

void clPropertiesPage::AddProperty(const wxString& label,
                                   const wxArrayString& choices,
                                   const wxString& string_selection,
                                   clPropertiesPage::Callback_t update_cb)
{
    size_t index = choices.Index(string_selection);
    if (index == wxString::npos) {
        index = 0;
    }
    AddProperty(label, choices, static_cast<int>(index), std::move(update_cb));
}

void clPropertiesPage::AddProperty(const wxString& label,
                                   const std::vector<wxString>& choices,
                                   size_t sel,
                                   clPropertiesPage::Callback_t update_cb)
{
    wxArrayString arr;
    arr.reserve(choices.size());
    for (const auto& s : choices) {
        arr.Add(s);
    }
    AddProperty(label, arr, sel, std::move(update_cb));
}

void clPropertiesPage::AddProperty(const wxString& label,
                                   const std::vector<wxString>& choices,
                                   const wxString& selection,
                                   clPropertiesPage::Callback_t update_cb)
{
    wxArrayString arr;
    arr.reserve(choices.size());
    for (const auto& s : choices) {
        arr.Add(s);
    }
    AddProperty(label, arr, selection, std::move(update_cb));
}

void clPropertiesPage::AddProperty(const wxString& label,
                                   const wxArrayString& choices,
                                   size_t sel,
                                   clPropertiesPage::Callback_t update_cb)
{
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::CHOICE;
    cell->text = sel < choices.size() ? choices[sel] : wxString();
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::CHOICE, choices, std::move(update_cb));
}

void clPropertiesPage::AddProperty(const wxString& label, bool checked, clPropertiesPage::Callback_t update_cb)
{
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::CHECKBOX;
    cell->checked = checked;
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::CHECKBOX, checked, std::move(update_cb));
}

void clPropertiesPage::AddProperty(const wxString& label, long value, clPropertiesPage::Callback_t update_cb)
{
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::INTEGER;
    cell->text << value;
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::INTEGER, value, std::move(update_cb));
}

void clPropertiesPage::AddProperty(const wxString& label, const wxString& value, clPropertiesPage::Callback_t update_cb)
{
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::TEXT_EDIT;
    cell->text = value;
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::TEXT_EDIT, value, std::move(update_cb));
}

void clPropertiesPage::AddProperty(const wxString& label, const wxColour& value, clPropertiesPage::Callback_t update_cb)
{
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::COLOUR;
    cell->colour = value;
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::COLOUR, value, std::move(update_cb));
}

void clPropertiesPage::AddPropertyFilePicker(const wxString& label,
                                             const wxString& path,
                                             clPropertiesPage::Callback_t update_cb)
{
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::FILE_PICKER;
    cell->text = path;
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::FILE_PICKER, path, std::move(update_cb));
}

void clPropertiesPage::AddPropertyDirPicker(const wxString& label,
                                            const wxString& path,
                                            clPropertiesPage::Callback_t update_cb)
{
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::DIR_PICKER;
    cell->text = path;
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::DIR_PICKER, path, std::move(update_cb));
}

void clPropertiesPage::AddPropertyLanguagePicker(const wxString& label,
                                                 const wxArrayString& langs,
                                                 clPropertiesPage::Callback_t update_cb)
{
    wxString languages_str = wxJoin(langs, ';');
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::LANGUAGE_PICKER;
    cell->text = languages_str;
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::LANGUAGE_PICKER, languages_str, std::move(update_cb));
}

void clPropertiesPage::AddPropertyButton(const wxString& label,
                                         const wxString& button_label,
                                         clPropertiesPage::Callback_t update_cb)
{
    auto cell = std::make_unique<clPropertiesCell>();
    cell->kind = LineKind::BUTTON;
    cell->text = button_label;
    AppendRow(label, std::move(cell));
    UpdateLastLineData(LineKind::BUTTON, nullptr, std::move(update_cb));
}

void clPropertiesPage::AddHeader(const wxString& label) { m_header = label; }

void clPropertiesPage::OnActivateLine(size_t line, bool more)
{
    // Two quick clicks: handle one activation at a time
    if (m_activating) {
        return;
    }

    // The dialogs and the menu are shown after the view is done with the mouse event
    m_activating = true;
    CallAfter([this, line, more]() {
        ActivateRow(line, more);
        m_activating = false;
    });
}

void clPropertiesPage::ActivateRow(size_t row, bool more)
{
    const LineData* data = nullptr;
    if (row >= m_cells.size() || !GetLineData(row, &data)) {
        return;
    }

    clPropertiesPageEvent event{wxEVT_PROPERTIES_PAGE_ACTION_BUTTON};
    event.SetEventObject(this);
    event.SetPage(this);
    event.SetLineData(data);
    event.SetLabel(m_cells[row]->label);
    if (GetEventHandler()->ProcessEvent(event)) {
        // Handled by the caller.
        return;
    }

    // Do default behavior
    switch (data->line_kind) {
    case LineKind::TEXT_EDIT: {
        wxString value_str;
        if (!data->value.GetAs(&value_str))
            return;
        // A text with several lines does not fit in the field
        if (more || value_str.Contains("\n")) {
            ShowTextEditor(row, value_str);
        } else {
            m_view->Edit(row, value_str);
        }
        break;
    }
    case LineKind::COLOUR: {
        wxColour colour_value;
        if (!data->value.GetAs(&colour_value))
            return;
        ShowColourPicker(row, colour_value);
        break;
    }
    case LineKind::CHOICE: {
        wxArrayString arr_value;
        if (!data->value.GetAs(&arr_value))
            return;
        ShowStringSelectionMenu(row, arr_value);
        break;
    }
    case LineKind::FILE_PICKER: {
        wxString path;
        if (!data->value.GetAs(&path))
            return;
        ShowFilePicker(row, path);
        break;
    }
    case LineKind::LANGUAGE_PICKER: {
        wxString curlangs;
        if (!data->value.GetAs(&curlangs))
            return;
        ShowLanguagePicker(row, curlangs);
        break;
    }
    case LineKind::DIR_PICKER: {
        wxString path;
        if (!data->value.GetAs(&path))
            return;
        ShowDirPicker(row, path);
        break;
    }
    case LineKind::INTEGER: {
        long value;
        if (!data->value.GetAs(&value))
            return;
        m_view->Edit(row, wxString() << value);
        break;
    }
    case LineKind::BUTTON: {
        // Not a value: do it now
        if (data->callback) {
            data->callback(m_cells[row]->label, data->value);
        }
        break;
    }
    case LineKind::CHECKBOX: {
        // toggle the value
        clPropertiesCell& cell = *m_cells[row];
        cell.checked = !cell.checked;
        m_view->RefreshLine(row);
        UpdateLineData(row, LineKind::CHECKBOX, cell.checked, nullptr);
        // call the user callback for this change
        NotifyChange(row);
        SetModified();
        break;
    }
    case LineKind::UNKNOWN:
    default:
        break;
    }
}

void clPropertiesPage::ShowColourPicker(size_t line, const wxColour& colour)
{
    wxColour c = ::wxGetColourFromUser(wxGetTopLevelParent(this), colour);
    if (!c.IsOk()) {
        return;
    }

    m_cells[line]->colour = c;
    m_view->RefreshLine(line);
    UpdateLineData(line, LineKind::COLOUR, c, nullptr);
    // call the user callback for this change
    NotifyChange(line);
    SetModified();
}

void clPropertiesPage::ShowTextEditor(size_t line, const wxString& text)
{
    // Guess the language by checking the input text.
    FileExtManager::FileType ft = FileExtManager::FileType::TypeText;
    FileExtManager::GetContentType(text, ft);
    auto lexer = ColoursAndFontsManager::Get().GetLexerForFileType(ft);

    // use EditDlg directly and not clGetTextFromUser() method
    // since empty string is a valid value
    EditDlg dlg(wxGetTopLevelParent(this), text, lexer.value_or(nullptr));
    if (dlg.ShowModal() != wxID_OK) {
        return;
    }

    SetText(line, dlg.GetText());
}

void clPropertiesPage::SetText(size_t line, const wxString& text)
{
    SetCellText(line, text);
    UpdateLineData(line, LineKind::TEXT_EDIT, text, nullptr);
    // call the user callback for this change
    NotifyChange(line);
    SetModified();
}

void clPropertiesPage::SetNumber(size_t line, const wxString& text)
{
    long number = 0;
    if (!text.Strip(wxString::both).ToCLong(&number)) {
        // Not a number: keep the previous value
        wxBell();
        return;
    }
    number = std::clamp(number, m_cells[line]->min, m_cells[line]->max);
    SetCellText(line, wxString() << number);
    UpdateLineData(line, LineKind::INTEGER, number, nullptr);
    // call the user callback for this change
    NotifyChange(line);
    SetModified();
}

void clPropertiesPage::ShowStringSelectionMenu(size_t line, const wxArrayString& options)
{
    const wxString current = m_cells[line]->text;

    wxMenu menu;
    for (size_t i = 0; i < options.size(); ++i) {
        wxString label = options[i];
        label.Replace("&", "&&"); // do not turn a '&' into a mnemonic
        wxMenuItem* item = menu.AppendRadioItem(kFirstChoiceId + static_cast<int>(i), label);
        if (options[i] == current) {
            item->Check();
        }
    }

    // show the menu below the value, or at the mouse position
    wxPoint pos = wxDefaultPosition;
    const wxRect cell_rect = m_view->GetControlRect(line);
    if (!cell_rect.IsEmpty()) {
        pos = wxPoint(cell_rect.x, cell_rect.y + cell_rect.height);
    }

    const int selection = m_view->GetPopupMenuSelectionFromUser(menu, pos);
    if (selection == wxID_NONE) {
        return;
    }
    const size_t index = static_cast<size_t>(selection - kFirstChoiceId);
    if (index >= options.size() || options[index] == current) {
        return;
    }

    // update the view, and call the user callback with the new selection
    const wxString new_selection = options[index];
    SetCellText(line, new_selection);

    Commit(line, wxAny(new_selection));
    SetModified();
}

void clPropertiesPage::ShowFilePicker(size_t line, const wxString& path)
{
    wxString default_path = wxEmptyString;
    wxString default_name = wxEmptyString;
    wxString default_ext = wxEmptyString;
    if (!path.empty() && wxFileName(path).IsOk()) {
        default_path = wxFileName(path).GetPath();
        default_name = wxFileName(path).GetFullName();
        default_ext = wxFileName(path).GetExt();
    }

    wxString new_path = wxFileSelector(
        _("Choose a file"), default_path, default_name, default_ext, wxEmptyString, 0, wxGetTopLevelParent(this));
    if (new_path.empty()) {
        return;
    }

    // update the view
    SetCellText(line, new_path);
    UpdateLineData(line, LineKind::FILE_PICKER, new_path, nullptr);
    // call the user callback for this change
    NotifyChange(line);
    SetModified();
}

void clPropertiesPage::ShowDirPicker(size_t line, const wxString& path)
{
    wxString new_path = wxDirSelector(_("Choose a directory"), path, 0, wxDefaultPosition, wxGetTopLevelParent(this));
    if (new_path.empty()) {
        return;
    }

    // update the view
    SetCellText(line, new_path);
    UpdateLineData(line, LineKind::DIR_PICKER, new_path, nullptr);
    // call the user callback for this change
    NotifyChange(line);
    SetModified();
}

void clPropertiesPage::ShowLanguagePicker(size_t line, const wxString& langs)
{
    wxArrayString selected;
    if (!::clShowFileTypeSelectionDialog(
            wxGetTopLevelParent(this), wxStringTokenize(langs, ";", wxTOKEN_STRTOK), &selected)) {
        return;
    }

    // update the view
    wxString new_label = wxJoin(selected, ';');
    SetCellText(line, new_label);
    UpdateLineData(line, LineKind::LANGUAGE_PICKER, new_label, nullptr);
    // call the user callback for this change
    NotifyChange(line);
    SetModified();
}

bool clPropertiesPage::GetLineData(size_t line, const LineData** data) const
{
    if (!data) {
        return false;
    }
    auto iter = m_lines.find(line);
    if (iter == m_lines.end()) {
        return false;
    }

    *data = &(iter->second);
    return true;
}

void clPropertiesPage::SetModified()
{
    m_isModified = true;
    clPropertiesPageEvent modified_event(wxEVT_PROPERTIES_PAGE_MODIFIED);
    modified_event.SetEventObject(this);
    GetEventHandler()->AddPendingEvent(modified_event);
}

void clPropertiesPage::ClearModified()
{
    m_isModified = false;
    clPropertiesPageEvent modified_event(wxEVT_PROPERTIES_PAGE_SAVED);
    modified_event.SetEventObject(this);
    GetEventHandler()->AddPendingEvent(modified_event);
}

void clPropertiesPage::NotifyChange(size_t line)
{
    const LineData* line_data = nullptr;
    if (line < m_cells.size() && GetLineData(line, &line_data)) {
        Commit(line, line_data->value);
    }
}

void clPropertiesPage::Finalize()
{
    if (m_frozen) {
        m_view->Thaw();
        m_frozen = false;
    }
    m_view->Rebuild();
}

void clPropertiesPage::Begin()
{
    if (!m_frozen) {
        m_view->Freeze();
        m_frozen = true;
    }
}

void clPropertiesPage::Clear()
{
    m_view->CancelEdit();
    m_cells.clear();
    m_lines.clear();
    m_pending.clear();
    m_header.clear();
    m_isModified = false;
    m_view->Rebuild();
}
