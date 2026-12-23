#include "clSnippetManager.hpp"

#include "wxCodeCompletionBoxManager.h"

#include <algorithm>

clSnippetManager& clSnippetManager::Get()
{
    static clSnippetManager manager;
    return manager;
}

void clSnippetManager::Insert(wxStyledTextCtrl* ctrl, const wxString& snippet)
{
    if (!ctrl) {
        return;
    }
    // Support | for indicating where the caret should be placed
    int caret = snippet.Index('|');
    if (caret != wxNOT_FOUND) {
        wxString before = snippet.Mid(0, caret);
        wxString after = snippet.Mid(caret + 1); // Skip the |
        caret = InsertTextSimple(ctrl, before);
        SetCaretAt(ctrl, caret);
        InsertTextSimple(ctrl, after);
    } else {
        // No caret, just insert the text
        InsertTextSimple(ctrl, snippet);
    }
}

int clSnippetManager::InsertTextSimple(wxStyledTextCtrl* ctrl, const wxString& text)
{
    int curpos = wxNOT_FOUND;
    if (!ctrl->HasSelection()) {
        curpos = ctrl->GetCurrentPos();
    } else {
        curpos = std::min(ctrl->GetSelectionStart(), ctrl->GetSelectionEnd());
    }
    if (ctrl->HasSelection()) {
        ctrl->ReplaceSelection(text);
    } else {
        ctrl->InsertText(curpos, text);
    }
    // Positions are bytes, not characters
    curpos += static_cast<int>(text.utf8_str().length());
    return curpos;
}

void clSnippetManager::SetCaretAt(wxStyledTextCtrl* ctrl, int pos)
{
    ctrl->SetCurrentPos(pos);
    ctrl->SetSelectionStart(pos);
    ctrl->SetSelectionEnd(pos);
}

void clSnippetManager::InsertWithFields(wxStyledTextCtrl* ctrl, int start, int end, const wxString& snippet)
{
    if (!ctrl) {
        return;
    }
    if (m_ctrl && m_ctrl != ctrl) {
        Stop();
    }

    const int line = ctrl->LineFromPosition(start);
    const wxString line_indent =
        ctrl->GetTextRange(ctrl->PositionFromLine(line), std::min(ctrl->GetLineIndentPosition(line), start));
    const int indent_size = ctrl->GetIndent() > 0 ? ctrl->GetIndent() : ctrl->GetTabWidth();
    const wxString indent_unit = ctrl->GetUseTabs() ? wxString("\t") : wxString(' ', indent_size);
    const wxString eol = ctrl->GetEOLMode() == wxSTC_EOL_CRLF ? "\r\n"
                         : ctrl->GetEOLMode() == wxSTC_EOL_CR ? "\r"
                                                              : "\n";
    const Snippet parsed = Snippet::Parse(Snippet::Indent(snippet.ToStdString(wxConvUTF8),
                                                          eol.ToStdString(wxConvUTF8),
                                                          line_indent.ToStdString(wxConvUTF8),
                                                          indent_unit.ToStdString(wxConvUTF8)));

    ctrl->BeginUndoAction();
    // The snippets that are already active see this as text that is typed into their field
    ctrl->DeleteRange(start, end - start);
    ctrl->InsertText(start, wxString::FromUTF8(parsed.text));
    ctrl->EndUndoAction();

    if (!m_ctrl) {
        m_ctrl = ctrl;
        m_ctrl->Bind(wxEVT_STC_MODIFIED, &clSnippetManager::OnModified, this);
        m_ctrl->Bind(wxEVT_STC_UPDATEUI, &clSnippetManager::OnUpdateUI, this);
        m_ctrl->Bind(wxEVT_KEY_DOWN, &clSnippetManager::OnKeyDown, this);
        m_ctrl->Bind(wxEVT_DESTROY, &clSnippetManager::OnDestroy, this);
    }
    m_sessions.emplace_back(parsed, start);
    SelectActiveField();
    PopCompleted();
}

bool clSnippetManager::IsFieldSelected(wxStyledTextCtrl* ctrl) const
{
    if (!ctrl || ctrl != m_ctrl || m_sessions.empty()) {
        return false;
    }
    const auto fields = m_sessions.back().GetActive();
    const SnippetRange selection{ctrl->GetSelectionStart(), ctrl->GetSelectionEnd()};
    return selection.end > selection.start && std::ranges::find(fields, selection) != fields.end();
}

void clSnippetManager::Stop()
{
    m_sessions.clear();
    if (m_ctrl) {
        m_ctrl->Unbind(wxEVT_STC_MODIFIED, &clSnippetManager::OnModified, this);
        m_ctrl->Unbind(wxEVT_STC_UPDATEUI, &clSnippetManager::OnUpdateUI, this);
        m_ctrl->Unbind(wxEVT_KEY_DOWN, &clSnippetManager::OnKeyDown, this);
        m_ctrl->Unbind(wxEVT_DESTROY, &clSnippetManager::OnDestroy, this);
        m_ctrl = nullptr;
    }
}

void clSnippetManager::SelectActiveField()
{
    // A field that is used more than once has a selection for each use, so the user types in all of them
    const auto fields = m_sessions.back().GetActive();
    m_ctrl->SetSelection(fields.front().start, fields.front().end);
    for (size_t i = 1; i < fields.size(); ++i) {
        m_ctrl->AddSelection(fields[i].end, fields[i].start);
    }
    if (fields.size() > 1) {
        m_ctrl->SetMainSelection(0);
    }
    m_ctrl->ChooseCaretX();
}

void clSnippetManager::PopCompleted()
{
    // The last field is the end of a snippet, but the snippet around it (if any) is still active
    if (!m_sessions.empty() && m_sessions.back().IsLast()) {
        m_sessions.pop_back();
    }
    if (m_sessions.empty()) {
        Stop();
    }
}

void clSnippetManager::OnModified(wxStyledTextEvent& event)
{
    event.Skip();
    const int type = event.GetModificationType();
    for (auto& session : m_sessions) {
        if (type & wxSTC_MOD_INSERTTEXT) {
            session.OnInserted(event.GetPosition(), event.GetLength());
        } else if (type & wxSTC_MOD_DELETETEXT) {
            session.OnDeleted(event.GetPosition(), event.GetLength());
        }
    }
    // OnUpdateUI() stops when this was the last one: do not unbind while the event is sent
    std::erase_if(m_sessions, [](const SnippetSession& session) { return session.IsGone(); });
}

void clSnippetManager::OnUpdateUI(wxStyledTextEvent& event)
{
    event.Skip();
    // Stop when the caret leaves the snippet, or when the snippet is gone (e.g. after an undo)
    const int caret = m_ctrl->GetCurrentPos();
    while (!m_sessions.empty() && (!m_sessions.back().Contains(caret) ||
                                   m_sessions.back().GetRange().start == m_sessions.back().GetRange().end)) {
        m_sessions.pop_back();
    }
    if (m_sessions.empty()) {
        Stop();
    }
}

void clSnippetManager::OnKeyDown(wxKeyEvent& event)
{
    const bool is_tab =
        event.GetKeyCode() == WXK_TAB && (event.GetModifiers() == wxMOD_NONE || event.GetModifiers() == wxMOD_SHIFT);
    // The code completion box uses these keys too, and it goes first
    if (m_sessions.empty() || wxCodeCompletionBoxManager::Get().IsShown() ||
        (!is_tab && event.GetKeyCode() != WXK_ESCAPE)) {
        event.Skip();
        return;
    }

    if (!is_tab) {
        event.Skip();
        Stop();
        return;
    }

    MoveToField(m_ctrl, !event.ShiftDown());
}

bool clSnippetManager::MoveToField(wxStyledTextCtrl* ctrl, bool forward)
{
    if (!ctrl || ctrl != m_ctrl || m_sessions.empty()) {
        return false;
    }

    if (forward) {
        m_sessions.back().Next();
    } else {
        m_sessions.back().Previous();
    }
    SelectActiveField();
    PopCompleted();
    return true;
}

void clSnippetManager::OnDestroy(wxWindowDestroyEvent& event)
{
    event.Skip();
    if (event.GetEventObject() == m_ctrl) {
        Stop();
    }
}
