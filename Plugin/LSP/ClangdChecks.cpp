#include "ClangdChecks.hpp"

#include "StringUtils.h"
#include "clWindowsTools.hpp"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "file_logger.h"
#include "fileutils.h"

#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/tokenzr.h>
#include <wx/utils.h>

namespace
{
constexpr const char* kEnvCommand = "/usr/bin/env";

/// The folder that clangd uses instead of ~/.config
wxString GetConfigHome() { return clStandardPaths::Get().GetUserDataDir() + "/clangd-config"; }

wxFileName GetConfigFile(const wxString& config_home) { return wxFileName(config_home + "/clangd", "config.yaml"); }

wxString GetUserConfigHome()
{
    wxString home;
    if (!::wxGetEnv("XDG_CONFIG_HOME", &home) || home.empty()) {
        home = wxFileName::GetHomeDir() + "/.config";
    }
    return home;
}
} // namespace

namespace ClangdChecks
{
Options ReadOptions()
{
    Options options;
    options.unused_code = clConfig::Get().Read(kConfigGreyUnusedCode, options.unused_code);
    options.common_mistakes = clConfig::Get().Read(kConfigCheckCommonMistakes, options.common_mistakes);
    options.bugs = clConfig::Get().Read(kConfigCheckBugs, options.bugs);
    options.performance = clConfig::Get().Read(kConfigCheckPerformance, options.performance);
    options.modernize = clConfig::Get().Read(kConfigCheckModernize, options.modernize);
    options.missing_includes = clConfig::Get().Read(kConfigCheckMissingIncludes, options.missing_includes);
    return options;
}

wxString BuildConfig(const Options& options, const wxString& user_config)
{
    wxString config = "# CodeLite writes this file again when it starts clangd: do not edit it.\n"
                      "# Use File > Preferences > Settings > Code, or your own file: ~/.config/clangd/config.yaml\n";
    // Without these flags, clang finds unused names only in a project that is built with -Wall. They stay warnings
    // when the project uses -Werror
    wxString flags;
    if (options.unused_code) {
        flags << ", -Wunused, -Wno-error=unused";
    }
    if (options.common_mistakes) {
        for (const char* name : {"shadow", "implicit-fallthrough", "sign-compare", "float-conversion"}) {
            flags << ", -W" << name << ", -Wno-error=" << name;
        }
    }
    if (!flags.empty()) {
        config << "CompileFlags:\n"
               << "  Add: [" << flags.Mid(2) << "]\n";
    }

    // The checks that are left out report normal code on almost every page
    wxString add;
    wxString remove;
    if (options.common_mistakes) {
        // Checks that are quiet on normal code
        add << ", bugprone-branch-clone, bugprone-infinite-loop, bugprone-string-constructor, "
               "bugprone-string-integer-assignment, cppcoreguidelines-slicing, misc-redundant-expression, "
               "readability-suspicious-call-argument";
    }
    if (options.bugs) {
        add << ", bugprone-*";
        remove << ", bugprone-easily-swappable-parameters";
    }
    if (options.performance) {
        add << ", performance-*";
        remove << ", performance-avoid-endl, performance-enum-size";
    }
    if (options.modernize) {
        add << ", modernize-*";
        remove << ", modernize-use-trailing-return-type, modernize-avoid-c-arrays, modernize-use-nodiscard";
    }
    if (options.missing_includes || !add.empty()) {
        config << "Diagnostics:\n";
    }
    if (options.missing_includes) {
        config << "  MissingIncludes: Strict\n";
    }
    if (!add.empty()) {
        config << "  ClangTidy:\n"
               << "    Add: [" << add.Mid(2) << "]\n"
               << "    Remove: [" << remove.Mid(2) << "]\n";
    }

    // The user's file comes last: when both have a value, clangd uses the last one
    if (!user_config.empty()) {
        config << "---\n" << user_config;
    }
    return config;
}

wxString MergeIntoUserConfig(const wxString& file, const wxString& config)
{
    const wxString begin = "# >>> CodeLite writes this part again: do not edit it\n";
    const wxString end = "# <<< CodeLite\n";
    wxString user = file;
    user.Replace("\r\n", "\n");
    if (const int from = user.Find(begin); from != wxNOT_FOUND) {
        const size_t to = user.find(end, from);
        if (to != wxString::npos) {
            user.erase(from, to + end.length() - from);
        }
    }
    // Only the lines that do something. "---" ends this part, so a key can be in both parts
    wxString body = config;
    while (body.StartsWith("#")) {
        body = body.AfterFirst('\n');
    }
    if (const int user_part = body.Find("\n---\n"); user_part != wxNOT_FOUND) {
        body = body.Left(user_part + 1);
    }
    if (body.empty()) {
        return user;
    }
    // clangd reports an empty part between two "---" as a mistake, so it is only there when the user has lines
    wxString separator;
    for (const wxString& line : ::wxStringTokenize(user, "\n", wxTOKEN_STRTOK)) {
        const wxString text = wxString(line).Trim().Trim(false);
        if (!text.empty() && !text.StartsWith("#")) {
            separator = text == "---" ? "" : "---\n";
            break;
        }
    }
    return begin + body + separator + end + user;
}

bool IsClangd(const wxArrayString& command)
{
    size_t i = 0;
    if (!command.empty() && StringUtils::StripDoubleQuotes(command[0]) == kEnvCommand) {
        // Skip the part that AddConfigToCommand() adds: /usr/bin/env NAME=VALUE
        for (++i; i < command.size() && command[i].Contains("="); ++i) {}
    }
    return i < command.size() &&
           wxFileName(StringUtils::StripDoubleQuotes(command[i])).GetFullName().StartsWith("clangd");
}

wxString GetUserConfigFile()
{
#ifdef __WXGTK__
    return GetConfigFile(GetUserConfigHome()).GetFullPath();
#else
    return wxEmptyString;
#endif
}

bool WriteConfig()
{
#ifdef __WXGTK__
    wxString user_config;
    const wxFileName user_file = GetConfigFile(GetUserConfigHome());
    if (user_file.FileExists()) {
        FileUtils::ReadFileContent(user_file, user_config);
    }
    const wxString config = BuildConfig(ReadOptions(), user_config);

    const wxFileName file = GetConfigFile(GetConfigHome());
    wxString old_config;
    if (file.FileExists() && FileUtils::ReadFileContent(file, old_config) && old_config == config) {
        return false;
    }
    file.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    if (!FileUtils::WriteFileContent(file, config)) {
        clWARNING() << "Failed to write the clangd configuration:" << file.GetFullPath() << endl;
        return false;
    }
    return true;
#elif defined(__WXMSW__)
    wxString local_app_data;
    if (!::wxGetEnv("LOCALAPPDATA", &local_app_data) || local_app_data.empty()) {
        return false;
    }
    const wxFileName file = GetConfigFile(local_app_data);
    wxString old_config;
    const bool exists = file.FileExists() && FileUtils::ReadFileContent(file, old_config);
    const Options options = ReadOptions();
    const bool has_checks = options.bugs || options.performance || options.modernize || options.missing_includes;
    if (exists && !has_checks && !old_config.Contains("# >>> CodeLite")) {
        return false; // the file of the user, with nothing of CodeLite in it
    }
    const wxString config = MergeIntoUserConfig(old_config, BuildConfig(options, wxEmptyString));
    if (config == old_config) {
        return false;
    }
    file.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    if (!FileUtils::WriteFileContent(file, config)) {
        clWARNING() << "Failed to write the clangd configuration:" << file.GetFullPath() << endl;
        return false;
    }
    return true;
#else
    return false;
#endif
}

void AddConfigToCommand(wxArrayString& command)
{
#ifdef __WXGTK__
    // Only clangd must see the variable. Without the file, clangd would ignore the user's configuration
    if (GetConfigFile(GetConfigHome()).FileExists()) {
        command.Insert("XDG_CONFIG_HOME=" + GetConfigHome(), 0);
        command.Insert(kEnvCommand, 0);
    }
#elif defined(__WXMSW__)
    // clangd asks only these compilers where their headers are. Without it, the headers of g++ can be missing
    wxString folder = clWindowsTools::GetMingwRoot();
    if (!folder.empty()) {
        folder << "\\bin";
    } else {
        // The user's own MinGW, such as C:\mingw64
        wxPathList paths;
        paths.AddEnvList("PATH");
        if (const wxString gpp = paths.FindAbsoluteValidPath("g++.exe"); !gpp.empty()) {
            folder = wxFileName(gpp).GetPath();
        }
    }
    if (!folder.empty() && IsClangd(command)) {
        const wxString bin = clWindowsTools::ToShellPath(folder) + "/";
        // Also the names with the target in front, such as x86_64-w64-mingw32-g++.exe, that Xmake and CMake write
        command.Insert("--query-driver=" + bin + "g*.exe," + bin + "c*.exe," + bin + "*-g*.exe," + bin + "*-c*.exe", 1);
    }
#else
    wxUnusedVar(command);
#endif
}
} // namespace ClangdChecks
