#pragma once

#include "codelite_exports.h"

#include <wx/bitmap.h>
#include <wx/gdicmn.h>
#include <wx/string.h>
#include <wx/weakref.h>
#include <wx/window.h>

/// Shows what a drag with the mouse is going to do: the area (or the line) where the thing will go, and a small label
/// that follows the mouse. Nothing here gets the mouse or the keyboard. All the positions are screen coordinates.
class WXDLLIMPEXP_SDK clDropHint
{
public:
    explicit clDropHint(wxWindow* parent);
    ~clDropHint();
    clDropHint(const clDropHint&) = delete;
    clDropHint& operator=(const clDropHint&) = delete;

    /// Shade `rect`: the thing will fill this area
    void ShowArea(const wxRect& rect);
    /// Show a line: the thing will go between two others
    void ShowLine(const wxRect& rect);
    /// Hide the area and the line. The label stays
    void HideTarget();
    /// Show or move the label. It is drawn next to `mouse`
    void ShowLabel(const wxPoint& mouse, const wxString& text, const wxBitmap& bitmap = wxNullBitmap);
    /// Hide everything
    void Hide();

private:
    class Popup;
    enum class Kind { kArea, kLine, kLabel };
    Popup* GetPopup(Kind kind);
    void ShowPopup(Kind kind, const wxRect& rect);

    wxWindow* m_parent = nullptr;
    wxWeakRef<wxWindow> m_area;
    wxWeakRef<wxWindow> m_line;
    wxWeakRef<wxWindow> m_label;
};
