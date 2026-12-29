#include "clPython.hpp"

#include "LSP/PythonTools.hpp"
#include "Platform/Platform.hpp"
#include "clWindowsSetup.hpp"
#include "cl_standard_paths.h"
#include "fileutils.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/regex.h>
#include <wx/utils.h>

namespace
{
#ifdef __WXMSW__
constexpr bool IS_WINDOWS = true;
const wxString SCRIPTS_FOLDER = "Scripts";
const wxString EXE = ".exe";
#else
constexpr bool IS_WINDOWS = false;
const wxString SCRIPTS_FOLDER = "bin";
const wxString EXE = "";
#endif

wxString Join(const wxString& folder, const wxString& name) { return wxFileName(folder, name).GetFullPath(); }

std::string Trim(const std::string& text)
{
    const size_t begin = text.find_first_not_of(" \t\r");
    return begin == std::string::npos ? std::string() : text.substr(begin, text.find_last_not_of(" \t\r") - begin + 1);
}

/// "numpy>=2; python_version > '3'" -> numpy and ">=2"
bool SplitRequirement(const std::string& text, std::string& name, std::string& spec)
{
    const std::string line = Trim(text.substr(0, text.find(';')));
    size_t end = 0;
    while (end < line.size() && (std::isalnum(static_cast<unsigned char>(line[end])) || line[end] == '-' ||
                                 line[end] == '_' || line[end] == '.')) {
        ++end;
    }
    name = line.substr(0, end);
    if (!clPython::IsValidName(name)) {
        return false;
    }
    spec = Trim(line.substr(end));
    if (spec.starts_with("[")) { // extras: "fastapi[standard]>=1"
        const size_t close = spec.find(']');
        spec = close == std::string::npos ? std::string() : Trim(spec.substr(close + 1));
    }
    return true;
}

/// Is there a library of this name that many people use?
bool IsPopularLibrary(const wxString& name)
{
    const std::string wanted = clPython::Normalise(name.ToStdString(wxConvUTF8));
    std::ifstream file{(clStandardPaths::Get().GetDataDir() + "/python-libraries/popular.txt").ToStdString(wxConvUTF8)};
    for (std::string line; std::getline(file, line);) {
        if (clPython::Normalise(Trim(line)) == wanted) {
            return true;
        }
    }
    return false;
}
} // namespace

wxString clPython::GetUvFolder() { return Join(clStandardPaths::Get().GetUserDataDir(), "uv"); }

wxString clPython::FindUv()
{
#ifdef __WXMSW__
    // The PATH of CodeLite has the Python of MSYS2 (gdb needs it). Its environments have other folders and it can not
    // use the ready-made libraries of pypi.org, so uv takes only a Python that it downloads itself
    ::wxSetEnv("UV_PYTHON_PREFERENCE", "only-managed");
#endif
    const wxString own = Join(GetUvFolder(), "uv" + EXE);
    if (wxFileName::FileExists(own)) {
        return own;
    }
    if (const auto found = ThePlatform->Which("uv")) {
        return *found;
    }
    // Where the installer of uv puts it. It is often not in the PATH of a desktop session
    const wxString local = wxFileName::GetHomeDir() + "/.local/bin/uv" + EXE;
    return wxFileName::FileExists(local) ? local : wxString();
}

wxString clPython::GetDebuggerFolder() { return Join(clStandardPaths::Get().GetUserDataDir(), "python-debugger"); }

bool clPython::HasDebugger() { return wxFileName::DirExists(Join(GetDebuggerFolder(), "debugpy")); }

bool clPython::IsSetUp() { return !FindUv().empty() && PythonTools::IsInstalled() && HasDebugger(); }

std::vector<clPython::Step> clPython::GetSetupSteps()
{
    std::vector<Step> steps;
    wxString uv = FindUv();
    if (uv.empty()) {
        // The file of the release page on GitHub. Its sum is checked, so it is the one that was tested
        const wxString folder = GetUvFolder();
        wxFileName::Mkdir(folder, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        uv = Join(folder, "uv" + EXE);
        const wxString release = wxString("https://github.com/astral-sh/uv/releases/download/") + kUvVersion + "/";
        if (IS_WINDOWS) {
            const wxString archive = Join(folder, "uv-x86_64-pc-windows-msvc.zip");
            steps = clWindowsSetup::GetDownloadSteps(_("Downloading uv..."),
                                                     release + "uv-x86_64-pc-windows-msvc.zip",
                                                     "4599e5fcab7f4eb1c1524c2ead0a95f825971b5d32015cdc22477193b4b7e27f",
                                                     archive);
            // The tar of Windows can read a zip
            steps.push_back({_("Unpacking uv..."),
                             {clWindowsSetup::GetSystemProgram("tar.exe"), "-xf", archive, "-C", folder},
                             uv,
                             {}});
            steps.push_back(
                {_("Unpacking uv..."), {clWindowsSetup::GetSystemProgram("cmd.exe"), "/c", "del", archive}, {}, {}});
        } else {
            const bool is_arm = wxGetCpuArchitectureName().Lower().Contains("aarch64");
            const wxString name = wxString("uv-") + (is_arm ? "aarch64" : "x86_64") + "-unknown-linux-gnu.tar.gz";
            const wxString sum = is_arm ? "8c02faed8eca1fba99194a9ee56c4795ff78d894bb28559cc2898257d7a88fef"
                                        : "5ef099434875a9c9178db4c6d058b829f9b0619aaf9258ee38dec848acc216b9";
            const wxString archive = Join(folder, name);
            steps.push_back({_("Downloading uv..."),
                             {"curl", "-fsSL", "--retry", "2", "-o", archive, release + name},
                             archive,
                             {}});
            steps.push_back({_("Checking the file..."), {"sha256sum", archive}, {}, sum});
            steps.push_back(
                {_("Unpacking uv..."), {"tar", "xzf", archive, "-C", folder, "--strip-components=1"}, uv, {}});
            steps.push_back({_("Unpacking uv..."), {"rm", "-f", archive}, {}, {}});
        }
    }

    const wxString tools = Join(clStandardPaths::Get().GetUserDataDir(), "python-tools");
    const wxString python = tools + "/" + SCRIPTS_FOLDER + "/python" + EXE;
    steps.push_back({_("Preparing Python..."), {uv, "venv", "--allow-existing", tools}, python, {}});
    steps.push_back({_("Downloading the code tools (basedpyright and ruff)..."),
                     {uv, "pip", "install", "--python", python, "--upgrade", "basedpyright", "ruff"},
                     tools + "/" + SCRIPTS_FOLDER + "/ruff" + EXE,
                     {}});
    steps.push_back(
        {_("Downloading the debugger (debugpy)..."),
         {uv, "pip", "install", "--python", python, "--target", GetDebuggerFolder(), "--upgrade", "debugpy"},
         Join(GetDebuggerFolder(), "debugpy"),
         {}});
    return steps;
}

wxString clPython::GetEnvironmentPython(const wxString& folder)
{
    return folder + "/" + kEnvironment + "/" + SCRIPTS_FOLDER + "/python" + EXE;
}

wxString clPython::FindInterpreter(const wxString& folder) { return PythonTools::FindInterpreter(folder); }

bool clPython::IsProject(const wxString& folder)
{
    return !folder.empty() && (wxFileName::FileExists(folder + "/" + kProjectFile) ||
                               wxFileName::FileExists(folder + "/" + kRequirementsFile) ||
                               wxFileName::FileExists(folder + "/" + kEnvironment + "/pyvenv.cfg"));
}

wxString clPython::FindProject(const wxString& path, const wxString& top)
{
    if (path.empty()) {
        return {};
    }
    wxFileName folder =
        wxFileName::DirExists(path) ? wxFileName::DirName(path) : wxFileName::DirName(wxFileName(path).GetPath());
    while (true) {
        const wxString current = folder.GetPath();
        if (IsProject(current)) {
            return current;
        }
        if (folder.GetDirCount() == 0 || current == top || current == wxFileName::GetHomeDir()) {
            return {};
        }
        folder.RemoveLastDir();
    }
}

wxString clPython::CheckProjectName(const wxString& name)
{
    static const wxRegEx good("^[A-Za-z0-9]([A-Za-z0-9_-]*[A-Za-z0-9])?$");
    if (name.empty()) {
        return _("Give the project a name");
    }
    if (!good.Matches(name)) {
        return _("Use only letters, digits, - and _ in the name");
    }
    return {};
}

wxString clPython::CreateProject(const wxString& folder, const wxString& name, wxString& error)
{
    error = CheckProjectName(name);
    if (!error.empty()) {
        return {};
    }
    if (wxFileName::Exists(folder)) {
        error = _("There is already something with this name in this location");
        return {};
    }
    // uv refuses to add a library with the name of the project, so a project "requests" is "requests-app" inside
    wxString inside = name.Lower();
    if (IsPopularLibrary(inside)) {
        inside << "-app";
    }
    wxString toml;
    toml << "[project]\n"
         << "name = \"" << inside << "\"\n"
         << "version = \"0.1.0\"\n"
         << "requires-python = \">=3.10\"\n"
         << "dependencies = []\n";
    const wxString main = "def main() -> None:\n"
                          "    print(\"Hello from Python!\")\n"
                          "\n\n"
                          "if __name__ == \"__main__\":\n"
                          "    main()\n";
    const wxString ignore = "__pycache__/\n.venv/\n.codelite/\n";
    const bool ok = wxFileName::Mkdir(folder, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL) &&
                    FileUtils::WriteFileContent(wxFileName(folder, kProjectFile), toml) &&
                    FileUtils::WriteFileContent(wxFileName(folder, "main.py"), main) &&
                    FileUtils::WriteFileContent(wxFileName(folder, ".gitignore"), ignore);
    if (!ok) {
        error = wxString::Format(_("CodeLite can not write in the folder:\n%s"), folder);
        return {};
    }
    return Join(folder, "main.py");
}

std::string clPython::Normalise(const std::string& name)
{
    std::string result;
    for (const char c : name) {
        if (c == '-' || c == '_' || c == '.') {
            if (!result.empty() && result.back() != '-') {
                result += '-';
            }
        } else {
            result += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return result;
}

bool clPython::IsValidName(const std::string& name)
{
    return !name.empty() && std::isalnum(static_cast<unsigned char>(name.front())) &&
           std::ranges::all_of(name, [](char c) {
               return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.';
           });
}

std::vector<clPython::Requirement> clPython::ParsePyproject(const std::string& text)
{
    std::vector<Requirement> result;
    std::istringstream stream{text};
    std::string line;
    std::string table;
    bool in_list = false;
    int number = -1;

    // Take the texts between quotes of a line of a list. Return false when the list ends here
    const auto read = [&result, &number](const std::string& part) {
        for (size_t i = 0; i < part.size(); ++i) {
            const char c = part[i];
            if (c == '#') {
                break;
            }
            if (c == ']') {
                return false;
            }
            if (c != '"' && c != '\'') {
                continue;
            }
            const size_t end = part.find(c, i + 1);
            if (end == std::string::npos) {
                break;
            }
            Requirement requirement;
            requirement.line = number;
            if (SplitRequirement(part.substr(i + 1, end - i - 1), requirement.name, requirement.spec)) {
                result.push_back(requirement);
            }
            i = end;
        }
        return true;
    };

    while (std::getline(stream, line)) {
        ++number;
        const std::string trimmed = Trim(line);
        if (in_list) {
            in_list = read(trimmed);
            continue;
        }
        if (trimmed.starts_with("[")) {
            table = Trim(trimmed.substr(1, trimmed.find(']') - 1));
            continue;
        }
        const size_t equals = trimmed.find('=');
        if (equals == std::string::npos || trimmed.starts_with("#")) {
            continue;
        }
        const std::string key = Trim(trimmed.substr(0, equals));
        const std::string value = Trim(trimmed.substr(equals + 1));
        const bool is_list = (table == "project" && key == "dependencies") ||
                             table == "project.optional-dependencies" || table == "dependency-groups";
        if (is_list && value.starts_with("[")) {
            in_list = read(value.substr(1));
        }
    }
    return result;
}

std::vector<clPython::Requirement> clPython::ParseRequirements(const std::string& text)
{
    std::vector<Requirement> result;
    std::istringstream stream{text};
    std::string line;
    for (int number = 0; std::getline(stream, line); ++number) {
        Requirement requirement;
        requirement.line = number;
        const std::string trimmed = Trim(line.substr(0, line.find('#')));
        // Lines with options or addresses are not names
        if (!trimmed.empty() && trimmed.find("://") == std::string::npos &&
            SplitRequirement(trimmed, requirement.name, requirement.spec)) {
            result.push_back(requirement);
        }
    }
    return result;
}

std::map<std::string, std::string> clPython::ReadInstalled(const wxString& folder)
{
    std::map<std::string, std::string> result;
    const wxString venv = folder + "/" + kEnvironment;
    wxArrayString packages;
#ifdef __WXMSW__
    packages.Add(venv + "/Lib/site-packages");
#else
    wxString name;
    wxDir lib;
    if (wxDirExists(venv + "/lib") && lib.Open(venv + "/lib")) {
        for (bool more = lib.GetFirst(&name, "python*", wxDIR_DIRS); more; more = lib.GetNext(&name)) {
            packages.Add(venv + "/lib/" + name + "/site-packages");
        }
    }
#endif
    for (const wxString& path : packages) {
        wxDir dir;
        if (!wxDirExists(path) || !dir.Open(path)) {
            continue;
        }
        wxString entry;
        for (bool more = dir.GetFirst(&entry, "*.dist-info", wxDIR_DIRS); more; more = dir.GetNext(&entry)) {
            const wxString both = entry.BeforeLast('.'); // "name-1.0"
            result[Normalise(both.BeforeLast('-').ToStdString(wxConvUTF8))] =
                both.AfterLast('-').ToStdString(wxConvUTF8);
        }
    }
    return result;
}

std::string clPython::GetLibraryOfImport(const std::string& module, const std::string& table)
{
    std::istringstream stream{table};
    std::string line;
    while (std::getline(stream, line)) {
        std::istringstream words{line};
        std::string from;
        std::string to;
        if (words >> from >> to && from == module) {
            return to;
        }
    }
    return module;
}
