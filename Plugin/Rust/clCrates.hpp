#pragma once

#include "codelite_exports.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <wx/arrstr.h>
#include <wx/string.h>

/// The libraries ("crates") of Rust projects: what crates.io tells about them, and which ones a project uses. This file
/// has no windows and starts no programs, see also clCrateInstaller.
///
/// All projects share one copy of each library, in ~/.cargo. When the AI is on for a project, its builds run in a lock
/// (see clProcessLock), and there this folder can only be read. So the libraries are downloaded outside of the lock,
/// but never with the files of the project: an AI can have written them, and Cargo starts programs that are named in
/// them. CodeLite writes a small project of its own, which has only the names and versions of official libraries.
namespace clCrates
{
/// A version of a library on crates.io
struct Version {
    std::string number;
    std::string date; // 2026-12-19
    std::string license;
    std::string rust; // the oldest Rust that can build it, or empty when it is not known
    long long size = 0;
    bool is_yanked = false; // taken back by its author
    bool has_library = true;
    std::map<std::string, std::vector<std::string>> features;

    /// The features that are on when nobody chooses, and all the others
    WXDLLIMPEXP_SDK std::vector<std::string> GetDefaultFeatures() const;
    WXDLLIMPEXP_SDK std::vector<std::string> GetOtherFeatures(bool with_default) const;
};

struct Crate {
    std::string name;
    std::string description;
    std::string version; // the newest stable one
    long long downloads = 0;
    std::string documentation;
    std::string homepage;
    std::string repository;
    std::vector<Version> versions; // the newest first. Only in ParseCrate()
};

/// A library that a project asks for in its Cargo.toml
struct Dependency {
    std::string name;
    std::string requirement; // like "^1.0"
    std::vector<std::string> features;
    bool use_default_features = true;
    bool is_official = true; // from crates.io
};

/// One package of a project. Most projects have only one
struct Package {
    std::string name;
    std::string manifest; // the full path of its Cargo.toml
    std::vector<Dependency> dependencies;
};

struct Project {
    std::string root; // the folder with Cargo.lock
    std::vector<Package> packages;
};

/// An entry of Cargo.lock
struct Locked {
    std::string name;
    std::string version;
    std::string checksum;
    std::vector<std::string> dependencies; // "name" or "name version"
    bool is_official = false;
};

/// Is this a name that crates.io allows?
WXDLLIMPEXP_SDK bool IsValidName(const std::string& name);
/// -1, 0 or 1. Only the numbers count: "1.70" is "1.70.0"
WXDLLIMPEXP_SDK int CompareVersions(const std::string& a, const std::string& b);

// crates.io

/// The address of a search. An empty text gives the libraries that are used most
WXDLLIMPEXP_SDK std::string GetSearchAddress(const std::string& text);
WXDLLIMPEXP_SDK std::string GetCrateAddress(const std::string& name);
WXDLLIMPEXP_SDK std::optional<std::vector<Crate>> ParseSearch(const std::string& json);
WXDLLIMPEXP_SDK std::optional<Crate> ParseCrate(const std::string& json);
/// 1234567 is "1.2 million"
WXDLLIMPEXP_SDK wxString FormatCount(long long count);

// The project

/// Read the output of "cargo metadata --no-deps"
WXDLLIMPEXP_SDK std::optional<Project> ParseMetadata(const std::string& json);
WXDLLIMPEXP_SDK std::vector<Locked> ParseLock(const std::string& text);

/// The files of a project that downloads these libraries, in the versions of `locked`
WXDLLIMPEXP_SDK std::string MakeDownloadManifest(const std::vector<Dependency>& dependencies);
WXDLLIMPEXP_SDK std::string MakeDownloadLock(const std::vector<Locked>& locked);
/// Write it, and return its folder. Empty: it failed. `name`: each user of it has an own one
WXDLLIMPEXP_SDK wxString WriteDownloadProject(const wxString& name,
                                              const std::vector<Dependency>& dependencies,
                                              const std::vector<Locked>& locked);

/// The libraries in the shared folder, with their versions
using List = std::map<std::string, std::set<std::string>>;
WXDLLIMPEXP_SDK List GetInstalled(const wxString& cargo_home);
/// The libraries of the project that are not there: the ones that it names itself, or if these are there, the others.
/// It can contain some that only other systems need, so ask Cargo first, see clCrateInstaller::Check()
WXDLLIMPEXP_SDK wxArrayString GetMissing(const Project& project,
                                         const std::vector<Locked>& locked,
                                         const List& installed);

/// Is this true on this computer? `target` is like "cfg(all(unix, not(target_os = \"macos\")))", or the name of a
/// system. `settings`: the output of "rustc --print cfg", and that name
WXDLLIMPEXP_SDK bool IsForSystem(const std::string& target, const std::set<std::string>& settings);
/// What "cargo fetch" downloads for the project of WriteDownloadProject(). Libraries that only other systems need are
/// not in it: Cargo.lock names them too, and only the list of crates.io, which Cargo keeps in `cargo_home`, tells the
/// difference
WXDLLIMPEXP_SDK std::vector<Locked> GetToDownload(const std::vector<Locked>& locked,
                                                  const List& installed,
                                                  const wxString& cargo_home,
                                                  const std::set<std::string>& settings);

/// The packages of the system that these libraries need to be built. `json`:
/// Runtime/rust-libraries/system-packages.json, `system`: "apt", "rpm" or "pacman"
WXDLLIMPEXP_SDK std::vector<std::string>
GetSystemPackages(const std::vector<Locked>& locked, const std::string& json, const std::string& system);
} // namespace clCrates
