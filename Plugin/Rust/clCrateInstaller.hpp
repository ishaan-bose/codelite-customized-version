#pragma once

#include "AsyncProcess/asyncprocess.h"
#include "clCrates.hpp"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <optional>
#include <vector>
#include <wx/event.h>

/// Check() ended. GetInt() is 1 when all libraries of the project are on this computer. See also GetProject()
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_CRATES_CHECKED, clCommandEvent);
/// GetString() is text for the user
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_CRATES_OUTPUT, clCommandEvent);
/// Download() or Add() ended. GetInt() is 1 when it worked
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_CRATES_DONE, clCommandEvent);
/// Measure() ended. GetInt() is 1 when all sizes are known. See GetSize()
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_CRATES_MEASURED, clCommandEvent);

/// Finds out which libraries a Cargo project uses, downloads them, and adds new ones. It runs the script
/// Runtime/rust-libraries/crates.sh. The events go to `owner`.
///
/// Nothing here runs code of the project or of a library, so it needs no question about trust. Only Download()
/// downloads libraries: call it after the user agreed. Measure() only asks crates.io for names, versions and sizes.
class WXDLLIMPEXP_SDK clCrateInstaller : public wxEvtHandler
{
public:
    /// What Add() writes into Cargo.toml
    struct Change {
        std::string name;
        std::string version; // empty: the newest one, or the one that the project has already
        bool is_exact = false;
        std::vector<std::string> features;
        bool use_default_features = true;
    };

    explicit clCrateInstaller(wxEvtHandler* owner);
    ~clCrateInstaller() override;

    /// Read the project in `folder` (a folder with Cargo.toml). It never uses the internet
    void Check(const wxString& folder);
    bool IsChecking() const { return m_check != nullptr; }
    /// The result of the last Check(). Empty: Cargo does not understand the Cargo.toml, see GetError()
    const std::optional<clCrates::Project>& GetProject() const { return m_project; }
    const std::vector<clCrates::Locked>& GetLocked() const { return m_locked; }
    const wxString& GetError() const { return m_error; }
    /// The version of the installed Rust, like "1.90.0"
    const std::string& GetRustVersion() const { return m_rust; }
    /// Names for a question to the user. Empty when nothing is missing
    wxArrayString GetMissing() const;

    /// Download what the project of the last Check() needs, and the library of `change`, if there is one. The files of
    /// the project are not changed
    void Download(const Change* change = nullptr);
    /// How much does Download() download? A new question replaces the one that runs
    void Measure(const Change& change);
    void StopMeasuring();
    /// The answer in bytes: everything that is not on this computer yet
    long long GetSize() const { return m_size; }

    /// All libraries with their versions, after Download()
    std::vector<clCrates::Locked> GetDownloaded() const;
    /// Write the library into this Cargo.toml. After Download(), this needs no internet
    void Add(const wxString& manifest, const Change& change);
    bool IsRunning() const { return m_work != nullptr; }
    void Stop();

    // For a build. `metadata` is the output of "cargo metadata --no-deps"

    /// Names for a question to the user. Only useful when Cargo says that something is missing, see crates.sh
    static wxArrayString GetMissing(const wxString& metadata);
    /// The command that downloads what the project needs, outside of the lock of the AI. `folder` gets the folder of
    /// the small project that is used for this. After success there is a file clXmake::kInstalledFile in it. Empty: it
    /// failed
    static std::vector<wxString> GetDownloadCommand(const wxString& metadata, wxString& folder);

    /// The folder with the scripts and lists
    static wxString GetFolder();

private:
    static std::vector<wxString> GetCommand(const wxString& what, const wxString& place);
    wxString WriteProject(const wxString& name, const Change* change) const;
    void OnMeasured();
    void StartWork(const std::vector<wxString>& command, size_t flags);
    void OnOutput(clProcessEvent& event);
    void OnTerminated(clProcessEvent& event);
    void ReadCheck();
    void SendLines(bool is_end);
    void Send(wxEventType type, const wxString& text, int value);

    wxEvtHandler* m_owner = nullptr;
    IProcess* m_check = nullptr;
    wxString m_check_output;
    std::optional<clCrates::Project> m_project;
    std::vector<clCrates::Locked> m_locked;
    bool m_is_complete = false;
    wxString m_error;
    std::string m_rust;

    IProcess* m_measure = nullptr;
    bool m_is_resolved = false; ///< the versions are known, and now the sizes are asked
    wxString m_measure_output;
    wxString m_measure_folder;
    std::vector<std::string> m_measure_names; ///< "serde-1.0.230"
    long long m_size = 0;

    IProcess* m_work = nullptr;
    wxString m_work_output; ///< the last line, as long as it is not complete
    bool m_is_ok = false;
    wxString m_download_folder;
};
