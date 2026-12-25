#include "clLibraryInstaller.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "clProcessLock.hpp"
#include "cl_standard_paths.h"
#include "fileutils.h"

#include <wx/filename.h>
#include <wx/regex.h>
#include <wx/tokenzr.h>
#include <wx/utils.h>

wxDEFINE_EVENT(wxEVT_LIBRARY_SYSTEM_CHECKED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_LIBRARY_INSTALL_STEP, clCommandEvent);
wxDEFINE_EVENT(wxEVT_LIBRARY_INSTALL_OUTPUT, clCommandEvent);
wxDEFINE_EVENT(wxEVT_LIBRARY_INSTALL_DONE, clCommandEvent);

namespace
{
constexpr size_t kProcessFlags = IProcessCreateDefault | IProcessNoPty;
}

clLibraryInstaller::clLibraryInstaller(wxEvtHandler* owner)
    : m_owner(owner)
{
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &clLibraryInstaller::OnOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_STDERR, &clLibraryInstaller::OnOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &clLibraryInstaller::OnTerminated, this);
}

clLibraryInstaller::~clLibraryInstaller()
{
    Stop();
    for (IProcess** process : {&m_check, &m_install}) {
        if (*process) {
            (*process)->Detach();
            wxDELETE(*process);
        }
    }
}

wxString clLibraryInstaller::GetFolder() { return clStandardPaths::Get().GetDataDir() + "/cpp-libraries"; }

wxString clLibraryInstaller::GetScript(const wxString& name) { return GetFolder() + "/" + name; }

wxString clLibraryInstaller::GetVcpkgFolder()
{
    const auto is_vcpkg = [](const wxString& folder) {
        return !folder.empty() && wxFileName::IsFileExecutable(clProcessLock::GetRealPath(folder + "/vcpkg"));
    };

    // The setting that "xmake global --vcpkg=..." writes
    wxString text;
    const wxFileName config{clProcessLock::GetRealPath(wxGetHomeDir() + "/.xmake/xmake.conf")};
    if (config.FileExists() && FileUtils::ReadFileContent(config, text)) {
        const wxRegEx setting{"vcpkg = \"([^\"]+)\""};
        if (setting.Matches(text) && is_vcpkg(setting.GetMatch(text, 1))) {
            return setting.GetMatch(text, 1);
        }
    }
    const wxString own_folder = wxGetHomeDir() + "/.local/share/vcpkg";
    // The lock of the AI does not show other folders to the build
    const bool is_locked = clProcessLock::GetRealPath(own_folder) != own_folder;
    if (wxString folder; !is_locked && ::wxGetEnv("VCPKG_ROOT", &folder) && is_vcpkg(folder)) {
        return folder;
    }
    return own_folder;
}

wxString clLibraryInstaller::GetSystemInstallCommand(const std::vector<std::string>& packages)
{
    // The names have no spaces and no special characters, see clLibraryCatalog
    wxString command = "/bin/bash \"" + GetScript("install-system-packages.sh") + "\"";
    for (const auto& package : packages) {
        command << " " << package;
    }
    return command;
}

void clLibraryInstaller::CheckSystemPackages(const std::vector<std::string>& packages, bool missing_only)
{
    if (m_check) {
        // The answer is for another library: its end is ignored, see OnTerminated()
        m_check->Terminate();
        m_check = nullptr;
    }
    m_check_output.clear();

    std::vector<wxString> command{"/bin/bash", GetScript("check-system-packages.sh")};
    if (missing_only) {
        command.push_back("--missing-only");
    }
    command.insert(command.end(), packages.begin(), packages.end());
    m_check = ::CreateAsyncProcess(this, command, kProcessFlags);
    if (!m_check) {
        ReadCheck();
    }
}

void clLibraryInstaller::Install(const Job& job)
{
    if (m_install) {
        return;
    }
    m_is_ok = false;
    m_install_output.clear();
    const std::vector<wxString> command{"/bin/bash",
                                        GetScript("install-library.sh"),
                                        job.project,
                                        job.xmake,
                                        job.vcpkg.empty() ? wxString("-") : job.vcpkg,
                                        job.write_compile_commands ? "completion" : "-"};
    // The next build must find the libraries, so they are installed in the place where it looks
    m_install = ::CreateAsyncProcess(this, command, kProcessFlags | IProcessBuildInLock, job.project);
    if (!m_install) {
        Send(wxEVT_LIBRARY_INSTALL_DONE);
    }
}

void clLibraryInstaller::Stop()
{
    if (m_install) {
        // The compilers too: the script is the leader of a process group
        wxKill(m_install->GetPid(), wxSIGTERM, nullptr, wxKILL_CHILDREN);
    }
}

void clLibraryInstaller::OnOutput(clProcessEvent& event)
{
    if (event.GetProcess() == m_check) {
        m_check_output << event.GetOutput();
    } else if (event.GetProcess() == m_install) {
        m_install_output << event.GetOutput();
        ReadInstallLines(false);
    }
}

void clLibraryInstaller::OnTerminated(clProcessEvent& event)
{
    IProcess* process = event.GetProcess();
    if (process == m_check) {
        m_check = nullptr;
        ReadCheck();
    } else if (process == m_install) {
        m_install = nullptr;
        ReadInstallLines(true);
        Send(wxEVT_LIBRARY_INSTALL_DONE, wxEmptyString, m_is_ok ? 1 : 0);
    }
    delete process;
}

void clLibraryInstaller::ReadCheck()
{
    m_system = {};
    bool has_answer = false;
    for (const wxString& line : ::wxStringTokenize(m_check_output, "\r\n", wxTOKEN_STRTOK)) {
        wxString value;
        if (line.StartsWith("missing:", &value)) {
            has_answer = true;
            m_system.missing = ::wxStringTokenize(value, " ", wxTOKEN_STRTOK);
        } else if (line.StartsWith("install:", &value)) {
            long count = 0;
            value.Trim(false).ToLong(&count);
            m_system.count = static_cast<int>(count);
        } else if (line.StartsWith("size:", &value)) {
            const wxArrayString sizes = ::wxStringTokenize(value, " ", wxTOKEN_STRTOK);
            if (sizes.size() == 2) {
                sizes[0].ToCDouble(&m_system.download);
                sizes[1].ToCDouble(&m_system.disk);
                m_system.download /= 1000 * 1000;
                m_system.disk /= 1000;
            }
        } else if (line.StartsWith("error:", &value)) {
            m_system.error = value.Trim(false);
        }
    }
    if (!has_answer) {
        m_system.error = _("The packages of the system could not be checked");
    }
    Send(wxEVT_LIBRARY_SYSTEM_CHECKED);
}

void clLibraryInstaller::ReadInstallLines(bool is_end)
{
    if (is_end && !m_install_output.empty()) {
        m_install_output << "\n";
    }
    int where = wxNOT_FOUND;
    wxString text;
    while ((where = m_install_output.Find('\n')) != wxNOT_FOUND) {
        wxString line = m_install_output.Mid(0, where);
        m_install_output.Remove(0, where + 1);
        line.Trim();
        // Programs write their progress over the same line
        if (line.Contains("\r")) {
            line = line.AfterLast('\r');
        }

        wxString step;
        if (line == "@@done") {
            m_is_ok = true;
        } else if (line.StartsWith("@@step ", &step)) {
            if (!text.empty()) {
                Send(wxEVT_LIBRARY_INSTALL_OUTPUT, text);
                text.clear();
            }
            Send(wxEVT_LIBRARY_INSTALL_STEP, step);
        } else if (!line.StartsWith("@@")) {
            text << line << "\n";
        }
    }
    if (!text.empty()) {
        Send(wxEVT_LIBRARY_INSTALL_OUTPUT, text);
    }
}

void clLibraryInstaller::Send(wxEventType type, const wxString& text, int value)
{
    clCommandEvent event{type};
    event.SetString(text);
    event.SetInt(value);
    m_owner->QueueEvent(event.Clone());
}
