#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"

#include <vector>
#include <wx/panel.h>
#include <wx/timer.h>
#include <wx/weakref.h>

class wxBoxSizer;
class wxStaticBitmap;
class wxStaticText;

/// Shows a message, with buttons, in a small box at the bottom right of its parent. It moves away from the text cursor,
/// so the user can go on typing.
///
/// A click on a button sends wxEVT_BUTTON. If nobody handles it, the message is closed
class WXDLLIMPEXP_SDK clInfoBar : public wxPanel
{
public:
    clInfoBar(wxWindow* parent, wxWindowID winid = wxID_ANY);
    ~clInfoBar() override;

    void DisplayMessage(const wxString& message,
                        int flags = wxICON_INFORMATION,
                        const std::vector<std::pair<wxWindowID, wxString>>& buttons = {});
    void Dismiss();

private:
    void Place();
    void FitToWidth(int width);
    void OnPaint(wxPaintEvent& event);
    void OnParentSize(wxSizeEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnThemeChanged(clCommandEvent& event);
    void UpdateColours();
    void UpdateIcon();
    void RememberFocus();

    int m_flags = 0;
    wxString m_message;
    int m_wrapWidth = 0; // what the text is wrapped to, 0: not yet
    wxStaticBitmap* m_icon = nullptr;
    wxStaticText* m_text = nullptr;
    wxBoxSizer* m_buttons = nullptr;
    wxWeakRef<wxWindow> m_oldFocus; // the window that had the focus before the user clicked on a button
    wxTimer m_timer;                // follows the text cursor while the message is shown
};
