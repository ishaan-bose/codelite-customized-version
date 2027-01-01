#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"

#include <wx/arrstr.h>
#include <wx/panel.h>
#include <wx/stc/stc.h>
#include <wx/textctrl.h>

/// Sent by DebugConsolePanel when the user enters a line. GetString() is the line
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_DEBUG_CONSOLE_EXECUTE, clCommandEvent);

/// The "Debug Console": an output view with an input line. The owner evaluates the input (see
/// wxEVT_DEBUG_CONSOLE_EXECUTE) and adds the result
class WXDLLIMPEXP_SDK DebugConsolePanel : public wxPanel
{
public:
    DebugConsolePanel(wxWindow* parent, const wxString& hint);
    ~DebugConsolePanel() override;

    void AddResult(const wxString& text, bool is_error);
    /// Remove the output. The history of entered lines is kept
    void Clear();

private:
    void OnEnter(wxCommandEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnThemeChanged(clCommandEvent& event);
    void AddLine(const wxString& line);
    void ApplyTheme();

    wxStyledTextCtrl* m_output = nullptr;
    wxTextCtrl* m_input = nullptr;
    wxArrayString m_history;
    size_t m_history_pos = 0;
};
