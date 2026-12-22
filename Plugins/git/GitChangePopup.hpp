#pragma once

#include "Diff/clLineDiff.hpp"

#include <wx/popupwin.h>
#include <wx/stc/stc.h>

/// A small window that shows the old text of a change. The buttons send wxEVT_BUTTON to this window, with the ids:
/// wxID_UNDO (revert), wxID_COPY, wxID_BACKWARD and wxID_FORWARD
class GitChangePopup : public wxPopupTransientWindow
{
public:
    GitChangePopup(wxStyledTextCtrl* editor,
                   const wxString& path,
                   const LineDiff::Hunk& hunk,
                   const wxString& old_text,
                   int hunk_index,
                   int hunk_count);
    ~GitChangePopup() override = default;

    int GetHunkIndex() const { return m_hunkIndex; }
    const wxString& GetOldText() const { return m_oldText; }

protected:
    void OnDismiss() override;
    void OnKey(wxKeyEvent& event);
    void OnEditorModified(wxStyledTextEvent& event);

private:
    int m_hunkIndex = 0;
    wxString m_oldText;
};
