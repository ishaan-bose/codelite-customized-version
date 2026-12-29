#pragma once

#include "LSP/LanguageServerEntry.h"
#include "codelite_exports.h"

#include <optional>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/window.h>

/// The user pressed OK or Apply in the Python page of the preferences, or the tools were installed: the Python language
/// servers must be started again
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_PYTHON_TOOLS_CHANGED, wxCommandEvent);

/// The Python language servers: basedpyright (completion, navigation, types) and ruff (lint warnings, formatting).
/// CodeLite installs them in a private folder. A copy that the user installed (in the PATH) works too
namespace PythonTools
{
struct WXDLLIMPEXP_SDK Settings {
    bool enabled = true;
    wxString type_checking = "basic"; // off, basic, standard or strict
    bool lint = true;                 // show the warnings of ruff
    bool format = true;               // format Python files with ruff
    bool format_on_save = false;
    int line_length = 88;
    wxString interpreter; // empty: find it, see FindInterpreter()

    static Settings Load();
    void Save() const;
    bool operator==(const Settings&) const = default;
};

/// The name of the servers in the language servers configuration
WXDLLIMPEXP_SDK extern const wxString BASEDPYRIGHT;
WXDLLIMPEXP_SDK extern const wxString RUFF;

/// Are both tools on this computer?
WXDLLIMPEXP_SDK bool IsInstalled();

/// A short text for the user: where the tools are, or that they are not installed
WXDLLIMPEXP_SDK wxString GetStatusText();

/// Return the configuration of a server (BASEDPYRIGHT or RUFF), or nothing when it is not installed
WXDLLIMPEXP_SDK std::optional<LanguageServerEntry> CreateServerEntry(const wxString& name, const Settings& settings);

/// Write both servers to the language servers configuration. Other servers for Python are disabled: two of them would
/// report everything twice
WXDLLIMPEXP_SDK void Configure();

/// Download the tools (or update them) and show the progress. Blocks until it is done. Tells the user when it fails
WXDLLIMPEXP_SDK bool Install(wxWindow* parent);

/// Return the Python program of the virtual environment (".venv", "venv" or "env") in `folder` or in one of its parent
/// folders. Return an empty string if there is none
WXDLLIMPEXP_SDK wxString FindVirtualEnvironment(const wxString& folder);

/// "python" or "python3" of the PATH, without the fake one of Windows. Empty: there is none
WXDLLIMPEXP_SDK wxString FindSystemPython();

/// Find the Python that runs the files of `folder`: the one from the settings, or a virtual environment (".venv",
/// "venv" or "env") in `folder` or in a folder above it, or the one in the PATH
WXDLLIMPEXP_SDK wxString FindInterpreter(const wxString& folder);

/// Return the folder that holds the virtual environment of `interpreter`, when it is `folder` or a folder above it.
/// Return an empty string for another interpreter, and for the home folder: it is too big for a project
WXDLLIMPEXP_SDK wxString GetProjectFolder(const wxString& folder, const wxString& interpreter);

/// Return the part of `options` (a JSON object) that a server asks for, for example "basedpyright.analysis". The result
/// is `null` when there is none
WXDLLIMPEXP_SDK nlohmann::json GetConfigurationSection(const wxString& options, const wxString& section);
} // namespace PythonTools
