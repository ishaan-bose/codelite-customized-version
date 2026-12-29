#include "PythonTools.hpp"

#include "AsyncProcess/asyncprocess.h"
#include "LSP/LanguageServerConfig.h"
#include "Platform/Platform.hpp"
#include "StringUtils.h"
#include "clSystemPackages.hpp"
#include "clWindowsTools.hpp"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "event_notifier.h"
#include "file_logger.h"

#include <memory>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/progdlg.h>
#include <wx/tokenzr.h>

wxDEFINE_EVENT(wxEVT_PYTHON_TOOLS_CHANGED, wxCommandEvent);

namespace PythonTools
{
const wxString BASEDPYRIGHT = "basedpyright";
const wxString RUFF = "ruff";

namespace
{
constexpr const char* kEnabled = "Python/enabled";
constexpr const char* kTypeChecking = "Python/type-checking";
constexpr const char* kLint = "Python/lint";
constexpr const char* kFormat = "Python/format";
constexpr const char* kFormatOnSave = "Python/format-on-save";
constexpr const char* kLineLength = "Python/line-length";
constexpr const char* kInterpreter = "Python/interpreter";
/// The servers that Configure() switched off
constexpr const char* kReplacedServers = "Python/replaced-servers";

#ifdef __WXMSW__
const wxString SCRIPTS_FOLDER = "Scripts";
const wxString EXE = ".exe";
#else
const wxString SCRIPTS_FOLDER = "bin";
const wxString EXE = "";
#endif

wxString JoinPath(const wxString& folder, const wxString& name)
{
    return folder + wxFileName::GetPathSeparator() + name;
}

wxString GetPrivateFolder() { return JoinPath(clStandardPaths::Get().GetUserDataDir(), "python-tools"); }

wxString GetPrivateTool(const wxString& executable)
{
    return JoinPath(JoinPath(GetPrivateFolder(), SCRIPTS_FOLDER), executable + EXE);
}

/// The copy of CodeLite wins over the one in the PATH
std::optional<wxString> FindTool(const wxString& executable)
{
    const wxString path = GetPrivateTool(executable);
    if (wxFileName::FileExists(path)) {
        return path;
    }
    return ThePlatform->Which(executable);
}

std::optional<wxString> FindServer(const wxString& name)
{
    return FindTool(name == BASEDPYRIGHT ? "basedpyright-langserver" : "ruff");
}

nlohmann::json GetBasedPyrightOptions(const Settings& settings)
{
    nlohmann::json analysis = {
        {"typeCheckingMode", settings.type_checking.ToStdString(wxConvUTF8)},
        {"autoImportCompletions", true},
        {"diagnosticMode", "openFilesOnly"},
    };
    if (settings.lint) {
        // ruff reports the same problems, and it can fix them
        analysis["diagnosticSeverityOverrides"] = {{"reportUnusedImport", "none"}, {"reportUnusedExpression", "none"}};
    }
    return {{"basedpyright", {{"analysis", analysis}}}};
}

nlohmann::json GetRuffOptions(const Settings& settings)
{
    return {{"settings",
             {{"lineLength", settings.line_length},
              // the configuration of the project wins (pyproject.toml or ruff.toml), when there is one
              {"configurationPreference", "filesystemFirst"},
              // basedpyright reports unknown names, and it can add the missing import
              {"lint", {{"enable", settings.lint}, {"ignore", {"F821"}}}}}}};
}

void ShowInstallError(wxWindow* parent, const wxString& text)
{
    ::wxMessageBox(text, _("Python tools"), wxOK | wxCENTRE | wxICON_WARNING, parent);
}
} // namespace

Settings Settings::Load()
{
    auto& conf = clConfig::Get();
    Settings settings;
    settings.enabled = conf.Read(kEnabled, settings.enabled);
    settings.type_checking = conf.Read(kTypeChecking, settings.type_checking);
    settings.lint = conf.Read(kLint, settings.lint);
    settings.format = conf.Read(kFormat, settings.format);
    settings.format_on_save = conf.Read(kFormatOnSave, settings.format_on_save);
    settings.line_length = conf.Read(kLineLength, settings.line_length);
    settings.interpreter = conf.Read(kInterpreter, settings.interpreter);
    return settings;
}

void Settings::Save() const
{
    auto& conf = clConfig::Get();
    conf.Write(kEnabled, enabled);
    conf.Write(kTypeChecking, type_checking);
    conf.Write(kLint, lint);
    conf.Write(kFormat, format);
    conf.Write(kFormatOnSave, format_on_save);
    conf.Write(kLineLength, line_length);
    conf.Write(kInterpreter, interpreter);
}

bool IsInstalled() { return FindServer(BASEDPYRIGHT).has_value() && FindServer(RUFF).has_value(); }

wxString GetStatusText()
{
    if (!IsInstalled()) {
        return _("Not installed");
    }
    return wxFileName::FileExists(GetPrivateTool("ruff")) ? _("Installed by CodeLite")
                                                          : _("Installed on this computer");
}

std::optional<LanguageServerEntry> CreateServerEntry(const wxString& name, const Settings& settings)
{
    const auto path = FindServer(name);
    if (!path.has_value()) {
        return std::nullopt;
    }

    const bool is_ruff = name == RUFF;
    wxString command = *path;
    StringUtils::WrapWithQuotes(command);
    command << (is_ruff ? " server" : " --stdio");

    wxArrayString languages;
    languages.Add("python");

    LanguageServerEntry entry;
    entry.SetName(name);
    entry.SetCommand(command);
    entry.SetLanguages(languages);
    entry.SetConnectionString("stdio");
    entry.SetHelper(is_ruff);
    entry.SetEnabled(settings.enabled && (!is_ruff || settings.lint || settings.format));
    entry.SetInitOptions(
        wxString::FromUTF8((is_ruff ? GetRuffOptions(settings) : GetBasedPyrightOptions(settings)).dump()));
    return entry;
}

void Configure()
{
    const Settings settings = Settings::Load();
    auto& config = LanguageServerConfig::Get();
    wxArrayString replaced = clConfig::Get().Read(kReplacedServers, wxArrayString{});
    if (!settings.enabled && !replaced.empty()) {
        // The other servers for Python work again
        for (const wxString& name : replaced) {
            if (config.GetServers().contains(name)) {
                config.GetServer(name).SetEnabled(true);
            }
        }
        replaced.clear();
        clConfig::Get().Write(kReplacedServers, replaced);
        config.Save();
    }

    bool found = false;
    for (const wxString& name : {BASEDPYRIGHT, RUFF}) {
        auto entry = CreateServerEntry(name, settings);
        if (entry.has_value()) {
            config.AddServer(*entry);
            found = true;
        }
    }
    if (!found) {
        return;
    }

    if (settings.enabled) {
        for (auto& [name, entry] : config.GetServers()) {
            if (name != BASEDPYRIGHT && name != RUFF && entry.GetLanguages().size() == 1 &&
                entry.GetLanguages()[0] == "python" && entry.IsEnabled()) {
                entry.SetEnabled(false);
                if (replaced.Index(name) == wxNOT_FOUND) {
                    replaced.Add(name);
                }
            }
        }
        clConfig::Get().Write(kReplacedServers, replaced);
        config.SetEnabled(true);
    }
    config.Save();
}

bool Install(wxWindow* parent)
{
    const auto python = ThePlatform->AnyWhich({"python3", "python"});
    if (!python.has_value()) {
        ShowInstallError(parent, _("Python was not found.") + " " + clSystemPackages::GetInstallHint({"python3"}));
        return false;
    }

    wxProgressDialog dialog(_("Python tools"),
                            _("Downloading basedpyright and ruff. This can take a few minutes..."),
                            100,
                            parent,
                            wxPD_APP_MODAL | wxPD_CAN_ABORT | wxPD_ELAPSED_TIME);

    // The process is polled here, so its events are not needed
    const std::vector<wxString> command = {
        *python, JoinPath(clStandardPaths::Get().GetBinFolder(), "codelite-python-tools"), GetPrivateFolder()};
    std::unique_ptr<IProcess> process(
        ::CreateAsyncProcess(nullptr, command, IProcessCreateDefault | IProcessCreateSync));
    if (!process) {
        ShowInstallError(parent, _("Could not start Python"));
        return false;
    }

    wxString output;
    bool cancelled = false;
    const clStatus status = process->WaitForTerminate([&](const wxString& out, const wxString& err) {
        output << out << err;
        cancelled = !dialog.Pulse();
        return !cancelled;
    });
    if (!status.ok()) {
        clWARNING() << "Python tools:" << status.message() << endl;
    }
    clSYSTEM() << "Python tools:" << output << endl;

    if (cancelled) {
        return false;
    }
    if (!output.Contains("CODELITE-DONE")) {
        // the end of the output says what went wrong
        const wxArrayString lines = ::wxStringTokenize(output, "\r\n", wxTOKEN_STRTOK);
        wxString message = _("The Python tools were not installed. Check the internet connection and try again.");
        message << "\n";
        for (size_t i = lines.size() > 4 ? lines.size() - 4 : 0; i < lines.size(); ++i) {
            message << "\n" << lines[i];
        }
        dialog.Hide();
        ShowInstallError(parent, message);
        return false;
    }
    return true;
}

wxString FindVirtualEnvironment(const wxString& folder)
{
    if (folder.empty()) {
        return wxEmptyString;
    }

    wxFileName dir = wxFileName::DirName(folder);
    while (true) {
        for (const char* name : {".venv", "venv", "env"}) {
            const wxString path = JoinPath(JoinPath(JoinPath(dir.GetPath(), name), SCRIPTS_FOLDER), "python" + EXE);
            if (wxFileName::FileExists(path)) {
                return path;
            }
        }
        if (dir.GetDirCount() == 0) {
            return wxEmptyString;
        }
        dir.RemoveLastDir();
    }
}

wxString FindSystemPython()
{
    // the same order as the search for debugpy
    for (const char* name : {"python", "python3"}) {
#ifdef __WXMSW__
        // CodeLite's PATH starts with MSYS2, whose Python only serves gdb: it is not the user's one. And Windows has a
        // "python.exe" of its own that only opens the Microsoft Store
        const wxString msys = clWindowsTools::GetMsysRoot().Lower();
        wxString path;
        ::wxGetEnv("PATH", &path);
        for (const wxString& folder : ::wxStringTokenize(path, ";", wxTOKEN_STRTOK)) {
            const wxString program = folder + "\\" + name + ".exe";
            const bool is_of_tools = !msys.empty() && folder.Lower().StartsWith(msys);
            if (!is_of_tools && !folder.Contains("\\WindowsApps") && wxFileName::FileExists(program)) {
                return program;
            }
        }
#else
        if (const auto found = ThePlatform->Which(name)) {
            return *found;
        }
#endif
    }
    return {};
}

wxString FindInterpreter(const wxString& folder)
{
    const wxString from_settings = Settings::Load().interpreter;
    if (!from_settings.empty() && wxFileName::FileExists(from_settings)) {
        return from_settings;
    }

    const wxString path = FindVirtualEnvironment(folder);
    // the same order as "Run"
    if (!path.empty()) {
        return path;
    }
    const wxString found = FindSystemPython();
#ifdef __WXMSW__
    // Without a Python of the user: the one that the set-up of CodeLite downloaded
    const wxString own = GetPrivateTool("python");
    if (found.empty() && wxFileName::FileExists(own)) {
        return own;
    }
#endif
    return found;
}

wxString GetProjectFolder(const wxString& folder, const wxString& interpreter)
{
    // <project>/.venv/bin/python
    if (interpreter.empty() || interpreter != FindVirtualEnvironment(folder)) {
        return wxEmptyString;
    }
    wxFileName dir = wxFileName::DirName(wxFileName(interpreter).GetPath());
    dir.RemoveLastDir();
    dir.RemoveLastDir();
    const wxString project = dir.GetPath();
    return dir.GetDirCount() == 0 || project == wxFileName::GetHomeDir() ? wxString() : project;
}

nlohmann::json GetConfigurationSection(const wxString& options, const wxString& section)
{
    auto json = nlohmann::json::parse(options.ToStdString(wxConvUTF8), nullptr, false);
    for (const wxString& name : ::wxStringTokenize(section, ".", wxTOKEN_STRTOK)) {
        const std::string key = name.ToStdString(wxConvUTF8);
        if (!json.is_object() || !json.contains(key)) {
            return nullptr;
        }
        nlohmann::json child = json[key];
        json = std::move(child);
    }
    return json.is_discarded() ? nlohmann::json(nullptr) : json;
}
} // namespace PythonTools
