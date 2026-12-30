#include "DebugConsolePanel.hpp"

#include "ColoursAndFontsManager.h"
#include "clSystemSettings.h"
#include "event_notifier.h"

#include <wx/sizer.h>

wxDEFINE_EVENT(wxEVT_DEBUG_CONSOLE_EXECUTE, clCommandEvent);

DebugConsolePanel::DebugConsolePanel(wxWindow* parent, const wxString& hint)
    : wxPanel(parent)
{
    SetSizer(new wxBoxSizer(wxVERTICAL));
    m_output = new wxStyledTextCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
    m_input = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
    m_input->SetHint(hint);
    m_input->SetToolTip(hint);
    GetSizer()->Add(m_output, 1, wxEXPAND);
    GetSizer()->Add(m_input, 0, wxEXPAND | wxALL, FromDIP(2));

    ApplyTheme();
    m_output->SetEditable(false);
    m_output->SetWrapMode(wxSTC_WRAP_WORD);

    m_input->Bind(wxEVT_TEXT_ENTER, &DebugConsolePanel::OnEnter, this);
    m_input->Bind(wxEVT_KEY_DOWN, &DebugConsolePanel::OnKeyDown, this);
    EventNotifier::Get()->Bind(wxEVT_SYS_COLOURS_CHANGED, &DebugConsolePanel::OnThemeChanged, this);
}

DebugConsolePanel::~DebugConsolePanel()
{
    EventNotifier::Get()->Unbind(wxEVT_SYS_COLOURS_CHANGED, &DebugConsolePanel::OnThemeChanged, this);
}

void DebugConsolePanel::ApplyTheme()
{
    auto lexer = ColoursAndFontsManager::Get().GetLexer("text");
    if (lexer) {
        lexer->Apply(m_output);
    }
    for (int margin = 0; margin < m_output->GetMarginCount(); ++margin) {
        m_output->SetMarginWidth(margin, 0);
    }
}

void DebugConsolePanel::OnThemeChanged(clCommandEvent& event)
{
    event.Skip();
    ApplyTheme();
}

void DebugConsolePanel::AddLine(const wxString& line)
{
    m_output->SetEditable(true);
    m_output->AppendText(line + "\n");
    m_output->SetEditable(false);
    m_output->ScrollToEnd();
}

void DebugConsolePanel::Clear()
{
    m_output->SetEditable(true);
    m_output->ClearAll();
    m_output->SetEditable(false);
}

void DebugConsolePanel::AddResult(const wxString& text, bool is_error)
{
    wxString line = text;
    line.Trim();
    if (line.empty()) {
        return;
    }
    AddLine(is_error ? _("Error: ") + line : line);
}

void DebugConsolePanel::OnEnter(wxCommandEvent& event)
{
    wxUnusedVar(event);
    wxString line = m_input->GetValue();
    line.Trim().Trim(false);
    if (line.empty()) {
        return;
    }

    if (m_history.empty() || m_history.Last() != line) {
        m_history.Add(line);
    }
    m_history_pos = m_history.size();
    m_input->Clear();
    AddLine("> " + line);

    clCommandEvent execute_event(wxEVT_DEBUG_CONSOLE_EXECUTE);
    execute_event.SetEventObject(this);
    execute_event.SetString(line);
    GetEventHandler()->ProcessEvent(execute_event);
}

void DebugConsolePanel::OnKeyDown(wxKeyEvent& event)
{
    const int key = event.GetKeyCode();
    if (key == WXK_UP && m_history_pos > 0) {
        --m_history_pos;
    } else if (key == WXK_DOWN && m_history_pos < m_history.size()) {
        ++m_history_pos;
    } else {
        event.Skip();
        return;
    }
    m_input->ChangeValue(m_history_pos < m_history.size() ? m_history.Item(m_history_pos) : wxString());
    m_input->SetInsertionPointEnd();
}
