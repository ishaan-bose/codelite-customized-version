#include "GitChangeMarkers.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "EditorView/clChangeMarkers.hpp"
#include "GitChangePopup.hpp"
#include "Keyboard/clKeyboardManager.h"
#include "cl_config.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileutils.h"
#include "git.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/app.h>
#include <wx/filename.h>
#include <wx/xrc/xmlres.h>

namespace
{
// Wait until the user stops typing
constexpr int kUpdateDelayMs = 250;
// The editor gets the focus often: do not run git each time
constexpr int kFocusIntervalMs = 2000;
constexpr size_t kMaxFileSize = 5 * 1024 * 1024;

/// The editor holds the text in UTF-8, without the BOM
std::string ConvertToUTF8(const std::string& text, wxFontEncoding encoding)
{
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        return text.substr(3);
    }
    if (!wxString::FromUTF8(text.data(), text.length()).empty() || text.empty()) {
        return text;
    }
    wxString converted;
    if (encoding != wxFONTENCODING_UTF8) {
        converted = wxString(text.data(), wxCSConv(encoding), text.length());
    }
    if (converted.empty()) {
        converted = wxString(text.data(), wxConvISO8859_1, text.length());
    }
    return converted.ToStdString(wxConvUTF8);
}
} // namespace

GitChangeMarkers::GitChangeMarkers(GitPlugin* plugin)
    : m_plugin(plugin)
    , m_timer(this)
{
    m_enabled = clConfig::Get().Read(kConfigGitChangeMarkers, true);

    Bind(wxEVT_TIMER, &GitChangeMarkers::OnTimer, this, m_timer.GetId());
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &GitChangeMarkers::OnProcessOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_STDERR, &GitChangeMarkers::OnProcessStderr, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &GitChangeMarkers::OnProcessTerminated, this);

    auto* notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &GitChangeMarkers::OnActiveEditorChanged, this);
    notifier->Bind(wxEVT_FILE_LOADED, &GitChangeMarkers::OnFileEvent, this);
    notifier->Bind(wxEVT_FILE_SAVED, &GitChangeMarkers::OnFileEvent, this);
    notifier->Bind(wxEVT_STC_GOT_FOCUS, &GitChangeMarkers::OnEditorFocus, this);
    notifier->Bind(wxEVT_CODELITE_MAINFRAME_GOT_FOCUS, &GitChangeMarkers::OnAppActivated, this);
    notifier->Bind(wxEVT_SOURCE_CONTROL_COMMIT_LOCALLY, &GitChangeMarkers::OnGitActionDone, this);
    notifier->Bind(wxEVT_SOURCE_CONTROL_PULLED, &GitChangeMarkers::OnGitActionDone, this);
    notifier->Bind(wxEVT_SOURCE_CONTROL_RESET_FILES, &GitChangeMarkers::OnGitActionDone, this);
    notifier->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &GitChangeMarkers::OnConfigChanged, this);
    notifier->Bind(wxEVT_EDITOR_CHANGES_MARGIN_CLICKED, &GitChangeMarkers::OnMarginClicked, this);

    wxTheApp->Bind(wxEVT_MENU, &GitChangeMarkers::OnNextChange, this, XRCID("git_next_change"));
    wxTheApp->Bind(wxEVT_MENU, &GitChangeMarkers::OnPreviousChange, this, XRCID("git_previous_change"));
    wxTheApp->Bind(wxEVT_MENU, &GitChangeMarkers::OnShowChange, this, XRCID("git_show_change"));
    wxTheApp->Bind(wxEVT_MENU, &GitChangeMarkers::OnRevertChange, this, XRCID("git_revert_change"));
    clKeyboardManager::Get()->AddAccelerator(_("Git"),
                                             {
                                                 {"git_next_change", _("Go to next change in the file")},
                                                 {"git_previous_change", _("Go to previous change in the file")},
                                                 {"git_show_change", _("Show the old text of the change")},
                                                 {"git_revert_change", _("Revert the change at the caret")},
                                             });
}

GitChangeMarkers::~GitChangeMarkers()
{
    auto* notifier = EventNotifier::Get();
    notifier->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &GitChangeMarkers::OnActiveEditorChanged, this);
    notifier->Unbind(wxEVT_FILE_LOADED, &GitChangeMarkers::OnFileEvent, this);
    notifier->Unbind(wxEVT_FILE_SAVED, &GitChangeMarkers::OnFileEvent, this);
    notifier->Unbind(wxEVT_STC_GOT_FOCUS, &GitChangeMarkers::OnEditorFocus, this);
    notifier->Unbind(wxEVT_CODELITE_MAINFRAME_GOT_FOCUS, &GitChangeMarkers::OnAppActivated, this);
    notifier->Unbind(wxEVT_SOURCE_CONTROL_COMMIT_LOCALLY, &GitChangeMarkers::OnGitActionDone, this);
    notifier->Unbind(wxEVT_SOURCE_CONTROL_PULLED, &GitChangeMarkers::OnGitActionDone, this);
    notifier->Unbind(wxEVT_SOURCE_CONTROL_RESET_FILES, &GitChangeMarkers::OnGitActionDone, this);
    notifier->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &GitChangeMarkers::OnConfigChanged, this);
    notifier->Unbind(wxEVT_EDITOR_CHANGES_MARGIN_CLICKED, &GitChangeMarkers::OnMarginClicked, this);

    wxTheApp->Unbind(wxEVT_MENU, &GitChangeMarkers::OnNextChange, this, XRCID("git_next_change"));
    wxTheApp->Unbind(wxEVT_MENU, &GitChangeMarkers::OnPreviousChange, this, XRCID("git_previous_change"));
    wxTheApp->Unbind(wxEVT_MENU, &GitChangeMarkers::OnShowChange, this, XRCID("git_show_change"));
    wxTheApp->Unbind(wxEVT_MENU, &GitChangeMarkers::OnRevertChange, this, XRCID("git_revert_change"));

    m_timer.Stop();
    ClosePopup();
    while (!m_files.empty()) {
        auto* ctrl = m_files.begin()->first;
        clChangeMarkers::Clear(ctrl);
        Forget(ctrl);
    }
    for (auto& [process, _] : m_requests) {
        process->Detach();
        delete process;
    }
}

void GitChangeMarkers::Forget(wxStyledTextCtrl* ctrl)
{
    if (m_files.erase(ctrl) == 0) {
        return;
    }
    ctrl->Unbind(wxEVT_STC_MODIFIED, &GitChangeMarkers::OnTextModified, this);
    ctrl->Unbind(wxEVT_DESTROY, &GitChangeMarkers::OnEditorDestroyed, this);
}

void GitChangeMarkers::OnEditorDestroyed(wxWindowDestroyEvent& event)
{
    event.Skip();
    // The event is also sent for the child windows of the editor
    for (const auto& [ctrl, _] : m_files) {
        if (event.GetEventObject() == ctrl) {
            Forget(ctrl);
            break;
        }
    }
}

void GitChangeMarkers::OnActiveEditorChanged(wxCommandEvent& event)
{
    event.Skip();
    ClosePopup();
    LoadBase(clGetManager()->GetActiveEditor());
}

void GitChangeMarkers::OnFileEvent(clCommandEvent& event)
{
    event.Skip();
    LoadBase(clGetManager()->FindEditor(event.GetFileName()));
}

void GitChangeMarkers::OnEditorFocus(clCommandEvent& event)
{
    event.Skip();
    // The user may come back from a terminal, after a "git commit"
    LoadBase(clGetManager()->GetActiveEditor(), kFocusIntervalMs);
}

void GitChangeMarkers::OnAppActivated(wxCommandEvent& event)
{
    event.Skip();
    LoadBase(clGetManager()->GetActiveEditor(), kFocusIntervalMs);
}

void GitChangeMarkers::OnGitActionDone(clSourceControlEvent& event)
{
    event.Skip();
    LoadBase(clGetManager()->GetActiveEditor());
}

void GitChangeMarkers::OnConfigChanged(wxCommandEvent& event)
{
    event.Skip();
    const bool enabled = clConfig::Get().Read(kConfigGitChangeMarkers, true);
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (m_enabled) {
        LoadBase(clGetManager()->GetActiveEditor());
        return;
    }
    ClosePopup();
    while (!m_files.empty()) {
        auto* ctrl = m_files.begin()->first;
        clChangeMarkers::Clear(ctrl);
        Forget(ctrl);
    }
}

void GitChangeMarkers::LoadBase(IEditor* editor, int min_interval_ms)
{
    if (!m_enabled || editor == nullptr || editor->IsRemoteFile()) {
        return;
    }

    // git does not follow symbolic links
    const wxFileName file{FileUtils::RealPath(editor->GetFileName().GetFullPath(), true)};
    if (!file.IsAbsolute() || !file.FileExists()) {
        return;
    }

    auto* ctrl = editor->GetCtrl();
    auto [iter, is_new] = m_files.try_emplace(ctrl);
    auto& state = iter->second;
    if (is_new) {
        state.ctrl = ctrl;
        ctrl->Bind(wxEVT_STC_MODIFIED, &GitChangeMarkers::OnTextModified, this);
        ctrl->Bind(wxEVT_DESTROY, &GitChangeMarkers::OnEditorDestroyed, this);
    }

    const wxString path = file.GetFullPath();
    const wxLongLong now = wxGetLocalTimeMillis();
    if (state.path != path) {
        // A new editor, or "Save as"
        state.path = path;
        state.has_base = false;
        state.hunks.clear();
        clChangeMarkers::Clear(ctrl);
    } else if (now - state.last_request_ms < min_interval_ms) {
        return;
    }
    state.last_request_ms = now;

    // "./" makes the path relative to the working directory, so we do not need the root of the repository
    const wxString& git = m_plugin->GetGitExecutable();
    // Any folder of the project can hold files that look like a repository without ".git". Its settings can start
    // programs, so git must not use it
    const std::vector<wxString> command{git.empty() ? wxString("git") : git,
                                        "-c",
                                        "safe.bareRepository=explicit",
                                        "cat-file",
                                        "blob",
                                        "HEAD:./" + file.GetFullName()};
    // Do not use a terminal: it can change the output
    IProcess* process = ::CreateAsyncProcess(
        this, command, IProcessCreateDefault | IProcessNoPty | IProcessRawOutput | IProcessStderrEvent, file.GetPath());
    if (process == nullptr) {
        clDEBUG() << "Failed to run git for the change markers" << endl;
        return;
    }
    m_requests[process] = {.ctrl = ctrl, .path = path};
}

void GitChangeMarkers::OnProcessOutput(clProcessEvent& event)
{
    auto iter = m_requests.find(event.GetProcess());
    if (iter != m_requests.end()) {
        iter->second.output += event.GetOutputRaw();
    }
}

void GitChangeMarkers::OnProcessStderr(clProcessEvent& event)
{
    auto iter = m_requests.find(event.GetProcess());
    if (iter != m_requests.end()) {
        iter->second.has_error = true;
    }
}

void GitChangeMarkers::OnProcessTerminated(clProcessEvent& event)
{
    auto iter = m_requests.find(event.GetProcess());
    if (iter == m_requests.end()) {
        return;
    }
    Request request = std::move(iter->second);
    m_requests.erase(iter);
    delete event.GetProcess();

    // The editor may have been closed, or it shows another file now
    auto file_iter = m_files.find(request.ctrl);
    if (file_iter == m_files.end() || file_iter->second.path != request.path) {
        return;
    }

    auto& state = file_iter->second;
    // An error: the file is not in git, or there are no commits yet. git can also print warnings, so check the output
    const bool has_base = !(request.has_error && request.output.empty()) && request.output.length() < kMaxFileSize &&
                          request.output.find('\0') == std::string::npos;
    if (!has_base) {
        state.has_base = false;
        state.base.clear();
        state.hunks.clear();
        clChangeMarkers::Clear(state.ctrl);
        return;
    }

    auto* editor = clGetManager()->FindEditor(state.path);
    state.base = ConvertToUTF8(
        request.output, editor != nullptr ? editor->GetOptions()->GetFileFontEncoding() : wxFONTENCODING_UTF8);
    state.has_base = true;
    Update(state);
}

void GitChangeMarkers::OnTextModified(wxStyledTextEvent& event)
{
    event.Skip();
    if ((event.GetModificationType() & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT)) == 0) {
        return;
    }
    for (auto& [ctrl, state] : m_files) {
        if (event.GetEventObject() == ctrl) {
            state.dirty = true;
            m_timer.StartOnce(kUpdateDelayMs);
            break;
        }
    }
}

void GitChangeMarkers::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    for (auto& [_, state] : m_files) {
        if (state.dirty) {
            Update(state);
        }
    }
}

void GitChangeMarkers::Update(FileState& state)
{
    state.dirty = false;
    if (!state.has_base) {
        return;
    }

    state.hunks.clear();
    const wxCharBuffer text = state.ctrl->GetTextRaw();
    if (text.length() < kMaxFileSize) {
        state.hunks =
            LineDiff::Diff(LineDiff::SplitLines(state.base), LineDiff::SplitLines({text.data(), text.length()}));
    }
    clChangeMarkers::Show(state.ctrl, state.hunks);
}

GitChangeMarkers::FileState* GitChangeMarkers::GetActiveState()
{
    auto* editor = clGetManager()->GetActiveEditor();
    if (editor == nullptr) {
        return nullptr;
    }
    auto iter = m_files.find(editor->GetCtrl());
    if (iter == m_files.end()) {
        return nullptr;
    }
    if (iter->second.dirty) {
        Update(iter->second);
    }
    return iter->second.hunks.empty() ? nullptr : &iter->second;
}

void GitChangeMarkers::OnMarginClicked(clEditorEvent& event)
{
    auto* state = GetActiveState();
    if (state == nullptr) {
        return;
    }
    const int index = LineDiff::FindHunkAt(state->hunks, event.GetLineNumber(), state->ctrl->GetLineCount());
    if (index != wxNOT_FOUND) {
        ShowPopup(*state, index);
    }
}

void GitChangeMarkers::OnShowChange(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (auto* state = GetActiveState()) {
        const int index =
            LineDiff::FindHunkAt(state->hunks, state->ctrl->GetCurrentLine(), state->ctrl->GetLineCount());
        if (index != wxNOT_FOUND) {
            ShowPopup(*state, index);
        }
    }
}

void GitChangeMarkers::OnRevertChange(wxCommandEvent& event)
{
    wxUnusedVar(event);
    if (auto* state = GetActiveState()) {
        const int index =
            LineDiff::FindHunkAt(state->hunks, state->ctrl->GetCurrentLine(), state->ctrl->GetLineCount());
        if (index != wxNOT_FOUND) {
            Revert(*state, index);
        }
    }
}

void GitChangeMarkers::OnNextChange(wxCommandEvent& event)
{
    wxUnusedVar(event);
    GotoChange(true);
}

void GitChangeMarkers::OnPreviousChange(wxCommandEvent& event)
{
    wxUnusedVar(event);
    GotoChange(false);
}

void GitChangeMarkers::GotoChange(bool next)
{
    auto* state = GetActiveState();
    if (state == nullptr) {
        return;
    }

    const int line = state->ctrl->GetCurrentLine();
    const int line_count = state->ctrl->GetLineCount();
    const auto& hunks = state->hunks;
    const int count = static_cast<int>(hunks.size());
    const int current = LineDiff::FindHunkAt(hunks, line, line_count);
    int index = 0;
    if (next) {
        // The first change after the caret. After the last one, start again from the top
        while (index < count &&
               (index == current || LineDiff::GetDeletedMarkerLine(hunks[index], line_count) <= line)) {
            ++index;
        }
        index = index == count ? 0 : index;
    } else {
        index = count - 1;
        while (index >= 0 && (index == current || LineDiff::GetDeletedMarkerLine(hunks[index], line_count) >= line)) {
            --index;
        }
        index = index < 0 ? count - 1 : index;
    }
    Select(*state, index);
}

void GitChangeMarkers::Select(FileState& state, int hunk_index)
{
    const int line = LineDiff::GetDeletedMarkerLine(state.hunks[hunk_index], state.ctrl->GetLineCount());
    state.ctrl->EnsureVisible(line);
    state.ctrl->GotoPos(state.ctrl->GetLineIndentPosition(line));
    state.ctrl->VerticalCentreCaret();
}

wxString GitChangeMarkers::GetOldText(const FileState& state, const LineDiff::Hunk& hunk) const
{
    const auto lines = LineDiff::SplitLines(state.base);
    const int end = std::min(hunk.base_start + hunk.base_count, static_cast<int>(lines.size()));
    wxString old_text;
    for (int i = hunk.base_start; i < end; ++i) {
        old_text << (i > hunk.base_start ? "\n" : "") << wxString::FromUTF8(lines[i].data(), lines[i].length());
    }
    return old_text;
}

void GitChangeMarkers::ShowPopup(FileState& state, int hunk_index)
{
    ClosePopup();

    auto* ctrl = state.ctrl;
    const auto& hunk = state.hunks[hunk_index];
    const wxString old_text = GetOldText(state, hunk);
    m_popupHunk = hunk;
    m_popup = new GitChangePopup(ctrl, state.path, hunk, old_text, hunk_index, static_cast<int>(state.hunks.size()));
    m_popup->Bind(wxEVT_BUTTON, &GitChangeMarkers::OnPopupButton, this);

    // Show it below the changed lines, or below the first one if the last one is not visible
    const int first_line = LineDiff::GetDeletedMarkerLine(hunk, ctrl->GetLineCount());
    const int last_line = std::max(first_line, hunk.start + hunk.count - 1);
    const int line_height = ctrl->TextHeight(first_line);
    wxPoint pt = ctrl->PointFromPosition(ctrl->PositionFromLine(last_line));
    if (pt.y < 0 || pt.y + line_height > ctrl->GetClientSize().GetHeight()) {
        pt = ctrl->PointFromPosition(ctrl->PositionFromLine(first_line));
    }
    pt.y = std::clamp(pt.y, 0, std::max(0, ctrl->GetClientSize().GetHeight() - line_height));
    pt.x = std::max(0, pt.x);
    m_popup->Position(ctrl->ClientToScreen(pt), wxSize(0, line_height));
    m_popup->Popup();
}

void GitChangeMarkers::ClosePopup()
{
    if (m_popup) {
        auto* popup = m_popup.get();
        m_popup = nullptr;
        popup->Unbind(wxEVT_BUTTON, &GitChangeMarkers::OnPopupButton, this);
        if (popup->IsShown()) {
            popup->Dismiss();
        }
        popup->CallAfter([popup]() { popup->Destroy(); });
    }
}

void GitChangeMarkers::OnPopupButton(wxCommandEvent& event)
{
    if (!m_popup) {
        return;
    }
    const int index = m_popup->GetHunkIndex();
    const wxString old_text = m_popup->GetOldText();
    ClosePopup();

    auto* state = GetActiveState();
    if (state == nullptr || index >= static_cast<int>(state->hunks.size())) {
        return;
    }

    const int count = static_cast<int>(state->hunks.size());
    switch (event.GetId()) {
    case wxID_UNDO: {
        // Git may have sent a new version of the file while the popup was open: revert only the change that it showed
        const auto& hunk = state->hunks[index];
        if (hunk.start != m_popupHunk.start || hunk.count != m_popupHunk.count ||
            GetOldText(*state, hunk) != old_text) {
            clGetManager()->SetStatusMessage(_("This change is different now. Open it again to revert it"), 5);
            break;
        }
        Revert(*state, index);
        break;
    }
    case wxID_COPY:
        ::CopyToClipboard(old_text);
        break;
    case wxID_BACKWARD:
    case wxID_FORWARD: {
        const int other = (index + (event.GetId() == wxID_FORWARD ? 1 : count - 1)) % count;
        Select(*state, other);
        ShowPopup(*state, other);
        break;
    }
    default:
        break;
    }
}

void GitChangeMarkers::Revert(FileState& state, int hunk_index)
{
    if (state.ctrl->GetReadOnly()) {
        return;
    }
    clChangeMarkers::Revert(state.ctrl, state.hunks[hunk_index], LineDiff::SplitLines(state.base));
    Update(state);
    state.ctrl->SetFocus();
}
