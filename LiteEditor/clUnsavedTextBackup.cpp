#include "clUnsavedTextBackup.hpp"

#include "cl_editor.h"
#include "cl_standard_paths.h"
#include "fileutils.h"
#include "mainbook.h"

#include <functional>
#include <set>
#include <string>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/process.h>
#include <wx/utils.h>

wxDEFINE_EVENT(wxEVT_UNSAVED_TEXT_RESTORED, wxCommandEvent);

namespace
{
constexpr int kFirstDelay = 500;
constexpr int kInterval = 5000; // milliseconds
// A larger file is not copied again and again
constexpr int kMaxLength = 5 * 1024 * 1024;
} // namespace

clUnsavedTextBackup::clUnsavedTextBackup(MainBook* book)
    : m_book(book)
    , m_timer(this)
    // The number of a process is used again after a while: the time of the start makes the name unique
    , m_folderName(wxString::Format("%lu-%s", wxGetProcessId(), wxGetUTCTimeMillis().ToString()))
{
    Bind(wxEVT_TIMER, &clUnsavedTextBackup::OnTimer, this);
}

wxString clUnsavedTextBackup::GetRootFolder() const
{
    wxFileName folder(clStandardPaths::Get().GetUserDataDir(), wxEmptyString);
    folder.AppendDir("recovery");
    return folder.GetPath();
}

wxString clUnsavedTextBackup::GetOwnFolder() const
{
    // One folder for each running CodeLite
    return GetRootFolder() + wxFileName::GetPathSeparator() + m_folderName;
}

void clUnsavedTextBackup::Start() { m_timer.StartOnce(kFirstDelay); }

void clUnsavedTextBackup::OnTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (!m_restored) {
        m_restored = true;
        if (Restore() > 0) {
            wxCommandEvent restored(wxEVT_UNSAVED_TEXT_RESTORED);
            ProcessEvent(restored);
        }
        m_timer.Start(kInterval);
        return;
    }
    Save();
}

void clUnsavedTextBackup::Save()
{
    const wxString folder = GetOwnFolder();
    std::set<wxString> wanted;
    for (clEditor* editor : m_book->GetAllEditors()) {
        if (!editor->GetModify() || editor->IsRemoteFile() || editor->GetLength() == 0 ||
            editor->GetLength() > kMaxLength) {
            continue;
        }
        // The first line is the file that the text belongs to
        const wxString content = editor->GetFileName().GetFullPath() + "\n" + editor->GetText();
        const wxString name = wxString::Format("%p.txt", static_cast<void*>(editor));
        wanted.insert(name);

        const size_t hash = std::hash<std::wstring>{}(content.ToStdWstring());
        auto where = m_written.find(name);
        if (where != m_written.end() && where->second == hash) {
            continue;
        }
        wxFileName::Mkdir(folder, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        if (FileUtils::WriteFileContent(wxFileName(folder, name), content, wxConvUTF8)) {
            m_written[name] = hash;
        }
    }

    for (auto iter = m_written.begin(); iter != m_written.end();) {
        if (wanted.count(iter->first) == 0) {
            FileUtils::RemoveFile(wxFileName(folder, iter->first));
            iter = m_written.erase(iter);
        } else {
            ++iter;
        }
    }
}

size_t clUnsavedTextBackup::Restore()
{
    const wxString root = GetRootFolder();
    if (!wxDirExists(root)) {
        return 0;
    }

    wxArrayString folders;
    {
        wxDir dir(root);
        wxString name;
        bool found = dir.IsOpened() && dir.GetFirst(&name, wxEmptyString, wxDIR_DIRS);
        while (found) {
            unsigned long pid = 0;
            // The folder of a CodeLite that still runs is its own business
            if (name != m_folderName && name.BeforeFirst('-').ToULong(&pid) &&
                (pid == wxGetProcessId() || !wxProcess::Exists(static_cast<int>(pid)))) {
                folders.Add(root + wxFileName::GetPathSeparator() + name);
            }
            found = dir.GetNext(&name);
        }
    }

    size_t count = 0;
    for (const wxString& folder : folders) {
        wxArrayString files;
        wxDir::GetAllFiles(folder, &files, "*.txt", wxDIR_FILES);
        for (const wxString& file : files) {
            wxString content;
            if (!FileUtils::ReadFileContent(wxFileName(file), content, wxConvUTF8)) {
                continue;
            }
            const wxFileName target(content.BeforeFirst('\n'));
            const wxString text = content.AfterFirst('\n');
            clEditor* editor = nullptr;
            if (target.IsAbsolute() && target.FileExists()) {
                editor = m_book->OpenFile(target.GetFullPath());
            }
            if (editor == nullptr) {
                editor = m_book->NewEditor();
            }
            if (editor == nullptr) {
                continue;
            }
            if (editor->GetText() != text) {
                // Ctrl+Z gives the text of the disk back
                editor->SetText(text);
                ++count;
            }
            FileUtils::RemoveFile(wxFileName(file));
        }
        // Only when it is empty: a file that could not be read stays
        wxFileName::Rmdir(folder);
    }
    return count;
}

void clUnsavedTextBackup::Discard()
{
    m_timer.Stop();
    const wxString folder = GetOwnFolder();
    if (wxDirExists(folder)) {
        wxFileName::Rmdir(folder, wxPATH_RMDIR_RECURSIVE);
    }
    m_written.clear();
}
