#pragma once

#include <map>
#include <memory>
#include <wx/snglinst.h>
#include <wx/string.h>
#include <wx/timer.h>

class IEditor;

/// Copies of the text that is not saved, so it is not lost when CodeLite is killed or crashes. The copies of this
/// CodeLite are in "unsaved/<id>" of the data folder. A folder that no running CodeLite holds was left behind
class clUnsavedBackup : public wxEvtHandler
{
public:
    clUnsavedBackup();
    ~clUnsavedBackup() override;

    /// Call once, when the tabs of the last time are open again: offer what was left behind, then keep copies
    void Start();

    /// The user closed CodeLite, and answered for every file: nothing is left to keep
    void Discard();

private:
    void OnTimer(wxTimerEvent& event);
    void Save();
    void OfferLeftBehind();

    struct Copy {
        wxString file;
        wxUint64 count = 0;
    };

    wxString m_folder;
    std::unique_ptr<wxSingleInstanceChecker> m_owner; // held while this CodeLite runs
    std::map<IEditor*, Copy> m_copies;
    wxTimer m_timer;
    size_t m_next = 0;
};
