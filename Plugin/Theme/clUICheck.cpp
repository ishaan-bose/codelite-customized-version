#include "Theme/clUICheck.hpp"

#include "Theme/clTheme.hpp"

#include <algorithm>
#include <set>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/combobox.h>
#include <wx/ffile.h>
#include <wx/menuitem.h>
#include <wx/radiobut.h>
#include <wx/scrolwin.h>
#include <wx/settings.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>
#include <wx/textctrl.h>
#include <wx/timer.h>
#include <wx/toplevel.h>
#include <wx/utils.h>

#ifdef __WXMSW__
#include <wx/msw/private.h>
#endif

namespace
{
class Checker : public wxTimer
{
public:
    explicit Checker(const wxString& path)
        : m_path(path)
    {
    }

    void Notify() override
    {
        for (wxWindow* window : wxTopLevelWindows) {
            if (window->IsShown()) {
                Check(window, Describe(window));
                CheckMenuBar(window);
            }
        }
    }

private:
    static wxString Describe(const wxWindow* window)
    {
        wxString name = window->GetClassInfo()->GetClassName();
        auto* top = dynamic_cast<const wxTopLevelWindow*>(window);
        if (top && !top->GetTitle().empty()) {
            name << "'" << top->GetTitle() << "'";
        }
        return name;
    }

    /// One line for one thing, however often it is seen
    void Report(const wxString& line)
    {
        if (!m_seen.insert(line).second) {
            return;
        }
        wxFFile file(m_path, "a");
        if (file.IsOpened()) {
            file.Write(line + "\n", wxConvUTF8);
        }
    }

    /// The size that `text` needs in the font of `window`
    static wxSize TextSize(wxWindow* window, const wxString& text)
    {
        wxSize size;
        for (const wxString& line : wxSplit(text, '\n', '\0')) {
            const wxSize extent = window->GetTextExtent(line);
            size.x = std::max(size.x, extent.x);
            size.y += window->GetCharHeight();
        }
        return size;
    }

    /// The smallest size in which the text of a control is whole. Zero: this kind of control is not checked
    static wxSize Needed(wxWindow* window)
    {
        if (auto* choice = dynamic_cast<wxChoice*>(window)) {
            const wxSize text = TextSize(choice, choice->GetStringSelection());
            // The frame around the text and the arrow
            return {text.x + choice->GetCharHeight(), choice->GetCharHeight() + 4};
        }
        if (dynamic_cast<wxButton*>(window) || dynamic_cast<wxCheckBox*>(window) ||
            dynamic_cast<wxRadioButton*>(window)) {
            auto* control = static_cast<wxControl*>(window);
            const wxString label = control->GetLabelText();
            return label.empty() ? wxSize() : TextSize(window, label);
        }
        if (auto* text = dynamic_cast<wxStaticText*>(window)) {
            // A label that ends with "..." when it is too long is meant to be
            if (text->HasFlag(wxST_ELLIPSIZE_END) || text->HasFlag(wxST_ELLIPSIZE_MIDDLE) ||
                text->HasFlag(wxST_ELLIPSIZE_START)) {
                return {};
            }
            return TextSize(text, text->GetLabelText());
        }
        if (auto* entry = dynamic_cast<wxTextCtrl*>(window)) {
            return entry->IsMultiLine() ? wxSize() : wxSize(0, entry->GetCharHeight());
        }
        return {};
    }

    void Check(wxWindow* window, const wxString& where)
    {
        if (!window->IsShownOnScreen()) {
            return;
        }
        const int zoom = clTheme::ScaleDIP(100);
        const wxSize size = window->GetSize();
        // Nothing at all: a sizer does not use it at the moment
        const bool laid_out = size.x > 0 || size.y > 0;
        const wxSize needed = laid_out ? Needed(window) : wxSize();
        auto* control = dynamic_cast<wxControl*>(window);
        wxString label = control ? control->GetLabelText().Left(40) : wxString();
        label.Replace("\n", " ");
        const wxString what = wxString::Format("%s %s '%s'", where, window->GetClassInfo()->GetClassName(), label);
        // One pixel of difference is rounding
        if (needed.x > size.x + 1) {
            Report(wxString::Format("zoom=%d CUT_WIDTH %s is %d, needs %d", zoom, what, size.x, needed.x));
        }
        if (needed.y > size.y + 1) {
            Report(wxString::Format("zoom=%d CUT_HEIGHT %s is %d, needs %d", zoom, what, size.y, needed.y));
        }
        if (needed != wxSize()) {
            // A control that reaches over the edge of its panel is cut off too, unless the panel scrolls
            const wxWindow* parent = window->GetParent();
            if (parent && !dynamic_cast<const wxScrollHelper*>(parent)) {
                const wxSize room = parent->GetClientSize();
                const wxRect rect = window->GetRect();
                if (rect.x < room.x && rect.y < room.y && (rect.GetRight() > room.x || rect.GetBottom() > room.y)) {
                    Report(wxString::Format("zoom=%d OUTSIDE %s ends at %d,%d of %d,%d",
                                            zoom,
                                            what,
                                            rect.GetRight(),
                                            rect.GetBottom(),
                                            room.x,
                                            room.y));
                }
            }
#ifdef __WXMSW__
            // Only Windows: Linux keeps the points and draws each of them bigger. Small text is about 0.75 of the
            // normal one, so less than that did not follow the zoom
            const double normal = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT).GetFractionalPointSize();
            const double points = window->GetFont().GetFractionalPointSize();
            if (zoom > 100 && window->GetFont().IsOk() && points < normal * zoom / 100.0 * 0.72) {
                Report(wxString::Format("zoom=%d UNZOOMED %s has %.1f points", zoom, what, points));
            }
#endif
        }
        if (auto* editor = dynamic_cast<wxStyledTextCtrl*>(window)) {
            Report(wxString::Format("zoom=%d INFO editor font %.2f points",
                                    zoom,
                                    editor->StyleGetSizeFractional(wxSTC_STYLE_DEFAULT) / 100.0));
        }
        for (wxWindow* child : window->GetChildren()) {
            if (!child->IsTopLevel()) {
                Check(child, where);
            }
        }
    }

    void CheckMenuBar(wxWindow* window)
    {
#ifdef __WXMSW__
        const HWND hwnd = GetHwndOf(window);
        const HMENU menu = ::GetMenu(hwnd);
        if (!menu) {
            return;
        }
        RECT rect{};
        if (!::GetMenuItemRect(hwnd, menu, 0, &rect)) {
            return;
        }
        const int zoom = clTheme::ScaleDIP(100);
        const int height = rect.bottom - rect.top;
        Report(wxString::Format("zoom=%d INFO menu bar height %d, width of its first name %ld",
                                zoom,
                                height,
                                static_cast<long>(rect.right - rect.left)));
        if (height < window->FromDIP(16) * zoom / 100) {
            Report(wxString::Format("zoom=%d UNZOOMED menu bar is %d high", zoom, height));
        }
        // Each name must have room for its text in the zoomed font, else the names are drawn over each other
        for (int i = 0; i < ::GetMenuItemCount(menu); ++i) {
            wchar_t name[128] = {};
            ::GetMenuStringW(menu, i, name, WXSIZEOF(name), MF_BYPOSITION);
            const wxString label = wxMenuItem::GetLabelText(name);
            wxFont font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
            font.SetFractionalPointSize(font.GetFractionalPointSize() * zoom / 100.0);
            int text_width = 0;
            window->GetTextExtent(label, &text_width, nullptr, nullptr, nullptr, &font);
            if (::GetMenuItemRect(hwnd, menu, i, &rect) && rect.right - rect.left < text_width) {
                Report(wxString::Format("zoom=%d CUT_WIDTH menu bar '%s' is %ld, needs %d",
                                        zoom,
                                        label,
                                        static_cast<long>(rect.right - rect.left),
                                        text_width));
            }
        }
#else
        wxUnusedVar(window);
#endif
    }

    wxString m_path;
    std::set<wxString> m_seen;
};
} // namespace

void clUICheck::Start()
{
    wxString path;
    if (wxGetEnv("CODELITE_UI_CHECK", &path) && !path.empty()) {
        static Checker* checker = new Checker(path); // never deleted: used until the end of the program
        checker->Start(1000);
    }
}
