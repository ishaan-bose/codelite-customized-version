#include "clLocalHistory.hpp"

#include "Diff/clDiffFrame.h"
#include "Diff/clLineDiff.hpp"
#include "EditorView/clChangeMarkers.hpp"
#include "Keyboard/clKeyboardManager.h"
#include "clLocalHistoryDlg.hpp"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "codelite_events.h"
#include "event_notifier.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"

#include <wx/app.h>
#include <wx/choicdlg.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/stc/stc.h>
#include <wx/time.h>
#include <wx/xrc/xmlres.h>

namespace
{
int64_t Now() { return wxGetUTCTimeMillis().GetValue(); }

/// A diff tab with its own title: clDiffFrame uses the name of the file, but a file has many versions
class HistoryDiffFrame : public clDiffFrame
{
public:
    static void
    Open(const DiffSideBySidePanel::FileInfo& left, const DiffSideBySidePanel::FileInfo& right, const wxString& title)
    {
        if (auto* page = clGetManager()->FindPage(title)) {
            clGetManager()->SelectPage(page);
            return;
        }
        auto* frame = new HistoryDiffFrame(clGetManager()->GetMainNotebook(), left, right, false);
        frame->ShowInTab(title);
    }

private:
    using clDiffFrame::clDiffFrame;
};
} // namespace

clLocalHistory::clLocalHistory()
    : m_store(clLocalHistoryStore::ToPath(clStandardPaths::Get().GetUserDataDir().ToStdString(wxConvUTF8)) /
              "local-history")
{
    auto* notifier = EventNotifier::Get();
    notifier->Bind(wxEVT_INIT_DONE, &clLocalHistory::OnInitDone, this);
    notifier->Bind(wxEVT_BEFORE_EDITOR_SAVE, &clLocalHistory::OnBeforeSave, this);
    notifier->Bind(wxEVT_FILE_SAVED, &clLocalHistory::OnFileSaved, this);
    notifier->Bind(wxEVT_FILE_SAVEAS, &clLocalHistory::OnFileSavedAs, this);
    notifier->Bind(wxEVT_FILE_RENAMED, &clLocalHistory::OnFileRenamed, this);
    notifier->Bind(wxEVT_PATH_MOVED, &clLocalHistory::OnPathMoved, this);
    notifier->Bind(wxEVT_CONTEXT_MENU_EDITOR, &clLocalHistory::OnEditorContextMenu, this);
    notifier->Bind(wxEVT_CONTEXT_MENU_FOLDER, &clLocalHistory::OnFolderContextMenu, this);

    wxTheApp->Bind(wxEVT_MENU, &clLocalHistory::OnShowHistory, this, XRCID("local_history"));
    wxTheApp->Bind(wxEVT_MENU, &clLocalHistory::OnRestoreDeleted, this, XRCID("local_history_deleted"));
    wxTheApp->Bind(wxEVT_MENU, &clLocalHistory::OnRestoreDeletedInFolder, this, XRCID("local_history_deleted_folder"));
    clKeyboardManager::Get()->AddAccelerator(
        _("File"),
        {
            {"local_history", _("Local history of the file")},
            {"local_history_deleted", _("Restore a deleted file from the local history")},
        });
}

clLocalHistory::~clLocalHistory()
{
    auto* notifier = EventNotifier::Get();
    notifier->Unbind(wxEVT_INIT_DONE, &clLocalHistory::OnInitDone, this);
    notifier->Unbind(wxEVT_BEFORE_EDITOR_SAVE, &clLocalHistory::OnBeforeSave, this);
    notifier->Unbind(wxEVT_FILE_SAVED, &clLocalHistory::OnFileSaved, this);
    notifier->Unbind(wxEVT_FILE_SAVEAS, &clLocalHistory::OnFileSavedAs, this);
    notifier->Unbind(wxEVT_FILE_RENAMED, &clLocalHistory::OnFileRenamed, this);
    notifier->Unbind(wxEVT_PATH_MOVED, &clLocalHistory::OnPathMoved, this);
    notifier->Unbind(wxEVT_CONTEXT_MENU_EDITOR, &clLocalHistory::OnEditorContextMenu, this);
    notifier->Unbind(wxEVT_CONTEXT_MENU_FOLDER, &clLocalHistory::OnFolderContextMenu, this);

    wxTheApp->Unbind(wxEVT_MENU, &clLocalHistory::OnShowHistory, this, XRCID("local_history"));
    wxTheApp->Unbind(wxEVT_MENU, &clLocalHistory::OnRestoreDeleted, this, XRCID("local_history_deleted"));
    wxTheApp->Unbind(
        wxEVT_MENU, &clLocalHistory::OnRestoreDeletedInFolder, this, XRCID("local_history_deleted_folder"));
}

void clLocalHistory::OnInitDone(wxCommandEvent& event)
{
    event.Skip();
    m_store.Prune(Now());
}

void clLocalHistory::OnBeforeSave(clCommandEvent& event)
{
    event.Skip();
    // The file on the disk can be different from our last copy: it was never saved here, or another program changed it
    Add(event.GetFileName(), clLocalHistoryStore::Kind::kBeforeSave);
}

void clLocalHistory::OnFileSaved(clCommandEvent& event)
{
    event.Skip();
    Add(event.GetFileName(), clLocalHistoryStore::Kind::kSaved);
}

void clLocalHistory::OnFileSavedAs(clFileSystemEvent& event)
{
    event.Skip();
    Add(event.GetNewpath(), clLocalHistoryStore::Kind::kSaved);
}

void clLocalHistory::OnFileRenamed(clFileSystemEvent& event)
{
    event.Skip();
    if (!event.IsRemoteFile()) {
        m_store.Rename(event.GetPath().ToStdString(wxConvUTF8), event.GetNewpath().ToStdString(wxConvUTF8));
    }
}

void clLocalHistory::OnPathMoved(clFileSystemEvent& event)
{
    event.Skip();
    // For a folder there is no wxEVT_FILE_RENAMED
    m_store.RenameFolder(event.GetPath().ToStdString(wxConvUTF8), event.GetNewpath().ToStdString(wxConvUTF8));
}

void clLocalHistory::Add(const wxString& path, clLocalHistoryStore::Kind kind)
{
    if (path.empty() || !clConfig::Get().Read(kConfigLocalHistory, true)) {
        return;
    }
    auto* editor = clGetManager()->FindEditor(path);
    if (editor && editor->IsRemoteFile()) {
        return;
    }
    m_store.Add(path.ToStdString(wxConvUTF8), kind, Now());
}

bool clLocalHistory::KeepUnsaved(const wxString& path, const wxString& text)
{
    if (path.empty() || !clConfig::Get().Read(kConfigLocalHistory, true)) {
        return false;
    }
    const auto utf8 = text.utf8_str();
    return m_store.AddText(path.ToStdString(wxConvUTF8),
                           std::string(utf8.data(), utf8.length()),
                           clLocalHistoryStore::Kind::kUnsaved,
                           Now());
}

void clLocalHistory::OnEditorContextMenu(clContextMenuEvent& event)
{
    event.Skip();
    auto* editor = clGetManager()->GetActiveEditor();
    if (editor && !editor->IsRemoteFile()) {
        event.GetMenu()->AppendSeparator();
        event.GetMenu()->Append(XRCID("local_history"), _("Local history..."));
    }
}

void clLocalHistory::OnFolderContextMenu(clContextMenuEvent& event)
{
    event.Skip();
    m_folder = event.GetPath();
    event.GetMenu()->AppendSeparator();
    event.GetMenu()->Append(XRCID("local_history_deleted_folder"), _("Restore a deleted file..."));
}

void clLocalHistory::OnShowHistory(wxCommandEvent& event)
{
    wxUnusedVar(event);
    auto* editor = clGetManager()->GetActiveEditor();
    if (!editor) {
        return;
    }
    if (editor->IsRemoteFile()) {
        clGetManager()->SetStatusMessage(_("There is no local history for remote files"), 5);
        return;
    }
    ShowHistory(editor->GetFileName().GetFullPath());
}

void clLocalHistory::OnRestoreDeleted(wxCommandEvent& event)
{
    wxUnusedVar(event);
    RestoreDeleted(wxEmptyString);
}

void clLocalHistory::OnRestoreDeletedInFolder(wxCommandEvent& event)
{
    wxUnusedVar(event);
    RestoreDeleted(m_folder);
}

void clLocalHistory::ShowHistory(const wxString& path)
{
    const auto versions = m_store.GetVersions(path.ToStdString(wxConvUTF8));
    if (versions.empty()) {
        ::wxMessageBox(_("There is no local history for this file yet. CodeLite adds a version each time you save it."),
                       "CodeLite",
                       wxOK | wxICON_INFORMATION,
                       EventNotifier::Get()->TopFrame());
        return;
    }

    const bool exists = wxFileName::FileExists(path);
    auto* editor = clGetManager()->FindEditor(path);
    std::string current_text;
    if (editor) {
        current_text = editor->GetCtrl()->GetText().ToStdString(wxConvUTF8);
    } else if (exists) {
        current_text = clLocalHistoryDlg::ReadText(path);
    }

    clLocalHistoryDlg dlg(EventNotifier::Get()->TopFrame(), path, versions, current_text, exists);
    const int answer = dlg.ShowModal();
    const auto* version = dlg.GetSelection();
    if (!version) {
        return;
    }
    if (answer == wxID_REPLACE) {
        Restore(*version, path);
    } else if (answer == wxID_VIEW_DETAILS) {
        Compare(*version, path);
    }
}

void clLocalHistory::RestoreDeleted(const wxString& folder)
{
    wxString prefix = folder;
    if (!prefix.empty() && !wxFileName::IsPathSeparator(prefix.Last())) {
        prefix << wxFileName::GetPathSeparator();
    }

    wxArrayString paths;
    wxArrayString labels;
    for (const auto& file : m_store.GetFiles()) {
        const wxString path = wxString::FromUTF8(file.path);
        if (path.StartsWith(prefix) && !wxFileName::FileExists(path)) {
            paths.Add(path);
            labels.Add(clLocalHistoryDlg::FormatTime(file.time_ms) + "   " + path.Mid(prefix.length()));
        }
    }
    if (paths.empty()) {
        ::wxMessageBox(_("The local history has no deleted files here. It only has files that you saved in CodeLite."),
                       "CodeLite",
                       wxOK | wxICON_INFORMATION,
                       EventNotifier::Get()->TopFrame());
        return;
    }

    wxSingleChoiceDialog dlg(EventNotifier::Get()->TopFrame(),
                             _("Choose a deleted file. The time is the last time it was saved."),
                             _("Restore a deleted file"),
                             labels);
    dlg.SetSize(dlg.FromDIP(wxSize(700, 400)));
    dlg.CentreOnParent();
    if (dlg.ShowModal() == wxID_OK) {
        ShowHistory(paths[dlg.GetSelection()]);
    }
}

void clLocalHistory::Restore(const clLocalHistoryStore::Version& version, const wxString& path)
{
    if (!wxFileName::FileExists(path)) {
        if (!clLocalHistoryStore::RestoreFile(version, path.ToStdString(wxConvUTF8))) {
            ::wxMessageBox(wxString::Format(_("Failed to write the file\n%s"), path),
                           "CodeLite",
                           wxOK | wxICON_ERROR,
                           EventNotifier::Get()->TopFrame());
            return;
        }
        // The file views show the file again
        clFileSystemEvent event(wxEVT_FILE_CREATED);
        event.SetPath(path);
        event.SetFileName(wxFileName(path).GetFullName());
        event.GetPaths().Add(path);
        EventNotifier::Get()->AddPendingEvent(event);
    }

    auto* editor = clGetManager()->OpenFile(path);
    if (!editor) {
        return;
    }
    // Only change the lines that are different: this keeps the breakpoints and the bookmarks of the other lines.
    // The file is not saved, and a single undo brings the text back
    auto* ctrl = editor->GetCtrl();
    const std::string old_text = clLocalHistoryDlg::ReadText(version.file.wstring());
    const std::string current_text = ctrl->GetText().ToStdString(wxConvUTF8);
    const auto old_lines = LineDiff::SplitLines(old_text);
    const auto hunks = LineDiff::Diff(old_lines, LineDiff::SplitLines(current_text));
    if (ctrl->GetReadOnly()) {
        clGetManager()->SetStatusMessage(_("The file is read only"), 5);
        return;
    }
    ctrl->BeginUndoAction();
    for (auto it = hunks.rbegin(); it != hunks.rend(); ++it) {
        clChangeMarkers::Revert(ctrl, *it, old_lines);
    }
    ctrl->EndUndoAction();
    clGetManager()->SetStatusMessage(
        wxString::Format(_("Restored the version of %s"), clLocalHistoryDlg::FormatTime(version.time_ms)), 5);
}

void clLocalHistory::Compare(const clLocalHistoryStore::Version& version, const wxString& path)
{
    const wxFileName file(path);
    const wxString time = clLocalHistoryDlg::FormatTime(version.time_ms);
    const DiffSideBySidePanel::FileInfo left(wxFileName(version.file.wstring()), time, true);
    const DiffSideBySidePanel::FileInfo right(file, _("The file on the disk"), false);
    HistoryDiffFrame::Open(left, right, wxString::Format(_("History: %s (%s)"), file.GetFullName(), time));
}
