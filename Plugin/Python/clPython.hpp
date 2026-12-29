#pragma once

#include "codelite_exports.h"

#include <map>
#include <string>
#include <vector>
#include <wx/arrstr.h>
#include <wx/string.h>

/// Python projects. CodeLite uses "uv" for them: it makes the environment of a project (the folder ".venv"), adds its
/// libraries, and downloads Python when there is none. Nothing here needs a shell, and all names of folders and
/// programs that are different on Windows are here
namespace clPython
{
constexpr const char* kProjectFile = "pyproject.toml";
constexpr const char* kRequirementsFile = "requirements.txt";
constexpr const char* kEnvironment = ".venv";

/// The uv that CodeLite downloads
constexpr const char* kUvVersion = "0.14.0";

/// The folder where CodeLite puts its own uv
WXDLLIMPEXP_SDK wxString GetUvFolder();
/// uv: the one of CodeLite, or one of the computer. Empty: there is none
WXDLLIMPEXP_SDK wxString FindUv();
/// The debugger of CodeLite (debugpy). It works with every Python, and no project has it in its libraries
WXDLLIMPEXP_SDK wxString GetDebuggerFolder();
WXDLLIMPEXP_SDK bool HasDebugger();

/// One program to start when the Python tools are set up
struct Step {
    wxString text;                 ///< for the user
    std::vector<wxString> command; ///< no shell
    wxString file;                 ///< it worked when this file or folder is there after it
    wxString output;               ///< or when the program wrote this
    bool may_fail = false;         ///< go on also when the program ends with an error (Windows)
};
/// Get uv (when there is none), the tools that complete and check the code, and the debugger. uv downloads Python too
/// when the computer has none. All goes into the folder of CodeLite, and no password is needed
WXDLLIMPEXP_SDK std::vector<Step> GetSetupSteps();
/// Are uv, the tools and the debugger there?
WXDLLIMPEXP_SDK bool IsSetUp();

/// The Python of the environment in `folder`/.venv. It does not check that it is there
WXDLLIMPEXP_SDK wxString GetEnvironmentPython(const wxString& folder);
/// The Python that runs the files of `folder`: of an environment, of the settings or of the computer
WXDLLIMPEXP_SDK wxString FindInterpreter(const wxString& folder);

/// Has this folder a pyproject.toml, a requirements.txt or an environment?
WXDLLIMPEXP_SDK bool IsProject(const wxString& folder);
/// The folder of the project of a file or a folder: this one or one above it, up to `top`. Empty: there is none
WXDLLIMPEXP_SDK wxString FindProject(const wxString& path, const wxString& top = wxEmptyString);

/// Empty: the name is good. Otherwise what is wrong with it
WXDLLIMPEXP_SDK wxString CheckProjectName(const wxString& name);
/// Write the files of a new project (without the environment). Return the file to open, or empty and `error`
WXDLLIMPEXP_SDK wxString CreateProject(const wxString& folder, const wxString& name, wxString& error);

/// A library that a project asks for
struct Requirement {
    std::string name; ///< as it is written
    std::string spec; ///< for example ">=2.0". Can be empty
    int line = 0;     ///< counted from 0
};
/// The "dependencies" of a pyproject.toml: of the project, of its extras and of its groups
WXDLLIMPEXP_SDK std::vector<Requirement> ParsePyproject(const std::string& text);
WXDLLIMPEXP_SDK std::vector<Requirement> ParseRequirements(const std::string& text);
/// "Foo_Bar.baz" and "foo-bar-baz" are the same library
WXDLLIMPEXP_SDK std::string Normalise(const std::string& name);
/// Is it a name of a library (and not, for example, an option of uv)?
WXDLLIMPEXP_SDK bool IsValidName(const std::string& name);
/// The libraries in the environment of `folder`: normalised name -> version
WXDLLIMPEXP_SDK std::map<std::string, std::string> ReadInstalled(const wxString& folder);

/// The library that gives `import <module>`, for the names that are different, for example "cv2" -> "opencv-python".
/// `table`: the content of import-names.txt ("module library" in each line)
WXDLLIMPEXP_SDK std::string GetLibraryOfImport(const std::string& module, const std::string& table);
} // namespace clPython
