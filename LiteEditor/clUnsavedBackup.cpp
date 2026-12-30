#include "clUnsavedBackup.hpp"

#include "cl_standard_paths.h"
#include "event_notifier.h"
#include "fileutils.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"

#include <utility>
#include <vector>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/stc/stc.h>
#include <wx/utils.h>

namespace
{
constexpr int kEveryMs = 3000;
// A larger file is rarely written by hand, and copying it again and again would be felt
constexpr int kMaxLength = 20 * 1024 * 1024;
constexpr const char* kPrefix = "codelite-unsaved-";

wxString GetRoot() { return clStandardPaths::Get().GetUserDataDir() + wxFileName::GetPathSeparator() + "unsaved"; }

/// The copies in `folder`: the first line is the path of the file, the rest is the text
std::vector<std::pair<wxString, wxString>> ReadCopies(const wxString& folder)
{
    std::vector<std::pair<wxString, wxString>> copies;
    wxArrayString files;
    wxDir::GetAllFiles(folder, &files, "*.txt", wxDIR_FILES);
    for (const wxString& file : files) {
        wxString content;
        if (FileUtils::ReadFileContent(file, content, wxConvUTF8) && content.Contains("\n")) {
            copies.emplace_back(content.BeforeFirst('\n'), content.AfterFirst('\n'));
        }
    }
    return copies;
}
} // namespace

clUnsavedBackup::clUnsavedBackup()
    : m_timer(this)
{
    Bind(wxEVT_TIMER, &clUnsavedBackup::OnTimer, this, m_timer.GetId());
}

clUnsavedBackup::~clUnsavedBackup() { m_timer.Stop(); }

void clUnsavedBackup::Start()
{
    if (m_owner) {
        return;
    }
    const wxString name = wxString::Format("%s%lu-%s", kPrefix, wxGetProcessId(), wxGetUTCTimeMillis().ToString());
    wxFileName::Mkdir(GetRoot(), wxS_IRUSR | wxS_IWUSR | wxS_IXUSR, wxPATH_MKDIR_FULL);
    m_folder = GetRoot() + wxFileName::GetPathSeparator() + name;
    m_owner = std::make_unique<wxSingleInstanceChecker>();
    m_owner->Create(name + ".lock", GetRoot());
    OfferLeftBehind();
    m_timer.Start(kEveryMs);
}

void clUnsavedBackup::Discard()
{
    m_timer.Stop();
    m_copies.clear();
    if (!m_folder.empty() && wxFileName::DirExists(m_folder)) {
        wxFileName::Rmdir(m_folder, wxPATH_RMDIR_RECURSIVE);
    }
}

void clUnsavedBackup::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    Save();
}

void clUnsavedBackup::Save()
{
    if (m_folder.empty() || EventNotifier::Get()->IsGoingDown()) {
        return;
    }
    IEditor::List_t editors;
    clGetManager()->GetAllEditors(editors);
    std::map<IEditor*, Copy> copies;
    for (IEditor* editor : editors) {
        if (!editor->IsEditorModified() || editor->IsRemoteFile() || editor->GetCtrl()->GetLength() > kMaxLength) {
            continue;
        }
        const auto old = m_copies.find(editor);
        Copy copy;
        copy.count = editor->GetModificationCount();
        if (old != m_copies.end() && old->second.count == copy.count) {
            copies.insert(*old);
            continue;
        }
        copy.file = old != m_copies.end()
                        ? old->second.file
                        : wxString::Format("%s%c%zu.txt", m_folder, wxFileName::GetPathSeparator(), ++m_next);
        wxFileName::Mkdir(m_folder, wxS_IRUSR | wxS_IWUSR | wxS_IXUSR, wxPATH_MKDIR_FULL);
        // First to a new file: a copy that is cut short must not replace a whole one
        const wxString temporary = copy.file + ".new";
        const wxString content = editor->GetFileName().GetFullPath() + "\n" + editor->GetEditorText();
        if (!FileUtils::WriteFileContent(temporary, content, wxConvUTF8) || !wxRenameFile(temporary, copy.file, true)) {
            continue;
        }
        copies.insert({editor, copy});
    }

    // Saved or closed files need no copy any more
    for (const auto& [editor, copy] : m_copies) {
        const auto kept = copies.find(editor);
        if (kept == copies.end() || kept->second.file != copy.file) {
            wxRemoveFile(copy.file);
        }
    }
    m_copies.swap(copies);
}

void clUnsavedBackup::OfferLeftBehind()
{
    wxArrayString names;
    {
        wxDir dir(GetRoot());
        wxString name;
        for (bool more = dir.IsOpened() && dir.GetFirst(&name, wxString(kPrefix) + "*", wxDIR_DIRS); more;
             more = dir.GetNext(&name)) {
            names.Add(name);
        }
    }

    // Held until the end, so a second CodeLite that starts now does not offer them too
    std::vector<std::unique_ptr<wxSingleInstanceChecker>> owners;
    std::vector<wxString> folders;
    std::vector<std::pair<wxString, wxString>> copies;
    for (const wxString& name : names) {
        auto owner = std::make_unique<wxSingleInstanceChecker>();
        owner->Create(name + ".lock", GetRoot());
        if (owner->IsAnotherRunning()) {
            continue;
        }
        const wxString folder = GetRoot() + wxFileName::GetPathSeparator() + name;
        for (auto& copy : ReadCopies(folder)) {
            // The file can have this text already
            wxString on_disk;
            if (!wxFileName::FileExists(copy.first) || !FileUtils::ReadFileContent(copy.first, on_disk) ||
                on_disk != copy.second) {
                copies.push_back(std::move(copy));
            }
        }
        folders.push_back(folder);
        owners.push_back(std::move(owner));
    }

    int answer = wxYES;
    if (!copies.empty()) {
        wxString list;
        for (size_t i = 0; i < copies.size() && i < 10; ++i) {
            list << "\n" << copies[i].first;
        }
        if (copies.size() > 10) {
            list << "\n...";
        }
        wxMessageDialog dialog(
            EventNotifier::Get()->TopFrame(),
            _("CodeLite did not close properly. These files had changes that were not saved:") + "\n" + list,
            "CodeLite",
            wxYES_NO | wxCANCEL | wxICON_QUESTION);
        dialog.SetYesNoCancelLabels(_("Open With The Changes"), _("Delete The Changes"), _("Ask Me Next Time"));
        answer = dialog.ShowModal();
        if (answer == wxID_CANCEL) {
            return;
        }
        answer = answer == wxID_YES ? wxYES : wxNO;
    }

    if (answer == wxYES) {
        for (const auto& [path, text] : copies) {
            IEditor* editor = wxFileName::FileExists(path) ? clGetManager()->OpenFile(path) : nullptr;
            if (!editor) {
                // A new file that was never saved, or one that is gone
                editor = clGetManager()->NewEditor();
            }
            if (!editor) {
                return; // the copies stay for the next start
            }
            // As one change: "Undo" shows the file again as it is on the disk
            editor->GetCtrl()->SetText(text);
        }
        // Keep copies of them before the old ones go
        Save();
    }
    for (const wxString& folder : folders) {
        wxFileName::Rmdir(folder, wxPATH_RMDIR_RECURSIVE);
    }
}
