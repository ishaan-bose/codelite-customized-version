#pragma once

#include "codelite_exports.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

/// Keeps copies of files in a folder, so that an earlier version, or a deleted file, can be restored.
/// Each file has its own sub folder, with the path of the file in "path.txt" and one file for each version.
/// This class does not use wxWidgets, so it can be tested without a GUI. All the paths are in UTF-8.
class WXDLLIMPEXP_SDK clLocalHistoryStore
{
public:
    enum class Kind {
        /// The file as it was on the disk before a save
        kBeforeSave,
        /// The file after a save
        kSaved,
        /// What was typed and not saved when another program changed the file
        kUnsaved,
    };

    struct Limits {
        /// Bigger files are not copied
        uintmax_t max_file_size = 2 * 1024 * 1024;
        size_t max_versions_per_file = 100;
        int64_t max_age_ms = int64_t{30} * 24 * 60 * 60 * 1000;
        uintmax_t max_total_size = 200 * 1024 * 1024;
    };

    struct Version {
        std::filesystem::path file;
        int64_t time_ms = 0;
        Kind kind = Kind::kSaved;
        uintmax_t size = 0;
    };

    struct File {
        std::string path;
        /// The time of the last version
        int64_t time_ms = 0;
    };

    explicit clLocalHistoryStore(std::filesystem::path root);
    clLocalHistoryStore(std::filesystem::path root, const Limits& limits);

    /// Copy the file from the disk. Returns false if there is nothing to add: the file did not change since the last
    /// version, it is too big or we can't read it
    bool Add(const std::string& path, Kind kind, int64_t now_ms);

    /// The same, with a text that is not the one of the file on the disk
    bool AddText(const std::string& path, const std::string& text, Kind kind, int64_t now_ms);

    /// The versions of a file, the newest first
    std::vector<Version> GetVersions(const std::string& path) const;

    /// All the files that have a version, the last changed first
    std::vector<File> GetFiles() const;

    /// The file was renamed: move its versions to the new path
    void Rename(const std::string& from, const std::string& to);

    /// The folder was renamed or moved: move the versions of all the files in it
    void RenameFolder(const std::string& from, const std::string& to);

    /// Write a version to `path`. It creates the folder if needed, and never overwrites a file
    static bool RestoreFile(const Version& version, const std::string& path);

    /// Delete the versions that are too old, and the oldest versions if all of them together are too big
    void Prune(int64_t now_ms);

    static std::filesystem::path ToPath(std::string_view utf8);

private:
    std::filesystem::path GetFolder(const std::string& path) const;
    static std::vector<Version> ReadFolder(const std::filesystem::path& folder);
    static std::string ReadPath(const std::filesystem::path& folder);
    static bool PrepareFolder(const std::filesystem::path& folder, const std::string& path);

    std::filesystem::path m_root;
    Limits m_limits;
};
