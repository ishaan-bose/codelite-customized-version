#pragma once

#include "codelite_exports.h"

#include <wx/string.h>
#include <wx/version.h>

/// What a tab shows besides its label and its icon
struct WXDLLIMPEXP_SDK clTabState {
    bool preview = false;  // a file that is only looked at: the label is in italics
    bool modified = false; // a dot instead of the X
    bool hidden = false;   // the tab takes no space, until it is the current one
    int count = 0;         // a number behind the label, for example the number of problems
    wxString description;  // grey text behind the label, for example the folder of the file

    bool operator==(const clTabState& other) const = default;
};

#if wxCHECK_VERSION(3, 3, 0)

#include <wx/aui/auibook.h>
#include <wx/aui/tabart.h>
#include <wx/colour.h>

/// Draws the tabs of all the notebooks: flat, with the colours of the program and with a large X.
class WXDLLIMPEXP_SDK clTabArt : public wxAuiTabArtBase
{
public:
    enum class Kind {
        kEditors, // the files: the current tab has the colour of the code editor
        kPanel,   // tabs with text and a line under (or above) the current one
    };

    /// Buttons at the right of the tabs, besides the ones of wxAuiNotebook. The icon is a name of clBitmaps
    static constexpr int BUTTON_MORE = wxAUI_BUTTON_CUSTOM1;
    static constexpr int BUTTON_MAXIMISE = wxAUI_BUTTON_CUSTOM2;
    static constexpr int BUTTON_CLOSE_PANEL = wxAUI_BUTTON_CUSTOM3;

    /// `accent`: the colour of the line of the current tab, or an invalid colour for the one of the program
    clTabArt(wxAuiNotebook* book, Kind kind, const wxColour& accent = wxNullColour);
    ~clTabArt() override = default;

    wxAuiTabArt* Clone() override { return new clTabArt(*this); }
    void SetColour(const wxColour& colour) override;
    void SetActiveColour(const wxColour& colour) override;
    void DrawBackground(wxDC& dc, wxWindow* wnd, const wxRect& rect) override;
    void DrawBorder(wxDC& dc, wxWindow* wnd, const wxRect& rect) override;
    int DrawPageTab(wxDC& dc, wxWindow* wnd, wxAuiNotebookPage& page, const wxRect& rect) override;
    wxSize
    GetPageTabSize(wxReadOnlyDC& dc, wxWindow* wnd, const wxAuiNotebookPage& page, int* extent = nullptr) override;
    int GetBestTabCtrlSize(wxWindow* wnd, const wxAuiNotebookPageArray& pages, const wxSize& bitmap_size) override;
    int GetIndentSize() override { return 0; }
    void UpdateColoursFromSystem() override {}

    int GetButtonRect(wxReadOnlyDC& dc,
                      wxWindow* wnd,
                      const wxRect& in_rect,
                      int button,
                      int state,
                      int orientation,
                      wxRect* out_rect) override;
    void DrawButton(wxDC& dc,
                    wxWindow* wnd,
                    const wxRect& in_rect,
                    int button,
                    int state,
                    int orientation,
                    wxRect* out_rect) override;
    int ShowDropDown(wxWindow* wnd, const wxAuiNotebookPageArray& pages, int active) override;

private:
    clTabArt(const clTabArt& other) = default;

    struct Layout {
        int height = 0;
        int icon = 0;        // x of the icon
        int text = 0;        // x of the label
        int description = 0; // x of the grey text
        int count = 0;       // x of the count
        int button = 0;      // x of the X
        int width = 0;
        wxString text_label;        // the label, shortened when it is too long
        wxString description_label; // the grey text, shortened when it is too long
        wxString count_text;
    };
    /// The tab gets shorter texts when it would be wider than `max_width`
    Layout GetLayout(wxReadOnlyDC& dc, const wxAuiNotebookPage& page, const clTabState& state, int max_width) const;
    /// Set the positions in `layout`, using its texts
    void PlaceParts(wxReadOnlyDC& dc, const wxAuiNotebookPage& page, const clTabState& state, Layout& layout) const;
    /// The largest width of a tab in `wnd`: a tab must fit into the tab bar, or its X can not be reached
    int GetMaxTabWidth(const wxWindow* wnd) const;
    clTabState GetState(const wxAuiNotebookPage& page) const;
    static bool HasButton(const wxAuiNotebookPage& page);
    wxColour GetButtonColour(wxAuiButtonId button, wxAuiPaneButtonState state) const override;
    void DrawIcon(wxDC& dc, const wxString& name, const wxRect& rect) const;

    wxAuiNotebook* m_book = nullptr;
    Kind m_kind = Kind::kPanel;
    wxColour m_accent;
};

#endif // wxCHECK_VERSION(3, 3, 0)
