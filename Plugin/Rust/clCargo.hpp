#pragma once

#include "codelite_exports.h"

#include <optional>
#include <vector>
#include <wx/arrstr.h>
#include <wx/string.h>

/// Cargo is the build system and package manager of Rust. A project is a folder with a file "Cargo.toml" at its top.
/// This file has no windows and starts no program, except in CreateProject(). See also clCargoProject.
namespace clCargo
{
constexpr const char* kProjectFile = "Cargo.toml";

enum class Kind { kProgram, kLibrary };

/// One thing that Cargo builds
struct Target {
    wxString name;
    wxString kind;          // bin, example, test, bench, lib, custom-build...
    wxString package;       // the name of its package
    wxString folder;        // the folder of its package
    wxString source;        // full path of its first file, for example src/main.rs
    wxArrayString features; // it is only built with these features

    bool IsProgram() const { return kind == "bin" || kind == "example"; }
    bool operator==(const Target& other) const = default;
};

/// What Cargo knows about a project
struct Info {
    std::vector<Target> targets;    // of all the packages of the project
    wxString workspace_root;        // the messages of the compiler have paths from here
    wxString target_dir;            // the output folder
    wxArrayString members;          // the folders of the packages
    wxArrayString default_packages; // the names of the packages that "cargo build" builds
    wxArrayString default_programs; // the names of the programs that "cargo run" would choose
};

// ---------------------------------------------------------------------------
// The tools
// ---------------------------------------------------------------------------

/// ~/.cargo and ~/.rustup, or the folders of CARGO_HOME and RUSTUP_HOME
WXDLLIMPEXP_SDK wxString GetCargoHome();
WXDLLIMPEXP_SDK wxString GetRustupHome();

/// The folder of the default toolchain of rustup, for example ~/.rustup/toolchains/stable-x86_64-unknown-linux-gnu.
/// Empty: there is none
WXDLLIMPEXP_SDK wxString GetToolchain();

/// Windows only: the name of the GNU toolchain that CodeLite uses when the usual one of the user is for Microsoft's
/// compiler, which gdb can not debug. Empty otherwise
WXDLLIMPEXP_SDK wxString GetForcedToolchain();
/// The name of the default toolchain in the text of ~/.rustup/settings.toml
WXDLLIMPEXP_SDK wxString ParseDefaultToolchain(const wxString& settings);

/// The full path of Cargo, or an empty text. In a project this is the Cargo of rustup: it uses the version of Rust that
/// the project asks for
WXDLLIMPEXP_SDK wxString FindProgram();

/// The full path of rustc, rustfmt, rust-analyzer, cargo-clippy..., or an empty text. These are the real programs. The
/// ones of rustup with the same names can fail, and they can start a program that a project names
WXDLLIMPEXP_SDK wxString FindTool(const wxString& name);

/// The tools that the editor uses and that are not on this computer yet
WXDLLIMPEXP_SDK wxArrayString GetMissingTools();

/// The commands for gdb that show the values of Rust as Rust code (String, Vec...). Empty: they were not found
WXDLLIMPEXP_SDK wxString GetGdbCommands();
/// The name of the main function of this program for gdb, for example "my_project::main"
WXDLLIMPEXP_SDK wxString GetMainFunction(const wxString& program);
/// The name that the compiler gives to a program or a library, for example "my_project" for "my-project"
WXDLLIMPEXP_SDK wxString GetCrateName(const wxString& name);

// ---------------------------------------------------------------------------
// Projects
// ---------------------------------------------------------------------------

/// Is there a Cargo.toml at the top of this folder?
/// Is `path` inside `folder`? On Windows, both kinds of slashes and any letter case count
WXDLLIMPEXP_SDK bool IsInFolder(const wxString& path, const wxString& folder);

WXDLLIMPEXP_SDK bool IsProject(const wxString& folder);

/// The nearest folder with a Cargo.toml: the folder of `path` or one above it, but never above `top`. Can be empty
WXDLLIMPEXP_SDK wxString FindProject(const wxString& path, const wxString& top = wxEmptyString);

/// Do the Rust tools find something to run, when they start in this folder? Then the user must trust it first
WXDLLIMPEXP_SDK bool HasProjectCode(const wxString& folder);

/// The edition in this Cargo.toml, for example "2024". Empty: it is not there
WXDLLIMPEXP_SDK wxString ParseEdition(const wxString& text);
/// The edition for a source file. A file without a project gets the newest one
WXDLLIMPEXP_SDK wxString GetEdition(const wxString& filename);

/// Why this can not be the name of a project. Empty: it can
WXDLLIMPEXP_SDK wxString CheckProjectName(const wxString& name);

/// Create the folder with Cargo.toml and a first source file. An existing folder must be empty. Returns the full path
/// of the source file. Empty: it failed, and `error` is a message for the user
WXDLLIMPEXP_SDK wxString CreateProject(const wxString& folder, const wxString& name, Kind kind, wxString& error);

/// Read the output of "cargo metadata"
WXDLLIMPEXP_SDK std::optional<Info> ParseInfo(const wxString& json);

/// The program to start: the one that `source` is a part of, or the first one. nullptr: there is no program
WXDLLIMPEXP_SDK const Target* FindTargetToRun(const Info& info, const wxString& source);

/// The target that has the tests of this file. nullptr: this file is not a part of the project
WXDLLIMPEXP_SDK const Target* FindTestTarget(const Info& info, const wxString& source);

/// Is this Rust file in a folder of the project?
WXDLLIMPEXP_SDK bool HasSource(const Info& info, const wxString& source);

/// The arguments for "cargo build" and "cargo test" that build only this target
WXDLLIMPEXP_SDK std::vector<wxString> GetArguments(const Target& target);

/// The program of a target, from the messages of "cargo build --message-format=json...". `is_test`: the one that runs
/// its tests. Empty: it was not built
WXDLLIMPEXP_SDK wxString ParseProgram(const wxString& messages, const Target& target, bool is_test);
/// The usual place of a program
WXDLLIMPEXP_SDK wxString GetUsualProgram(const Info& info, const Target& target, bool is_release);
} // namespace clCargo
