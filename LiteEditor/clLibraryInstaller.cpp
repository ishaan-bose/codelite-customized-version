#include "clLibraryInstaller.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "clProcessLock.hpp"
#include "clSystemPackages.hpp"
#include "clWindowsTools.hpp"
#include "cl_standard_paths.h"
#include "fileutils.h"

#include <wx/filename.h>
#include <wx/tokenzr.h>
#include <wx/utils.h>

wxDEFINE_EVENT(wxEVT_LIBRARY_SYSTEM_CHECKED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_LIBRARY_INSTALL_STEP, clCommandEvent);
wxDEFINE_EVENT(wxEVT_LIBRARY_INSTALL_OUTPUT, clCommandEvent);
wxDEFINE_EVENT(wxEVT_LIBRARY_INSTALL_DONE, clCommandEvent);

namespace
{
constexpr size_t kProcessFlags = IProcessCreateDefault | IProcessNoPty | IProcessKillTree;

/// Tells the scripts which names the packages have. Nothing for Ubuntu
wxString GetSystemOption()
{
    const wxString family = clSystemPackages::GetFamily();
    return family == "rpm" || family == "pacman" || family == "msys2" ? " --" + family : wxString();
}
} // namespace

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

wxString clLibraryInstaller::GetScript(const wxString& name)
{
    return clWindowsTools::ToShellPath(GetFolder() + "/" + name);
}

wxString clLibraryInstaller::GetVcpkgFolder()
{
    // Windows: in the folder of the tools, because the home folder can have spaces in its name
    const wxString tools = clWindowsTools::GetToolsFolder();
    if (!tools.empty() && wxFileName::FileExists(tools + "/vcpkg/vcpkg.exe")) {
        return tools + "/vcpkg";
    }
    const wxString folder = clXmake::FindVcpkg();
    if (folder.empty() && !tools.empty()) {
        return tools + "/vcpkg";
    }
    return folder.empty() ? clXmake::GetNewVcpkgFolder() : folder;
}

wxString clLibraryInstaller::GetSystemInstallCommand(const std::vector<std::string>& packages)
{
    // The names have no spaces and no quotes, see clLibraryCatalog. Some have brackets: pkgconfig(alsa)
    wxString bash = clWindowsTools::GetBash();
    if (bash.Contains(" ")) {
        bash = "\"" + bash + "\"";
    }
    wxString command = bash + " \"" + GetScript("install-system-packages.sh") + "\"" + GetSystemOption();
    for (const auto& package : packages) {
        command << " \"" << package << "\"";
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

    std::vector<wxString> command{clWindowsTools::GetBash(), GetScript("check-system-packages.sh")};
    if (missing_only) {
        command.push_back("--missing-only");
    }
    if (const wxString option = GetSystemOption().Trim(false); !option.empty()) {
        command.push_back(option);
    }
    command.insert(command.end(), packages.begin(), packages.end());
    m_check = ::CreateAsyncProcess(this, command, kProcessFlags);
    if (!m_check) {
        ReadCheck();
    }
}

std::vector<clLibraryInstaller::Step> clLibraryInstaller::GetSteps(const Job& job) const
{
    std::vector<Step> steps;
    if (!job.copy.empty()) {
        // Never download into the project: when the AI is on, only its lock may write there
        const wxString folder = clXmake::GetLibraryFilesFolder() + "/" + job.copy.AfterLast('/');
        wxFileName::Mkdir(folder, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL); // the lock shares only what is there
        const wxString shell_folder = clWindowsTools::ToShellPath(folder);
        std::vector<wxString> download{
            clWindowsTools::GetBash(), GetScript("copy-library.sh"), "download", shell_folder};
        for (const auto& file : job.files) {
            for (const auto& text : {file.url, file.path, file.sha256}) {
                download.push_back(wxString::FromUTF8(text));
            }
        }
        steps.push_back({download, wxEmptyString, 0});
        steps.push_back({{clWindowsTools::GetBash(),
                          GetScript("copy-library.sh"),
                          "copy",
                          shell_folder,
                          clWindowsTools::ToShellPath(job.project),
                          job.copy},
                         job.project,
                         IProcessBuildInLock});
    }

    const bool is_locked = clProcessLock::IsBuildLocked();
    if (!job.lines.empty()) {
        // The lock of the AI can only read the libraries. They are installed outside of it, without the xmake.lua of
        // the project, because an AI can have written it
        const wxString folder = is_locked ? clXmake::WriteInstallProject("add-library", job.lines) : job.project;
        if (folder.empty()) {
            return {};
        }
        const auto what = job.write_compile_commands && !is_locked ? clXmake::Install::kLibrariesAndCompletion
                                                                   : clXmake::Install::kLibraries;
        steps.push_back({clXmake::GetInstallCommand(folder, job.vcpkg, what), folder, 0});
    }
    if (job.write_compile_commands && (is_locked || job.lines.empty())) {
        steps.push_back({clXmake::GetInstallCommand(job.project, job.vcpkg, clXmake::Install::kCompletion),
                         job.project,
                         IProcessBuildInLock});
    }
    return steps;
}

void clLibraryInstaller::Install(const Job& job)
{
    if (m_install) {
        return;
    }
    m_install_output.clear();
    m_is_stopped = false;
    m_steps = GetSteps(job);
    if (m_steps.empty()) {
        // Only new lines in xmake.lua, for something that the system has already
        Send(wxEVT_LIBRARY_INSTALL_DONE, wxEmptyString, job.lines.empty() ? 1 : 0);
    } else if (!StartNext()) {
        Send(wxEVT_LIBRARY_INSTALL_DONE);
    }
}

bool clLibraryInstaller::StartNext()
{
    const Step step = m_steps.front();
    m_steps.erase(m_steps.begin());
    m_is_ok = false;
    m_install = ::CreateAsyncProcess(this, step.command, kProcessFlags | step.flags, step.folder);
    return m_install != nullptr;
}

void clLibraryInstaller::Stop()
{
    m_steps.clear();
    if (m_install) {
        m_is_stopped = true;
#ifdef __WXMSW__
        // wxKill() with wxSIGTERM only closes windows, and these programs have none
        m_install->Terminate();
#else
        // The compilers too: the script is the leader of a process group
        wxKill(m_install->GetPid(), wxSIGTERM, nullptr, wxKILL_CHILDREN);
#endif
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
        // Stop() dropped the steps that were left, so this one alone is not a success
        m_is_ok = m_is_ok && !m_is_stopped;
        if (m_is_ok && !m_steps.empty() && StartNext()) {
            delete process;
            return;
        }
        m_steps.clear();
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
