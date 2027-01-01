#include "clWindowsTools.hpp"

#include <algorithm>
#include <utility>
#include <wx/filename.h>
#include <wx/tokenzr.h>
#include <wx/utils.h>

#ifdef __WXMSW__
#include "Platform/Platform.hpp"
#include "cl_standard_paths.h"
#endif

namespace clWindowsTools
{
wxString GetToolsFolderFor(const wxString& local_app_data)
{
    const bool is_simple =
        !local_app_data.empty() && std::all_of(local_app_data.begin(), local_app_data.end(), [](auto c) {
            const auto value = static_cast<wxUniChar>(c).GetValue();
            return value > 32 && value < 127;
        });
    if (is_simple) {
        return local_app_data + "\\CodeLite\\tools";
    }
    // Each user needs an own folder: a number that comes from the user's folder (FNV-1a)
    wxUint32 hash = 2166136261u;
    for (const wxUniChar c : local_app_data) {
        hash = (hash ^ c.GetValue()) * 16777619u;
    }
    return wxString::Format("C:\\CodeLiteTools-%08x", hash);
}

#ifdef __WXMSW__

wxString GetToolsFolder()
{
    wxString local_app_data;
    ::wxGetEnv("LOCALAPPDATA", &local_app_data);
    return GetToolsFolderFor(local_app_data);
}

wxString GetMsysRoot()
{
    // MSYS2::FindInstallDir() looks in GetToolsFolder() first
    const auto found = ThePlatform->FindInstallDir();
    return found ? *found : wxString();
}

wxString GetMingwRoot()
{
    const wxString msys = GetMsysRoot();
    for (const char* name : {"\\ucrt64", "\\mingw64"}) {
        if (!msys.empty() && wxFileName::FileExists(msys + name + "\\bin\\g++.exe")) {
            return msys + name;
        }
    }
    return {};
}

wxArrayString GetPathFolders()
{
    wxArrayString folders;
    if (const wxString mingw = GetMingwRoot(); !mingw.empty()) {
        folders.Add(mingw + "\\bin");
    }
    if (const wxString msys = GetMsysRoot(); !msys.empty()) {
        folders.Add(msys + "\\usr\\bin");
    }
    return folders;
}

void AddToPath()
{
    wxString path;
    ::wxGetEnv("PATH", &path);
    wxArrayString parts = ::wxStringTokenize(path, ";", wxTOKEN_STRTOK);
    const wxString mingw = GetMingwRoot();
    const wxString msys = GetMsysRoot();
    if (!mingw.empty() && parts.Index(mingw + "\\bin", false) == wxNOT_FOUND) {
        parts.Insert(mingw + "\\bin", 0);
    }
    if (!msys.empty() && parts.Index(msys + "\\usr\\bin", false) == wxNOT_FOUND) {
        parts.Add(msys + "\\usr\\bin");
    }
    // Where the installers of the AI agents put them. They change the PATH of the user, not of a running program
    wxString local;
    ::wxGetEnv("LOCALAPPDATA", &local);
    for (const wxString& folder : {wxGetHomeDir() + "\\.local\\bin", local + "\\Programs\\OpenAI\\Codex\\bin"}) {
        if (wxFileName::DirExists(folder) && parts.Index(folder, false) == wxNOT_FOUND) {
            parts.Add(folder);
        }
    }
    // The Xmake of MSYS2 has only scripts in "bin". The program itself is here
    if (const wxString xmake = mingw + "\\share\\xmake";
        !mingw.empty() && wxFileName::FileExists(xmake + "\\xmake.exe") && parts.Index(xmake, false) == wxNOT_FOUND) {
        parts.Add(xmake);
    }
    ::wxSetEnv("PATH", ::wxJoin(parts, ';', 0));

    // pkg-config names the folder of the compiler's own headers, as "ucrt64/bin/../include". Xmake passes that on with
    // -isystem, and then g++ does not find the headers of C anymore (GMP and others). This tells pkg-config to leave
    // that folder out
    wxString includes;
    if (!mingw.empty() && !::wxGetEnv("PKG_CONFIG_SYSTEM_INCLUDE_PATH", &includes)) {
        const wxString root = ToShellPath(mingw);
        ::wxSetEnv("PKG_CONFIG_SYSTEM_INCLUDE_PATH", root + "/include;" + root + "/bin/../include");
    }

    // A login shell of MSYS2 (bash in the terminal) makes a new PATH. Ask it for the compiler and our PATH too, and to
    // stay in the folder that it starts in
    if (!mingw.empty()) {
        for (const auto& [name, value] : {std::pair{"MSYSTEM", mingw.EndsWith("mingw64") ? "MINGW64" : "UCRT64"},
                                          std::pair{"MSYS2_PATH_TYPE", "inherit"},
                                          std::pair{"CHERE_INVOKING", "1"}}) {
            if (wxString old; !::wxGetEnv(name, &old)) {
                ::wxSetEnv(name, value);
            }
        }
    }

    const wxString tools = GetToolsFolder();
    // What Xmake and uv download goes into the folder of the tools, so the uninstaller can remove it. A folder that is
    // there already stays in use. It also keeps Xmake away from a user folder that can not be used for tools
    wxString roaming;
    ::wxGetEnv("APPDATA", &roaming);
    const auto use_tools_folder = [&tools = std::as_const(tools)](
                                      const wxString& variable, const wxString& name, const wxArrayString& usual) {
        wxString value;
        if (::wxGetEnv(variable, &value)) {
            return;
        }
        for (const wxString& folder : usual) {
            if (wxFileName::DirExists(folder)) {
                return;
            }
        }
        ::wxSetEnv(variable, tools + name);
    };
    if (!local.empty()) {
        use_tools_folder("XMAKE_GLOBALDIR", "", {local + "\\.xmake", roaming + "\\.xmake"});
        use_tools_folder("UV_CACHE_DIR", "\\uv-cache", {local + "\\uv"});
        use_tools_folder("UV_PYTHON_INSTALL_DIR", "\\python", {roaming + "\\uv"});
    }
}

wxString GetBash()
{
    const wxString msys = GetMsysRoot();
    wxArrayString candidates;
    if (!msys.empty()) {
        candidates.Add(msys + "\\usr\\bin\\bash.exe");
    }
    wxString programs;
    if (::wxGetEnv("ProgramFiles", &programs)) {
        candidates.Add(programs + "\\Git\\bin\\bash.exe");
    }
    for (const wxString& path : candidates) {
        if (wxFileName::FileExists(path)) {
            return path;
        }
    }
    // Where it will be: a start fails with a clear path, and does not run the bash.exe of Windows
    return GetToolsFolder() + "\\msys64\\usr\\bin\\bash.exe";
}

wxString GetSh() { return GetBash(); }

void HoldConsole(long pid)
{
    const wxString runner = clStandardPaths::Get().GetBinaryFullPath("codelite-exec");
    if (pid > 0) {
        ::wxExecute(wxString::Format("\"%s\" --hold %ld", runner, pid), wxEXEC_ASYNC | wxEXEC_HIDE_CONSOLE);
    }
}

wxString ToShellPath(const wxString& path)
{
    wxString result = path;
    result.Replace("\\", "/");
    return result;
}

#else

wxString GetToolsFolder() { return {}; }
wxString GetMsysRoot() { return {}; }
wxString GetMingwRoot() { return {}; }
wxArrayString GetPathFolders() { return {}; }
void AddToPath() {}
void HoldConsole(long) {}
wxString GetSh() { return "/bin/sh"; }
wxString GetBash() { return "/bin/bash"; }
wxString ToShellPath(const wxString& path) { return path; }

#endif
} // namespace clWindowsTools
