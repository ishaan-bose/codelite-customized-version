#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"

#include <vector>
#include <wx/bitmap.h>
#include <wx/control.h>
#include <wx/menu.h>

/// One line with the parts of a path ("folder > file > function") and, at the right, a message in grey.
/// A click on a part sends wxEVT_BREADCRUMB_CLICKED, GetInt() is the index of the part
class WXDLLIMPEXP_SDK clBreadcrumbs : public wxControl
{
public:
    struct Part {
        wxString text;
        wxBitmap bitmap;
        wxString tooltip;
    };

    clBreadcrumbs(wxWindow* parent);
    ~clBreadcrumbs() override = default;

    void SetParts(const std::vector<Part>& parts);
    void SetMessage(const wxString& message);
    const wxString& GetMessage() const { return m_message; }

    /// Show `menu` below a part
    void ShowMenu(wxMenu& menu, size_t index);

protected:
    wxSize DoGetBestClientSize() const override;

private:
    void OnPaint(wxPaintEvent& event);
    void OnMotion(wxMouseEvent& event);
    void OnLeave(wxMouseEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    int HitTest(const wxPoint& point) const;
    void SetHovered(int index);

    std::vector<Part> m_parts;
    std::vector<wxRect> m_rects; // The visible parts, empty when a part is not visible
    wxString m_message;
    int m_hovered = wxNOT_FOUND;
};

wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_BREADCRUMB_CLICKED, wxCommandEvent);
