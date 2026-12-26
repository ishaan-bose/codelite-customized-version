// The actions of codelite-tools for Rust projects and their libraries. Nothing here downloads a library: the user does
// it in the "Add Library" window

#include "AgentTools.hpp"
#include "Rust/clCargo.hpp"
#include "Rust/clCargoProject.hpp"
#include "Rust/clCrates.hpp"
#include "fileutils.h"

#include <wx/filename.h>

namespace
{
/// The libraries that the project asks for or gets through another one, from its Cargo.lock
std::vector<clCrates::Locked> ReadLock()
{
    const auto& info = clCargoProject::Get().GetInfo();
    wxString text;
    if (info) {
        const wxFileName file{info->workspace_root, "Cargo.lock"};
        if (file.FileExists()) {
            FileUtils::ReadFileContent(file, text);
        }
    }
    return clCrates::ParseLock(text.ToStdString(wxConvUTF8));
}
} // namespace

wxString AgentTools::GetCargoStatus()
{
    wxString text =
        "This is a Rust project (Cargo.toml). CodeLite builds, cleans, tests and runs it by itself, so do "
        "not set a command. New files are found through their \"mod\" lines. More: codelite-tools help rust\n";
    const auto& info = clCargoProject::Get().GetInfo();
    if (!info) {
        text << "cargo targets: not known yet, they are read when the project is built\n";
        return text;
    }
    for (const auto& target : info->targets) {
        text << "cargo target " << target.name << ": " << target.kind << ", package " << target.package << ", "
             << target.source << "\n";
    }
    return text;
}

AgentTools::Reply AgentTools::GetCrates(const Request& request)
{
    const wxString action = request.args.size() > 1 ? request.args[1] : wxString();
    if (action == "installed" && request.args.size() == 2) {
        const auto locked = ReadLock();
        wxString text;
        for (const auto& [name, versions] : clCrates::GetInstalled(clCargo::GetCargoHome())) {
            text << wxString::FromUTF8(name);
            for (const auto& version : versions) {
                const bool is_used = std::ranges::any_of(locked, [&name, &version](const clCrates::Locked& entry) {
                    return entry.name == name && entry.version == version;
                });
                text << " " << wxString::FromUTF8(version) << (is_used ? " (in this project)" : "");
            }
            text << "\n";
        }
        return {true, text.empty() ? wxString("No Rust libraries are downloaded yet.") : text};
    }
    if (action == "find") {
        return Refuse(
            "For Rust, CodeLite has no list of its own: the libraries are the ones of crates.io, and you know "
            "the usual ones. Suggest one with its exact name: codelite-tools add-library \"<name>\" "
            "\"<reason>\". The user sees its description, version and downloads before anything happens.");
    }
    return Refuse("Use: codelite-tools libraries installed");
}
