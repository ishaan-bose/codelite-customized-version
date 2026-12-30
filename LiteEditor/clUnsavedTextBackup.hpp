#pragma once

#include <map>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/timer.h>

class MainBook;

wxDECLARE_EVENT(wxEVT_UNSAVED_TEXT_RESTORED, wxCommandEvent);

/// Keeps a copy of the text that is not saved, so that it is not lost when CodeLite crashes or is ended. The copies are
/// removed when CodeLite closes normally (the user was asked about them then). Copies that are still there at a start
/// are opened again
class clUnsavedTextBackup : public wxEvtHandler
{
public:
    explicit clUnsavedTextBackup(MainBook* book);
    ~clUnsavedTextBackup() override = default;

    /// Call it once at the start. A moment later (when the last session is loaded, which closes all the tabs first) it
    /// opens the text that an earlier CodeLite did not get to save, and then it keeps copies. When some text came back,
    /// this object gets wxEVT_UNSAVED_TEXT_RESTORED
    void Start();
    /// A normal end: remove the copies of this CodeLite
    void Discard();

private:
    /// Return the number of files
    size_t Restore();
    void OnTimer(wxTimerEvent& event);
    void Save();
    wxString GetRootFolder() const;
    wxString GetOwnFolder() const;

    MainBook* m_book{nullptr};
    wxTimer m_timer;
    /// The name of the folder of this CodeLite
    wxString m_folderName;
    bool m_restored = false;
    /// The hash of the text of each copy, to write only what changed
    std::map<wxString, size_t> m_written;
};
