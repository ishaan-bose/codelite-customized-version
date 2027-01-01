#include "clCratesIo.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "Rust/clCrateInstaller.hpp"
#include "Rust/clCrates.hpp"
#include "clWindowsTools.hpp"

#include <algorithm>
#include <wx/intl.h>

wxDEFINE_EVENT(wxEVT_CRATES_IO_SEARCH, clCommandEvent);
wxDEFINE_EVENT(wxEVT_CRATES_IO_CRATE, clCommandEvent);

namespace
{
constexpr long kMinInterval = 1000;
}

clCratesIo::clCratesIo(wxEvtHandler* owner)
    : m_owner(owner)
    , m_timer(this)
{
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &clCratesIo::OnOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_STDERR, &clCratesIo::OnOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &clCratesIo::OnTerminated, this);
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { Next(); });
}

clCratesIo::~clCratesIo()
{
    if (m_process) {
        m_process->Detach();
        wxDELETE(m_process);
    }
}

void clCratesIo::Search(const wxString& text)
{
    m_search = Question{wxEVT_CRATES_IO_SEARCH, text, clCrates::GetSearchAddress(text.ToStdString(wxConvUTF8))};
    Next();
}

void clCratesIo::GetCrate(const wxString& name)
{
    m_crate = Question{wxEVT_CRATES_IO_CRATE, name, clCrates::GetCrateAddress(name.ToStdString(wxConvUTF8))};
    Next();
}

void clCratesIo::Next()
{
    auto& waiting = m_search ? m_search : m_crate;
    if (m_process || !waiting) {
        return;
    }
    if (!m_is_first && m_last.Time() < kMinInterval) {
        m_timer.StartOnce(std::max(kMinInterval - m_last.Time(), 1L));
        return;
    }
    m_is_first = false;
    m_last.Start();
    m_running = std::move(waiting);
    waiting.reset();
    m_output.clear();
    m_error.clear();
    const std::vector<wxString> command{
        clWindowsTools::GetBash(),
        clWindowsTools::ToShellPath(clCrateInstaller::GetFolder() + "/ask-crates-io.sh"),
        m_running->address};
    m_process = ::CreateAsyncProcess(this, command, IProcessCreateDefault | IProcessNoPty | IProcessStderrEvent);
    if (!m_process) {
        clCommandEvent event{m_running->type};
        event.SetOldName(m_running->key);
        m_owner->QueueEvent(event.Clone());
    }
}

void clCratesIo::OnOutput(clProcessEvent& event)
{
    if (event.GetEventType() == wxEVT_ASYNC_PROCESS_STDERR) {
        m_error << event.GetOutput();
    } else {
        // A letter of several bytes can arrive in two parts, so it is converted at the end
        m_output += event.GetOutputRaw();
    }
}

void clCratesIo::OnTerminated(clProcessEvent& event)
{
    delete event.GetProcess();
    m_process = nullptr;
    // Every answer of crates.io is a JSON object
    const bool is_ok = m_output.starts_with('{');
    clCommandEvent answer{m_running->type};
    answer.SetOldName(m_running->key);
    answer.SetInt(is_ok ? 1 : 0);
    answer.SetString(is_ok ? wxString::FromUTF8(m_output) : m_error.Trim().Trim(false));
    m_owner->QueueEvent(answer.Clone());
    Next();
}
