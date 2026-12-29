#include "RustAnalyzer.hpp"

#include "JSON.h"
#include "LSP/LanguageServerConfig.h"
#include "Rust/clCargo.hpp"
#include "StringUtils.h"
#include "clWorkspaceManager.h"
#include "cl_config.h"
#include "cl_standard_paths.h"
#include "fileutils.h"
#include "ieditor.h"

#include <algorithm>
#include <wx/filename.h>

namespace
{
bool IsRustServer(const LanguageServerEntry& entry) { return entry.GetLanguages().Index("rust") != wxNOT_FOUND; }

wxString GetProgram(const LanguageServerEntry& entry)
{
    const wxArrayString command = StringUtils::BuildCommandArrayFromString(entry.GetCommand());
    return command.empty() ? wxString() : StringUtils::StripDoubleQuotes(command[0]);
}
} // namespace

namespace RustAnalyzer
{
const wxString NAME = "rust-analyzer";

bool Configure(bool enable)
{
    const wxString program = clCargo::FindTool("rust-analyzer");
    if (program.empty()) {
        return false;
    }
    wxString command = program;
    StringUtils::WrapWithQuotes(command);

    auto& config = LanguageServerConfig::Get();
    auto& servers = config.GetServers();
    const auto iter = servers.find(NAME);
    if (iter == servers.end()) {
        const wxString kAdded = "rust/server-added";
        if (!enable && clConfig::Get().Read(kAdded, false)) {
            return false; // the user deleted it
        }
        if (std::ranges::any_of(
                servers, [](const auto& p) { return IsRustServer(p.second) && p.second.IsEnabled(); })) {
            return false; // the user chose another one
        }
        LanguageServerEntry entry;
        entry.SetName(NAME);
        entry.SetCommand(command);
        entry.SetConnectionString("stdio");
        entry.SetLanguages(StringUtils::BuildArgv("rust"));
        entry.SetEnabled(true);
        entry.SetDisplayDiagnostics(true);
        if (servers.empty()) {
            config.SetEnabled(true);
        }
        config.AddServer(entry);
        clConfig::Get().Write(kAdded, true);
        config.Save();
        return true;
    }

    // The program with this name in ~/.cargo/bin is only a link of rustup. It fails without the real one, and it can
    // start a version that the project names
    auto& entry = iter->second;
    const wxString old_program = GetProgram(entry);
#ifdef __WXMSW__
    const bool is_link = old_program.CmpNoCase(clCargo::GetCargoHome() + "/bin/rust-analyzer.exe") == 0;
#else
    const bool is_link = old_program == clCargo::GetCargoHome() + "/bin/rust-analyzer";
#endif
    const bool is_missing = !wxFileName::FileExists(old_program);
    const bool is_new = (is_link || is_missing) && old_program != program;
    if (is_new) {
        entry.SetCommand(command);
    }
    const bool is_enabled = !entry.IsEnabled() && (enable || is_missing);
    if (is_enabled) {
        entry.SetEnabled(true);
    }
    if (is_new || is_enabled) {
        config.Save();
    }
    return is_new || is_enabled;
}

std::optional<Place> FindPlace(IEditor* editor)
{
    const auto* workspace = clWorkspaceManager::Get().GetWorkspace();
    if (workspace && !workspace->IsRemote() && clCargo::IsProject(workspace->GetDir())) {
        return Place{wxFileName(workspace->GetDir(), wxEmptyString).GetPath(), {}};
    }
    if (!editor || editor->IsRemoteFile() || editor->GetFileName().GetExt() != "rs") {
        return std::nullopt;
    }
    const wxString file = FileUtils::RealPath(editor->GetFileName().GetFullPath());
    for (const wxString& home : {clCargo::GetCargoHome(), clCargo::GetRustupHome()}) {
        if (clCargo::IsInFolder(file, FileUtils::RealPath(home))) {
            return std::nullopt;
        }
    }
    const wxString project = clCargo::FindProject(file);
    if (!project.empty()) {
        return Place{project, {}};
    }
    // The server also reads the projects in the folder where it starts, and nobody asked for them
    wxFileName folder(clStandardPaths::Get().GetUserDataDir(), wxEmptyString);
    folder.AppendDir("rust-files");
    folder.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    return Place{folder.GetPath(), file};
}

wxString GetInitOptions(const Place& place, const wxString& user_options)
{
    nlohmann::json options = nlohmann::json::object();
    // Its own output folder, so that it and a build do not wait for each other
    options["cargo"]["targetDir"] = true;
    if (!place.file.empty()) {
        options["detachedFiles"] = nlohmann::json::array({place.file.ToStdString(wxConvUTF8)});
        // There is no project to check
        options["checkOnSave"] = false;
    } else if (!clCargo::FindTool("cargo-clippy").empty()) {
        options["check"]["command"] = "clippy";
    }
    // The end of the line has space for the types, not for these
    options["inlayHints"]["closingBraceHints"]["enable"] = false;

    const auto user = nlohmann::json::parse(user_options.ToStdString(wxConvUTF8), nullptr, false);
    if (user.is_object()) {
        options.merge_patch(user);
    }
    return wxString::FromUTF8(options.dump());
}

void AddEnvironment(clEnvList_t& environment)
{
    // Opening a project must not download anything. The first build does it, after a question
    environment.push_back({"CARGO_NET_OFFLINE", "true"});
    environment.push_back({"RUSTUP_AUTO_INSTALL", "0"});
    environment.push_back({"CARGO_HOME", clCargo::GetCargoHome()});
    environment.push_back({"RUSTUP_HOME", clCargo::GetRustupHome()});
    if (const wxString toolchain = clCargo::GetForcedToolchain(); !toolchain.empty()) {
        environment.push_back({"RUSTUP_TOOLCHAIN", toolchain});
    }
    const wxString cargo = clCargo::FindProgram();
    if (!cargo.empty()) {
        environment.push_back({"CARGO", cargo});
    }
}
} // namespace RustAnalyzer
