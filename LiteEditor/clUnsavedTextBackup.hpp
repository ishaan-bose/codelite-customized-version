#pragma once

#include <map>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/timer.h>

class MainBook;

/// Keeps a copy of the text that is not saved, so that it is not lost when CodeLite crashes or is ended. The copies are
/// removed when CodeLite closes normally (the user was asked about them then). Copies that are still there at a start
/// are opened again
class clUnsavedTextBackup : public wxEvtHandler
{
public:
    explicit clUnsavedTextBackup(MainBook* book);
    ~clUnsavedTextBackup() override = default;

    /// Open the text that an earlier CodeLite did not get to save. Return the number of files
    size_t Restore();
    /// Start to keep copies
    void Start();
    /// A normal end: remove the copies of this CodeLite
    void Discard();

private:
    void OnTimer(wxTimerEvent& event);
    void Save();
    wxString GetRootFolder() const;
    wxString GetOwnFolder() const;

    MainBook* m_book{nullptr};
    wxTimer m_timer;
    /// The hash of the text of each copy, to write only what changed
    std::map<wxString, size_t> m_written;
};
