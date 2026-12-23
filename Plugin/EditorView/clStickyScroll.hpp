#pragma once

#include "codelite_exports.h"

#include <vector>
#include <wx/stc/stc.h>
#include <wx/weakref.h>
#include <wx/window.h>

/// Sticky scroll: shows the first line of the blocks (namespace, class, function, loop...) that contain the top of the
/// editor. A click on a line goes to it.
///
/// This window is placed over the top of the editor. It is not a child of the editor: Scintilla moves its child windows
/// when it scrolls. It deletes itself when the editor is destroyed.
class WXDLLIMPEXP_SDK clStickyScroll : public wxWindow
{
public:
    /// `parent` is a window that contains `ctrl`, directly or not. It must not be a notebook, because a notebook shows
    /// its children as pages
    clStickyScroll(wxWindow* parent, wxStyledTextCtrl* ctrl);
    ~clStickyScroll() override;

    void SetEnabled(bool enabled);

    /// The colours, the fonts or the margins changed
    void UpdateStyles();

private:
    void OnEditorUpdateUI(wxStyledTextEvent& event);
    void OnEditorModified(wxStyledTextEvent& event);
    void OnEditorZoom(wxStyledTextEvent& event);
    void OnEditorDestroyed(wxWindowDestroyEvent& event);
    void OnIdle(wxIdleEvent& event);
    void OnPaint(wxPaintEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    void OnMouseWheel(wxMouseEvent& event);

    void DoUpdate();
    std::vector<int> FindLines() const;
    void DrawLine(wxDC& dc, int line, int y, int height);
    int GetMarginsWidth() const;
    /// The top of the peek view in the editor, or wxNOT_FOUND
    int GetPeekViewTop() const;

    wxWeakRef<wxStyledTextCtrl> m_ctrl;
    bool m_enabled = false;
    bool m_dirty = true;
    std::vector<int> m_lines;
    wxRect m_editorRect;
    int m_peekTop = wxNOT_FOUND;
};
