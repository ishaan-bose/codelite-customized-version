#include "wxCodeCompletionBoxManager.h"

#include "LSP/LSPManager.hpp"
#include "cc_box_tip_window.h"
#include "clSTCHelper.hpp"
#include "clSnippetManager.hpp"
#include "codelite_events.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"

#include <algorithm>
#include <functional>
#include <wx/app.h>
#include <wx/stc/stc.h>
#include <wx/xrc/xmlres.h>

namespace
{
std::unordered_set<wxChar> delimiters = {':', '@',  '!', ' ', '\t', '.', '\\', '+', '*', '-', '<',
                                         '>', '[',  ']', '(', ')',  '{', '}',  '=', '%', '#', '^',
                                         '&', '\'', '"', '/', '|',  ',', '~',  ';', '`'};

int GetWordStartPos(wxStyledTextCtrl* ctrl, int from, const std::unordered_set<wxChar>& allowed_delims = {})
{
    int lineNumber = ctrl->LineFromPosition(from);
    int lineStartPos = ctrl->PositionFromLine(lineNumber);
    if (from == lineStartPos) {
        return from;
    }

    // when we start the loop from is ALWAYS  greater than lineStartPos
    while (from >= lineStartPos) {
        --from;
        if (from < lineStartPos) {
            ++from;
            break;
        }

        wxChar ch = ctrl->GetCharAt(from);
        if (allowed_delims.count(ch)) {
            continue;
        }

        if (delimiters.count(ch)) {
            from++;
            break;
        }
    }
    return from;
}

/// Is `line` (without the white space around it) a line of the document?
bool HasLine(wxStyledTextCtrl* ctrl, const wxString& line)
{
    int pos = 0;
    while (true) {
        pos = ctrl->FindText(pos, ctrl->GetLength(), line, wxSTC_FIND_MATCHCASE);
        if (pos == wxNOT_FOUND) {
            return false;
        }
        wxString text = ctrl->GetLine(ctrl->LineFromPosition(pos));
        if (text.Trim().Trim(false) == line) {
            return true;
        }
        ++pos;
    }
}

/// Apply the edits of a completion that are not at the caret, for example an `#include` line. The edits between `start`
/// and `caret` are ignored: this is the text that the completion replaces
/// @return the number of lines that were added above the first visible line
int ApplyAdditionalEdits(wxStyledTextCtrl* ctrl, const std::vector<LSP::TextEdit>& edits, int start, int caret)
{
    struct Edit {
        int start = 0;
        int end = 0;
        wxString text;
    };
    std::vector<Edit> sorted_edits;
    const int first_visible_line = ctrl->DocLineFromVisible(ctrl->GetFirstVisibleLine());
    for (const auto& edit : edits) {
        Edit e{clSTCHelper::PositionFromLSP(ctrl, edit.GetRange().GetStart()),
               clSTCHelper::PositionFromLSP(ctrl, edit.GetRange().GetEnd()),
               edit.GetNewText()};
        if (e.end > start && e.start < caret) {
            continue;
        }

        // The server may not know yet about a line that was just added
        wxString line = e.text;
        line.Trim().Trim(false);
        if (line.StartsWith("#include") && !line.Contains("\n") && HasLine(ctrl, line)) {
            continue;
        }

        e.text.Replace("\r\n", "\n");
        if (ctrl->GetEOLMode() == wxSTC_EOL_CRLF) {
            e.text.Replace("\n", "\r\n");
        }
        sorted_edits.push_back(e);
    }

    // From the end to the start, so an edit does not move the edits after it. Edits at the same position are applied
    // last one first, which keeps their order
    std::ranges::reverse(sorted_edits);
    std::ranges::stable_sort(sorted_edits, std::greater<>{}, &Edit::start);

    int lines_added_above = 0;
    for (const auto& edit : sorted_edits) {
        const int line = ctrl->LineFromPosition(edit.start);
        const int line_count = ctrl->GetLineCount();
        ctrl->SetTargetRange(edit.start, edit.end);
        ctrl->ReplaceTarget(edit.text);
        if (line < first_visible_line) {
            lines_added_above += ctrl->GetLineCount() - line_count;
        }
    }
    return lines_added_above;
}

struct wxCodeCompletionClientData : public wxClientData {
    bool m_connected;
    wxCodeCompletionClientData()
        : m_connected(false)
    {
    }
    ~wxCodeCompletionClientData() override = default;
};
} // namespace

wxCodeCompletionBoxManager::wxCodeCompletionBoxManager()
    : m_box(nullptr)
    , m_stc(nullptr)
{

    EventNotifier::Get()->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &wxCodeCompletionBoxManager::OnDismissBox, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CLOSING, &wxCodeCompletionBoxManager::OnDismissBox, this);
    EventNotifier::Get()->Bind(wxEVT_ALL_EDITORS_CLOSING, &wxCodeCompletionBoxManager::OnDismissBox, this);

    EventNotifier::Get()->Bind(wxEVT_LSP_COMPLETION_RESOLVED, &wxCodeCompletionBoxManager::OnLateEdits, this);

    wxTheApp->Bind(wxEVT_STC_MODIFIED, &wxCodeCompletionBoxManager::OnStcModified, this);
    wxTheApp->Bind(wxEVT_STC_CHARADDED, &wxCodeCompletionBoxManager::OnStcCharAdded, this);
    wxTheApp->Bind(wxEVT_ACTIVATE_APP, &wxCodeCompletionBoxManager::OnAppActivate, this);
}

wxCodeCompletionBoxManager::~wxCodeCompletionBoxManager()
{
    DestroyCurrent();
    EventNotifier::Get()->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &wxCodeCompletionBoxManager::OnDismissBox, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CLOSING, &wxCodeCompletionBoxManager::OnDismissBox, this);
    EventNotifier::Get()->Unbind(wxEVT_ALL_EDITORS_CLOSING, &wxCodeCompletionBoxManager::OnDismissBox, this);

    EventNotifier::Get()->Unbind(wxEVT_LSP_COMPLETION_RESOLVED, &wxCodeCompletionBoxManager::OnLateEdits, this);

    wxTheApp->Unbind(wxEVT_STC_MODIFIED, &wxCodeCompletionBoxManager::OnStcModified, this);
    wxTheApp->Unbind(wxEVT_STC_CHARADDED, &wxCodeCompletionBoxManager::OnStcCharAdded, this);
    wxTheApp->Unbind(wxEVT_ACTIVATE_APP, &wxCodeCompletionBoxManager::OnAppActivate, this);
}

static wxCodeCompletionBoxManager* manager = nullptr;
wxCodeCompletionBoxManager& wxCodeCompletionBoxManager::Get()
{
    if (!manager) {
        manager = new wxCodeCompletionBoxManager();
    }
    return *manager;
}

namespace
{
const wxString valid_chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890_.>@$:/";

bool CheckCtrlPosition(wxStyledTextCtrl* ctrl, int startPos, size_t flags)
{
    if (flags & wxCodeCompletionBox::kAlwaysShow) {
        return true;
    }

    // if the box is about to be shown on a different line or near a whitespace
    // return false
    int start_pos = startPos == wxNOT_FOUND ? ctrl->GetCurrentPos() : startPos;
    if (start_pos <= 0 || start_pos > ctrl->GetLastPosition()) {
        return false;
    }
    int prev_char = ctrl->GetCharAt(ctrl->PositionBefore(start_pos));
    wxString prev_char_str;
    prev_char_str << (char)prev_char;
    if (prev_char_str.find_first_of(valid_chars) != std::string::npos) {
        return true;
    }
    return false;
}

wxCodeCompletionBox* InitialiseBox(
    wxCodeCompletionBox* box, size_t flags, int startPos, wxEvtHandler* eventObject, const wxSize& control_size)
{
    if (box) {
        box->Reset(eventObject);
    } else {
        box = new wxCodeCompletionBox(wxTheApp->GetTopWindow(), eventObject);
    }
    box->SetFlags(flags);
    box->SetStartPos(startPos);
    if (control_size.GetHeight() != wxNOT_FOUND || control_size.GetWidth() != wxNOT_FOUND) {
        box->SetSizeHints(control_size);
        box->SetSize(control_size);
    }
    return box;
}
} // namespace

void wxCodeCompletionBoxManager::ShowCompletionBox(wxStyledTextCtrl* ctrl,
                                                   const LSP::CompletionItem::Vec_t& completions,
                                                   size_t flags,
                                                   int startPos,
                                                   wxEvtHandler* eventObject,
                                                   const wxSize& control_size)
{
    // The user asked for it (Ctrl+Space): show it everywhere, also after a white space
    const bool check_position = !(flags & wxCodeCompletionBox::kTriggerUser);
    if (!ctrl || completions.empty() || (check_position && !CheckCtrlPosition(ctrl, startPos, flags))) {
        DestroyCurrent();
        return;
    }

    if (m_box && m_box->IsShown() && m_box->m_isLSP && m_box->m_stc == ctrl && startPos == wxNOT_FOUND &&
        m_box->m_startPos == ctrl->WordStartPosition(ctrl->GetCurrentPos(), true)) {
        // New entries for the word that is being typed
        m_box->UpdateEntries(completions, flags & wxCodeCompletionBox::kIncomplete);
        return;
    }
    m_box = InitialiseBox(m_box, flags, startPos, eventObject, control_size);
    m_stc = ctrl;
    CallAfter(&wxCodeCompletionBoxManager::DoShowCCBoxLSPItems, completions);
}

void wxCodeCompletionBoxManager::ShowCompletionBox(wxStyledTextCtrl* ctrl,
                                                   const TagEntryPtrVector_t& tags,
                                                   size_t flags,
                                                   int startPos,
                                                   wxEvtHandler* eventObject,
                                                   const wxSize& control_size)
{
    if (!ctrl || tags.empty() || !CheckCtrlPosition(ctrl, startPos, flags)) {
        DestroyCurrent();
        return;
    }

    m_box = InitialiseBox(m_box, flags, startPos, eventObject, control_size);
    m_stc = ctrl;
    CallAfter(&wxCodeCompletionBoxManager::DoShowCCBoxTags, tags);
}

void wxCodeCompletionBoxManager::ShowCompletionBox(wxStyledTextCtrl* ctrl,
                                                   const wxCodeCompletionBoxEntry::Vec_t& entries,
                                                   size_t flags,
                                                   int startPos,
                                                   wxEvtHandler* eventObject,
                                                   const wxSize& control_size)
{
    if (!ctrl || entries.empty() || !CheckCtrlPosition(ctrl, startPos, flags)) {
        DestroyCurrent();
        return;
    }

    m_box = InitialiseBox(m_box, flags, startPos, eventObject, control_size);
    m_stc = ctrl;
    CallAfter(&wxCodeCompletionBoxManager::DoShowCCBoxEntries, entries);
}

void wxCodeCompletionBoxManager::ShowCompletionBox(wxStyledTextCtrl* ctrl,
                                                   const wxCodeCompletionBoxEntry::Vec_t& entries,
                                                   const wxCodeCompletionBox::BmpVec_t& bitmaps,
                                                   size_t flags,
                                                   int startPos,
                                                   wxEvtHandler* eventObject,
                                                   const wxSize& control_size)
{
    if (!ctrl || entries.empty() || !CheckCtrlPosition(ctrl, startPos, flags)) {
        DestroyCurrent();
        return;
    }

    m_box = InitialiseBox(m_box, flags, startPos, eventObject, control_size);
    m_box->SetBitmaps(bitmaps);
    m_stc = ctrl;
    CallAfter(&wxCodeCompletionBoxManager::DoShowCCBoxEntries, entries);
}

void wxCodeCompletionBoxManager::DestroyCCBox()
{
    if (m_box) {
        if (m_box->IsShown()) {
            m_box->Hide();
        }
        m_box->Destroy();
    }
    m_box = nullptr;
    m_stc = nullptr;
}

void wxCodeCompletionBoxManager::DestroyCurrent()
{
    clDEBUG() << "DestroyCurrent() is called" << endl;
    DestroyCCBox();
}

void wxCodeCompletionBoxManager::InsertSelection(wxCodeCompletionBoxEntry::Ptr_t match, bool userTriggered)
{
    IManager* manager = ::clGetManager();
    IEditor* editor = manager->GetActiveEditor();
    wxString entryText = match->GetInsertText();
    wxString entryLabel = match->GetText();
    if (!editor) {
        return;
    }

    wxStyledTextCtrl* ctrl = editor->GetCtrl();
    if (match->IsLSPSnippet() || match->GetInsertRange().IsOk() || !match->GetAdditionalEdits().empty()) {
        InsertLSPSelection(ctrl, *match);
        return;
    }

    if (entryText.StartsWith(".")) {
        entryText.Remove(0, 1);
    }

    int start = wxNOT_FOUND, end = wxNOT_FOUND;
    std::vector<std::pair<int, int>> ranges;
    std::unordered_set<wxChar> allowed_delims = {};
    if (entryText.Contains("'")) {
        allowed_delims.insert('\'');
    }

    if (entryText.Contains(".")) {
        allowed_delims.insert('.');
    }

    if (ctrl->GetSelections() > 1) {
        for (int i = 0; i < ctrl->GetSelections(); ++i) {
            int nStart = GetWordStartPos(ctrl, ctrl->GetSelectionNCaret(i), allowed_delims);
            int nEnd = ctrl->GetSelectionNCaret(i);
            ranges.push_back(std::make_pair(nStart, nEnd));
        }
        std::sort(ranges.begin(), ranges.end(), [&](const std::pair<int, int>& e1, const std::pair<int, int>& e2) {
            return e1.first < e2.first;
        });
    } else {
        // Default behaviour: remove the partial text from the editor and replace it
        // with the selection
        start = GetWordStartPos(ctrl, ctrl->GetCurrentPos(), allowed_delims);
        end = ctrl->GetCurrentPos();
        ctrl->SetSelection(start, end);
    }

    if (match->IsSnippet()) {
        clSnippetManager::Get().Insert(editor->GetCtrl(), match->GetInsertText());

    } else if (match->IsFunction()) {
        // If the user triggered this insertion, invoke the function auto complete
        if (userTriggered) {
            // a function like
            wxString textToInsert = entryText.BeforeFirst('(');

            // Build the function signature
            wxString funcSig = match->GetSignature();
            bool userProvidedSignature = (match->GetText().Find("(") != wxNOT_FOUND);

            if (!ranges.empty()) {
                // Multiple carets
                int offset = 0;
                const int length = static_cast<int>(textToInsert.utf8_str().length()); // in bytes
                for (size_t i = 0; i < ranges.size(); ++i) {
                    int from = ranges.at(i).first;
                    int to = ranges.at(i).second;
                    from += offset;
                    to += offset;
                    // Once we enter that text into the editor, it will change the original
                    // offsets (in most cases the entered text is larger than that typed text)
                    offset += length - (to - from);
                    ctrl->Replace(from, to, textToInsert);
                    ctrl->SetSelectionNStart(i, from + length);
                    ctrl->SetSelectionNEnd(i, from + length);
                }
            } else {
                ctrl->ReplaceSelection(textToInsert);
                if (!userProvidedSignature || (!funcSig.IsEmpty() && (funcSig != "()"))) {

                    // Place the caret between the parenthesis
                    int caretPos = start + static_cast<int>(textToInsert.utf8_str().length());

                    ctrl->SetCurrentPos(caretPos);
                    ctrl->SetSelection(caretPos, caretPos);
                }
            }
        } else {
            ctrl->SetSelectionStart(ctrl->GetCurrentPos());
            ctrl->SetSelectionEnd(ctrl->GetCurrentPos());
        }

    } else {
        if (!ranges.empty()) {
            // Multiple carets
            int offset = 0;
            const int length = static_cast<int>(entryText.utf8_str().length()); // in bytes
            for (size_t i = 0; i < ranges.size(); ++i) {
                int from = ranges.at(i).first;
                int to = ranges.at(i).second;
                from += offset;
                to += offset;
                // Once we enter that text into the editor, it will change the original
                // offsets (in most cases the entered text is larger than that typed text)
                offset += length - (to - from);
                ctrl->Replace(from, to, entryText);
                ctrl->SetSelectionNStart(i, from + length);
                ctrl->SetSelectionNEnd(i, from + length);
            }
        } else {
            // Default
            ctrl->ReplaceSelection(entryText);
        }
    }
}

void wxCodeCompletionBoxManager::InsertLSPSelection(wxStyledTextCtrl* ctrl, const wxCodeCompletionBoxEntry& entry)
{
    const int first_visible_line = ctrl->GetFirstVisibleLine();
    int caret = ctrl->GetCurrentPos();
    const int caret_line = ctrl->LineFromPosition(caret);
    const int word_start = ctrl->WordStartPosition(caret, true);

    // The text to replace may start before the word: `.` is replaced with `->`. It always ends at the caret, because
    // the user may have typed more since the server answered
    int start = word_start;
    if (entry.GetInsertRange().IsOk() && entry.GetInsertRange().GetStart().GetLine() == caret_line) {
        const int edit_start = clSTCHelper::PositionFromLSP(ctrl, entry.GetInsertRange().GetStart());
        if (edit_start <= caret) {
            start = edit_start;
        }
    }
    const int before_word = std::max(0, word_start - start);

    m_lateEdits = {};
    if (entry.HasLazyEdits()) {
        // The user was faster than the server. Ask before the text changes: the server answers only for the same text
        if (!entry.GetResolveJson().empty()) {
            LSP::Manager::GetInstance().ResolveCompletion(clGetManager()->GetActiveEditor(), entry.GetResolveJson());
        }
        m_lateEdits = {ctrl, entry.GetText(), ctrl->GetTextRange(0, start)};
    }

    ctrl->BeginUndoAction();
    const int lines_added_above = ApplyAdditionalEdits(ctrl, entry.GetAdditionalEdits(), start, caret);
    const int shift = ctrl->GetCurrentPos() - caret;
    start += shift;
    caret += shift;

    wxString text = entry.GetInsertText();
    bool is_snippet = entry.IsLSPSnippet();
    const bool has_multiple_carets = ctrl->GetSelections() > 1;
    if (is_snippet && (has_multiple_carets || (entry.IsFunction() && ctrl->GetCharAt(caret) == '('))) {
        // Fields work with one caret only. And when the arguments are already there, only the name is needed
        text = wxString::FromUTF8(Snippet::Parse(text.ToStdString(wxConvUTF8)).text);
        if (entry.IsFunction()) {
            text = text.BeforeFirst('(').BeforeFirst('<');
        }
        is_snippet = false;
    }

    if (is_snippet) {
        clSnippetManager::Get().InsertWithFields(ctrl, start, caret, text);
    } else if (has_multiple_carets) {
        for (int i = 0; i < ctrl->GetSelections(); ++i) {
            const int to = ctrl->GetSelectionNCaret(i);
            const int from = std::max(0, ctrl->WordStartPosition(to, true) - before_word);
            ctrl->SetTargetRange(from, to);
            ctrl->ReplaceTarget(text);
            const int new_caret = ctrl->GetTargetEnd();
            ctrl->SetSelectionNAnchor(i, new_caret);
            ctrl->SetSelectionNCaret(i, new_caret);
        }
    } else {
        // `#include <vec|>`: the entry is `vector>`, do not add a second `>`
        if (!text.empty() && (text.Last() == '>' || text.Last() == '"') &&
            ctrl->GetCharAt(caret) == static_cast<int>(text.Last().GetValue())) {
            ++caret;
        }
        ctrl->SetTargetRange(start, caret);
        ctrl->ReplaceTarget(text);
        const int new_caret = ctrl->GetTargetEnd();
        ctrl->SetSelection(new_caret, new_caret);
        ctrl->ChooseCaretX();
    }
    ctrl->EndUndoAction();

    // Lines that are added above the view must not move the text on the screen
    if (lines_added_above > 0 && first_visible_line > 0) {
        ctrl->SetFirstVisibleLine(first_visible_line + lines_added_above);
    }
    ctrl->EnsureCaretVisible();

    if (is_snippet && entry.IsFunction() && Snippet::Parse(text.ToStdString(wxConvUTF8)).HasFields()) {
        // The caret is on the first argument: show the function tip, as if the user typed the `(`
        wxCommandEvent tip_event{wxEVT_MENU, XRCID("function_call_tip")};
        EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(tip_event);
    } else if (text.EndsWith("/")) {
        // A folder in an #include statement: show what is in it
        wxCommandEvent complete_event{wxEVT_MENU, XRCID("complete_word")};
        EventNotifier::Get()->TopFrame()->GetEventHandler()->AddPendingEvent(complete_event);
    }
}

void wxCodeCompletionBoxManager::OnLateEdits(LSPEvent& event)
{
    event.Skip();
    if (!m_lateEdits.ctrl || event.GetCompletions().empty() ||
        event.GetCompletions()[0]->GetLabel() != m_lateEdits.label) {
        return;
    }
    const LateEdits late = m_lateEdits;
    m_lateEdits = {};
    // The positions are right only when nothing changed above the inserted text
    auto* ctrl = late.ctrl.get();
    const int length = static_cast<int>(late.text_before.utf8_str().length());
    if (ctrl->GetLength() < length || ctrl->GetTextRange(0, length) != late.text_before) {
        return;
    }
    std::vector<LSP::TextEdit> edits;
    for (const auto& edit : event.GetCompletions()[0]->GetAdditionalText()) {
        if (clSTCHelper::PositionFromLSP(ctrl, edit->GetRange().GetEnd()) <= length) {
            edits.push_back(*edit);
        }
    }
    const int first_visible_line = ctrl->GetFirstVisibleLine();
    ctrl->BeginUndoAction();
    const int lines_added_above = ApplyAdditionalEdits(ctrl, edits, length, length);
    ctrl->EndUndoAction();
    if (lines_added_above > 0 && first_visible_line > 0) {
        ctrl->SetFirstVisibleLine(first_visible_line + lines_added_above);
    }
}

void wxCodeCompletionBoxManager::OnStcCharAdded(wxStyledTextEvent& event)
{
    event.Skip();
    if (m_box && m_box->IsShown() && m_box->m_stc == event.GetEventObject()) {
        m_box->StcCharAdded(event);
    }
}

void wxCodeCompletionBoxManager::OnStcModified(wxStyledTextEvent& event)
{
    event.Skip();
    if (m_box && m_box->IsShown() && m_box->m_stc == event.GetEventObject()) {
        m_box->StcModified(event);
    }
}

bool wxCodeCompletionBoxManager::IsFocusElsewhere(const wxWindow* ctrl) const
{
    const wxWindow* focus = wxWindow::FindFocus();
    if (focus == nullptr || focus == ctrl) {
        return false;
    }
    // The list, or the help beside it
    const wxWindow* tip = m_box ? static_cast<const wxWindow*>(m_box->m_tipWindow) : nullptr;
    for (; focus != nullptr; focus = focus->GetParent()) {
        if (focus == m_box || (tip && focus == tip)) {
            return false;
        }
        if (focus->IsTopLevel()) {
            break;
        }
    }
    return true;
}

void wxCodeCompletionBoxManager::RestoreFocus(wxStyledTextCtrl* ctrl)
{
    if (ctrl) {
        ctrl->CallAfter([ctrl]() {
            // The user may be in another window now, for example in the find bar
            if (!wxCodeCompletionBoxManager::Get().IsFocusElsewhere(ctrl)) {
                ctrl->SetFocus();
            }
        });
    }
}

bool wxCodeCompletionBoxManager::CanShowBox()
{
    if (!m_box || !m_stc) {
        return false;
    }
    if (IsFocusElsewhere(m_stc)) {
        // The user moved on while the entries were prepared
        DestroyCCBox();
        return false;
    }
    return true;
}

void wxCodeCompletionBoxManager::OnStcKillFocus(wxFocusEvent& event)
{
    event.Skip();
    // The new window has the focus only after this event
    CallAfter([this]() {
        if (m_box && m_stc && IsFocusElsewhere(m_stc)) {
            DestroyCCBox();
        }
    });
}

void wxCodeCompletionBoxManager::DoShowCCBoxEntries(const wxCodeCompletionBoxEntry::Vec_t& entries)
{
    if (CanShowBox()) {
        m_box->ShowCompletionBox(m_stc, entries);
        DoConnectStcEventHandlers(m_stc);
    }
}

void wxCodeCompletionBoxManager::DoShowCCBoxTags(const TagEntryPtrVector_t& tags)
{
    if (CanShowBox()) {
        m_box->ShowCompletionBox(m_stc, tags);
        DoConnectStcEventHandlers(m_stc);
    }
}

void wxCodeCompletionBoxManager::OnStcKeyDown(wxKeyEvent& event)
{
    if (m_box && m_stc && m_box->IsShown() && event.GetEventObject() == m_stc) {
        m_box->StcKeyDown(event);
    } else {
        event.Skip();
    }
}

void wxCodeCompletionBoxManager::OnStcLeftDown(wxMouseEvent& event)
{
    if (m_box && m_stc && m_box->IsShown() && event.GetEventObject() == m_stc) {
        m_box->StcLeftDown(event);
    } else {
        event.Skip();
    }
}

void wxCodeCompletionBoxManager::OnDismissBox(wxCommandEvent& event)
{
    event.Skip();
    DestroyCCBox();
}

void wxCodeCompletionBoxManager::OnAppActivate(wxActivateEvent& event)
{
    event.Skip();
    CallAfter(&wxCodeCompletionBox::DoDestroy);
}

void wxCodeCompletionBoxManager::Free()
{
    // Destroy the manager, Unbinding all events
    if (manager) {
        delete manager;
        manager = nullptr;
    }
}

void wxCodeCompletionBoxManager::DoConnectStcEventHandlers(wxStyledTextCtrl* ctrl)
{
    if (ctrl) {
        // Connect the event handlers only once. We ensure that we do that only once by attaching
        // a client data to the stc control with a single member "m_connected"
        wxCodeCompletionClientData* cd = dynamic_cast<wxCodeCompletionClientData*>(ctrl->GetClientObject());
        if (cd && cd->m_connected) {
            return;
        }
        cd = new wxCodeCompletionClientData();
        cd->m_connected = true;
        ctrl->SetClientObject(cd);
        ctrl->Bind(wxEVT_KEY_DOWN, &wxCodeCompletionBoxManager::OnStcKeyDown, this);
        ctrl->Bind(wxEVT_LEFT_DOWN, &wxCodeCompletionBoxManager::OnStcLeftDown, this);
        ctrl->Bind(wxEVT_KILL_FOCUS, &wxCodeCompletionBoxManager::OnStcKillFocus, this);
    }
}

void wxCodeCompletionBoxManager::InsertSelectionTemplateFunction(const wxString& selection)
{
    IManager* manager = ::clGetManager();
    IEditor* editor = manager->GetActiveEditor();
    if (editor) {
        wxStyledTextCtrl* ctrl = editor->GetCtrl();
        // Default behviour: remove the partial text from the editor and replace it
        // with the selection
        int start = ctrl->WordStartPosition(ctrl->GetCurrentPos(), true);
        int end = ctrl->GetCurrentPos();
        ctrl->SetSelection(start, end);

        wxString entryText = selection;
        if (entryText.Find("(") != wxNOT_FOUND) {
            // a function like
            wxString textToInsert = entryText.BeforeFirst('(');
            textToInsert << "<>()";
            ctrl->ReplaceSelection(textToInsert);
            // Place the caret between the angle brackets
            int caretPos = start + static_cast<int>(textToInsert.utf8_str().length()) - 3;
            ctrl->SetCurrentPos(caretPos);
            ctrl->SetSelection(caretPos, caretPos);

        } else {
            ctrl->ReplaceSelection(entryText);
        }
    }
}

void wxCodeCompletionBoxManager::DoShowCCBoxLSPItems(const LSP::CompletionItem::Vec_t& items)
{
    if (CanShowBox()) {
        m_box->ShowCompletionBox(m_stc, items);
        DoConnectStcEventHandlers(m_stc);
    }
}
