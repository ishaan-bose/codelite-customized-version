#include "ClangdChecks.hpp"

#include "StringUtils.h"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "file_logger.h"
#include "fileutils.h"

#include <wx/filename.h>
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
    if (options.unused_code) {
        // Without this flag, clang finds unused names only in a project that is built with -Wall. They stay warnings
        // when the project uses -Werror
        config << "CompileFlags:\n"
                  "  Add: [-Wunused, -Wno-error=unused]\n";
    }

    // The checks that are left out report normal code on almost every page
    wxString add;
    wxString remove;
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
#else
    wxUnusedVar(command);
#endif
}
} // namespace ClangdChecks
