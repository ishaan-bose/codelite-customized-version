#include "clCrateInstaller.hpp"

#include "AsyncProcess/processreaderthread.h"
#include "Rust/clCargo.hpp"
#include "clProcessLock.hpp"
#include "clWindowsTools.hpp"
#include "cl_standard_paths.h"
#include "fileutils.h"

#include <map>
#include <set>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/tokenzr.h>
#include <wx/utils.h>

wxDEFINE_EVENT(wxEVT_CRATES_CHECKED, clCommandEvent);
wxDEFINE_EVENT(wxEVT_CRATES_OUTPUT, clCommandEvent);
wxDEFINE_EVENT(wxEVT_CRATES_DONE, clCommandEvent);
wxDEFINE_EVENT(wxEVT_CRATES_MEASURED, clCommandEvent);

namespace
{
constexpr size_t kProcessFlags = IProcessCreateDefault | IProcessNoPty | IProcessKillTree;

std::vector<clCrates::Locked> ReadLock(const wxString& folder)
{
    wxString text;
    const wxFileName file{folder, "Cargo.lock"};
    return file.FileExists() && FileUtils::ReadFileContent(file, text)
               ? clCrates::ParseLock(text.ToStdString(wxConvUTF8))
               : std::vector<clCrates::Locked>();
}

/// The sizes on crates.io, by "serde-1.0.230". They never change
std::map<std::string, long long>& GetKnownSizes()
{
    static std::map<std::string, long long> sizes;
    return sizes;
}
} // namespace

clCrateInstaller::clCrateInstaller(wxEvtHandler* owner)
    : m_owner(owner)
{
    Bind(wxEVT_ASYNC_PROCESS_OUTPUT, &clCrateInstaller::OnOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_STDERR, &clCrateInstaller::OnOutput, this);
    Bind(wxEVT_ASYNC_PROCESS_TERMINATED, &clCrateInstaller::OnTerminated, this);
}

clCrateInstaller::~clCrateInstaller()
{
    Stop();
    for (IProcess** process : {&m_check, &m_work, &m_measure}) {
        if (*process) {
            (*process)->Detach();
            wxDELETE(*process);
        }
    }
}

wxString clCrateInstaller::GetFolder() { return clStandardPaths::Get().GetDataDir() + "/rust-libraries"; }

std::vector<wxString> clCrateInstaller::GetCommand(const wxString& what, const wxString& place)
{
    using clWindowsTools::ToShellPath;
    return {clWindowsTools::GetBash(),
            ToShellPath(GetFolder() + "/crates.sh"),
            ToShellPath(clCargo::FindProgram()),
            what,
            ToShellPath(place)};
}

void clCrateInstaller::Check(const wxString& folder)
{
    if (m_check) {
        // The answer is for another project: its end is ignored, see OnTerminated()
        m_check->Terminate();
        m_check = nullptr;
    }
    m_check_output.clear();
    m_project.reset();
    m_locked.clear();
    m_is_complete = false;
    m_error.clear();
    m_check = ::CreateAsyncProcess(
        this, GetCommand("check", folder + "/" + clCargo::kProjectFile), kProcessFlags | IProcessBuildInLock);
    if (!m_check) {
        ReadCheck();
    }
}

void clCrateInstaller::ReadCheck()
{
    for (const wxString& line : ::wxStringTokenize(m_check_output, "\r\n", wxTOKEN_STRTOK)) {
        wxString rust;
        if (line.StartsWith("@@rust ", &rust)) {
            m_rust = rust.ToStdString();
        } else if (line == "@@complete") {
            m_is_complete = true;
        } else if (line.StartsWith("{")) {
            m_project = clCrates::ParseMetadata(line.ToStdString(wxConvUTF8));
        } else if (!line.StartsWith("@@") && !line.StartsWith("warning:")) {
            m_error << line << "\n";
        }
    }
    if (m_project) {
        m_error.clear();
        m_locked = ReadLock(wxString::FromUTF8(m_project->root));
    }
    Send(wxEVT_CRATES_CHECKED, wxEmptyString, m_is_complete ? 1 : 0);
}

wxArrayString clCrateInstaller::GetMissing() const
{
    if (!m_project || m_is_complete) {
        return {};
    }
    return clCrates::GetMissing(*m_project, m_locked, clCrates::GetInstalled(clCargo::GetCargoHome()));
}

wxString clCrateInstaller::WriteProject(const wxString& name, const Change* change) const
{
    std::vector<clCrates::Dependency> dependencies;
    if (m_project) {
        for (const auto& package : m_project->packages) {
            for (const auto& dependency : package.dependencies) {
                dependencies.push_back(dependency);
                if (change && change->version.empty() && dependency.name == change->name) {
                    // The project keeps its version, and gets more features
                    dependencies.back().features = change->features;
                    dependencies.push_back(dependency);
                }
            }
        }
    }
    if (change && !change->version.empty()) {
        dependencies.push_back({change->name,
                                (change->is_exact ? "=" : "") + change->version,
                                change->features,
                                change->use_default_features});
    }
    return clCrates::WriteDownloadProject(name, dependencies, m_locked);
}

void clCrateInstaller::Download(const Change* change)
{
    m_download_folder = WriteProject("add-library", change);
    if (m_download_folder.empty()) {
        Send(wxEVT_CRATES_DONE, wxEmptyString, 0);
        return;
    }
    StartWork(GetCommand("download", m_download_folder), 0);
}

void clCrateInstaller::StopMeasuring()
{
    if (m_measure) {
        // Its end is ignored, see OnTerminated()
#ifdef __WXMSW__
        // wxKill() with wxSIGTERM only closes windows, and these programs have none
        m_measure->Terminate();
#else
        wxKill(m_measure->GetPid(), wxSIGTERM, nullptr, wxKILL_CHILDREN);
#endif
        m_measure = nullptr;
    }
}

void clCrateInstaller::Measure(const Change& change)
{
    StopMeasuring();
    m_size = 0;
    m_is_resolved = false;
    m_measure_output.clear();
    m_measure_folder = WriteProject("measure", &change);
    if (!m_measure_folder.empty()) {
        m_measure = ::CreateAsyncProcess(this, GetCommand("resolve", m_measure_folder), kProcessFlags);
    }
    if (!m_measure) {
        Send(wxEVT_CRATES_MEASURED, wxEmptyString, 0);
    }
}

void clCrateInstaller::OnMeasured()
{
    bool is_ok = false;
    std::set<std::string> settings;
    auto& sizes = GetKnownSizes();
    for (const wxString& line : ::wxStringTokenize(m_measure_output, "\r\n", wxTOKEN_STRTOK)) {
        wxString rest;
        long long bytes = 0;
        if (line.StartsWith("@@cfg ", &rest)) {
            settings.insert(rest.ToStdString(wxConvUTF8));
        } else if (line.StartsWith("@@size ", &rest) && rest.AfterFirst(' ').ToLongLong(&bytes)) {
            sizes[rest.BeforeFirst(' ').ToStdString(wxConvUTF8)] = bytes;
        }
        is_ok = is_ok || line == "@@done";
    }
    m_measure_output.clear();

    if (!m_is_resolved) {
        if (!is_ok) {
            Send(wxEVT_CRATES_MEASURED, wxEmptyString, 0);
            return;
        }
        m_is_resolved = true;
        m_measure_names.clear();
        const wxString cargo_home = clCargo::GetCargoHome();
        wxString questions;
        for (const auto& library : clCrates::GetToDownload(
                 ReadLock(m_measure_folder), clCrates::GetInstalled(cargo_home), cargo_home, settings)) {
            const std::string name = library.name + "-" + library.version;
            m_measure_names.push_back(name);
            if (!sizes.contains(name)) {
                wxString file = wxString::FromUTF8(name);
                file.Replace("+", "%2B");
                questions << wxString::FromUTF8(name) << " https://static.crates.io/crates/"
                          << wxString::FromUTF8(library.name) << "/" << file << ".crate\n";
            }
        }
        if (!questions.empty() && FileUtils::WriteFileContent(wxFileName(m_measure_folder, "sizes.txt"), questions)) {
            m_measure = ::CreateAsyncProcess(this, GetCommand("sizes", m_measure_folder), kProcessFlags);
            if (m_measure) {
                return;
            }
        }
    }

    bool is_complete = true;
    for (const auto& name : m_measure_names) {
        const auto iter = sizes.find(name);
        is_complete = is_complete && iter != sizes.end();
        m_size += iter == sizes.end() ? 0 : iter->second;
    }
    Send(wxEVT_CRATES_MEASURED, wxEmptyString, is_complete ? 1 : 0);
}

std::vector<clCrates::Locked> clCrateInstaller::GetDownloaded() const { return ReadLock(m_download_folder); }

wxArrayString clCrateInstaller::GetMissing(const wxString& metadata)
{
    const auto project = clCrates::ParseMetadata(metadata.ToStdString(wxConvUTF8));
    return project ? clCrates::GetMissing(*project,
                                          ReadLock(wxString::FromUTF8(project->root)),
                                          clCrates::GetInstalled(clCargo::GetCargoHome()))
                   : wxArrayString();
}

std::vector<wxString> clCrateInstaller::GetDownloadCommand(const wxString& metadata, wxString& folder)
{
    const auto project = clCrates::ParseMetadata(metadata.ToStdString(wxConvUTF8));
    if (!project) {
        return {};
    }
    std::vector<clCrates::Dependency> dependencies;
    for (const auto& package : project->packages) {
        dependencies.insert(dependencies.end(), package.dependencies.begin(), package.dependencies.end());
    }
    folder = clCrates::WriteDownloadProject("build", dependencies, ReadLock(wxString::FromUTF8(project->root)));
    return folder.empty() ? std::vector<wxString>() : GetCommand("download-for-build", folder);
}

void clCrateInstaller::Add(const wxString& manifest, const Change& change)
{
    std::vector<wxString> command = GetCommand("add", manifest);
    // In the lock there is no internet. Without it, Cargo may need it for libraries that are not from crates.io
    command.push_back(clProcessLock::IsBuildLocked() ? "offline" : "online");
    if (!change.use_default_features) {
        command.push_back("--no-default-features");
    }
    if (!change.features.empty()) {
        wxString features;
        for (const auto& feature : change.features) {
            features << (features.empty() ? "" : ",") << wxString::FromUTF8(feature);
        }
        command.push_back("--features");
        command.push_back(features);
    }
    wxString library = wxString::FromUTF8(change.name);
    if (!change.version.empty()) {
        library << "@" << (change.is_exact ? "=" : "") << wxString::FromUTF8(change.version);
    }
    command.push_back(library);
    StartWork(command, IProcessBuildInLock);
}

void clCrateInstaller::StartWork(const std::vector<wxString>& command, size_t flags)
{
    if (m_work) {
        return;
    }
    m_work_output.clear();
    m_is_ok = false;
    m_work = ::CreateAsyncProcess(this, command, kProcessFlags | flags);
    if (!m_work) {
        Send(wxEVT_CRATES_DONE, wxEmptyString, 0);
    }
}

void clCrateInstaller::Stop()
{
    if (m_work) {
        // Cargo too: the script is the leader of a process group
#ifdef __WXMSW__
        // wxKill() with wxSIGTERM only closes windows, and these programs have none
        m_work->Terminate();
#else
        wxKill(m_work->GetPid(), wxSIGTERM, nullptr, wxKILL_CHILDREN);
#endif
    }
}

void clCrateInstaller::OnOutput(clProcessEvent& event)
{
    if (event.GetProcess() == m_check) {
        m_check_output << event.GetOutput();
    } else if (event.GetProcess() == m_measure) {
        m_measure_output << event.GetOutput();
    } else if (event.GetProcess() == m_work) {
        m_work_output << event.GetOutput();
        SendLines(false);
    }
}

void clCrateInstaller::OnTerminated(clProcessEvent& event)
{
    IProcess* process = event.GetProcess();
    if (process == m_check) {
        m_check = nullptr;
        ReadCheck();
    } else if (process == m_measure) {
        m_measure = nullptr;
        OnMeasured();
    } else if (process == m_work) {
        m_work = nullptr;
        SendLines(true);
        Send(wxEVT_CRATES_DONE, wxEmptyString, m_is_ok ? 1 : 0);
    }
    delete process;
}

void clCrateInstaller::SendLines(bool is_end)
{
    if (is_end && !m_work_output.empty()) {
        m_work_output << "\n";
    }
    wxString text;
    int where = wxNOT_FOUND;
    while ((where = m_work_output.Find('\n')) != wxNOT_FOUND) {
        wxString line = m_work_output.Mid(0, where).Trim();
        m_work_output.Remove(0, where + 1);
        if (line == "@@done") {
            m_is_ok = true;
        } else if (!line.StartsWith("@@")) {
            text << line << "\n";
        }
    }
    if (!text.empty()) {
        Send(wxEVT_CRATES_OUTPUT, text, 0);
    }
}

void clCrateInstaller::Send(wxEventType type, const wxString& text, int value)
{
    clCommandEvent event{type};
    event.SetString(text);
    event.SetInt(value);
    m_owner->QueueEvent(event.Clone());
}
