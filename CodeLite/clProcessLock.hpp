#pragma once

#include "codelite_exports.h"

#include <wx/arrstr.h>
#include <wx/string.h>

/// Starts programs of the user in a lock (a view of the computer that shows only the project), because an AI agent can
/// change the files that these programs read. The AI plugin (Plugins/AgentHost) installs the lock while an agent may
/// work in the project. When there is none, everything here does nothing.
class WXDLLIMPEXP_CL clProcessLock
{
public:
    enum class Purpose {
        kBuild,
        kRun,
        kDebug,
        kLanguageServer,
    };

    virtual ~clProcessLock() = default;

    /// The user (or CodeLite) is about to start something. It can ask the user a question. False: do not start it
    virtual bool MayStart(Purpose purpose) = 0;

    /// Change `args` so that the program starts in the lock, or leave them as they are. The environment of this
    /// process is the one that the program should get. False: it must not start, and `why` is one sentence.
    virtual bool Wrap(wxArrayString& args, const wxString& working_directory, Purpose purpose, wxString& why) = 0;

    /// The folder that the builds of the user see as their home folder. Empty: the real one
    virtual wxString GetHomeOfBuilds() const = 0;

    /// Folders in the home folder that the builds can read at their real place, but not change: the libraries that all
    /// projects share
    virtual wxArrayString GetLibraryFolders() const = 0;

    // The same, but safe to call when there is no lock

    static bool CanStart(Purpose purpose);
    static bool Apply(wxArrayString& args, const wxString& working_directory, Purpose purpose, wxString& why);
    /// For a command that is typed into a shell on this computer
    /// The output of a command that is written in the project, like `pkg-config --cflags gtk4` in the compiler options.
    /// The AI can have written it, so it runs in the lock of the builds
    static wxString ExecuteOfProject(const wxString& command);
    static bool ApplyToShellCommand(wxString& command, const wxString& working_directory, wxString& why);

    /// Do the builds of the open project run in a lock now?
    static bool IsBuildLocked();

    /// The real place of a file that a build sees as `path`. Only files in the home folder can be somewhere else
    static wxString GetRealPath(const wxString& path);

    /// `arg` as one word for a POSIX shell
    static wxString Quote(const wxString& arg);

    static clProcessLock* Get();
    /// nullptr: no lock. The caller keeps the ownership
    static void Set(clProcessLock* lock);
};

/// A flag for CreateAsyncProcess(), next to those of IProcessCreateFlags: a build, see clProcessLock. If the lock does
/// not allow the program, a small one starts in its place that prints the reason and fails
constexpr size_t IProcessBuildInLock = (1 << 10);
