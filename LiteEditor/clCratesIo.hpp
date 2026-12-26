#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "cl_command_event.h"

#include <optional>
#include <string>
#include <wx/event.h>
#include <wx/stopwatch.h>
#include <wx/timer.h>

/// An answer of crates.io. GetInt() is 1 when it worked: GetString() is the JSON text, or else the error.
/// GetOldName() is the text of the search, or the name of the library
wxDECLARE_EVENT(wxEVT_CRATES_IO_SEARCH, clCommandEvent);
wxDECLARE_EVENT(wxEVT_CRATES_IO_CRATE, clCommandEvent);

/// Asks crates.io, the official list of Rust libraries. The events go to `owner`. crates.io allows one request in a
/// second, so a new question replaces the one that waits
class clCratesIo : public wxEvtHandler
{
public:
    explicit clCratesIo(wxEvtHandler* owner);
    ~clCratesIo() override;

    void Search(const wxString& text);
    void GetCrate(const wxString& name);

private:
    struct Question {
        wxEventType type;
        wxString key;
        std::string address;
    };

    void Next();
    void OnOutput(clProcessEvent& event);
    void OnTerminated(clProcessEvent& event);

    wxEvtHandler* m_owner = nullptr;
    std::optional<Question> m_search;
    std::optional<Question> m_crate;
    std::optional<Question> m_running;
    IProcess* m_process = nullptr;
    std::string m_output;
    wxString m_error;
    wxTimer m_timer;
    wxStopWatch m_last;
    bool m_is_first = true;
};
