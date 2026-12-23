#pragma once

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <system_error>

/// Finds changes in the files that tell clangd how to compile the code: `compile_commands.json`, `compile_flags.txt`
/// and
/// `.clangd`. clangd looks for them in the folder of a source file, and in all the folders above it.
///
/// Call Check() from a timer. This file has no wxWidgets code
class ClangdConfigWatcher
{
    struct FileState {
        bool exists = false;
        std::uintmax_t size = 0;
        std::filesystem::file_time_type time{};
        size_t hash = 0; // of the content

        bool IsSameFile(const FileState& other) const
        {
            return exists == other.exists && size == other.size && time == other.time;
        }
        bool IsSameContent(const FileState& other) const
        {
            return exists == other.exists && size == other.size && hash == other.hash;
        }
    };

    struct WatchedFile {
        FileState used; // what clangd knows
        FileState last; // what the last check found
    };

    std::map<std::filesystem::path, WatchedFile> m_files;

    static FileState GetState(const std::filesystem::path& path)
    {
        FileState state;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) {
            return state;
        }
        state.exists = true;
        state.size = std::filesystem::file_size(path, ec);
        state.time = std::filesystem::last_write_time(path, ec);
        return state;
    }

    static void ReadContent(const std::filesystem::path& path, FileState& state)
    {
        std::ifstream file{path, std::ios::binary};
        const std::string content{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
        state.hash = std::hash<std::string>{}(content);
    }

public:
    /// @param source_folders the folders of the open source files
    /// @param database_folder the value of the clangd option `--compile-commands-dir`, if any
    /// @param user_config the configuration file of the user, if any
    /// @return true when a file was changed, added or deleted. A file that is still being written is reported by a
    /// later call, when it did not change between two calls. A folder that is checked for the first time is not a
    /// change
    bool Check(const std::set<std::filesystem::path>& source_folders,
               const std::filesystem::path& database_folder = {},
               const std::filesystem::path& user_config = {})
    {
        std::set<std::filesystem::path> paths;
        for (std::filesystem::path folder : source_folders) {
            while (!folder.empty() && paths.insert(folder / "compile_commands.json").second) {
                paths.insert(folder / "build" / "compile_commands.json");
                paths.insert(folder / "compile_flags.txt");
                paths.insert(folder / ".clangd");
                if (folder == folder.parent_path()) {
                    break;
                }
                folder = folder.parent_path();
            }
        }
        if (!database_folder.empty()) {
            paths.insert(database_folder / "compile_commands.json");
        }
        if (!user_config.empty()) {
            paths.insert(user_config);
        }
        std::erase_if(m_files, [&paths](const auto& entry) { return !paths.contains(entry.first); });

        bool changed = false;
        for (const std::filesystem::path& path : paths) {
            FileState state = GetState(path);
            auto [iter, is_new] = m_files.try_emplace(path);
            WatchedFile& file = iter->second;
            if (is_new) {
                if (state.exists) {
                    ReadContent(path, state);
                }
                file.used = file.last = state;
                continue;
            }

            const bool is_stable = state.IsSameFile(file.last);
            file.last = state;
            if (!is_stable || state.IsSameFile(file.used)) {
                continue;
            }
            if (state.exists) {
                ReadContent(path, state);
            }
            changed = changed || !state.IsSameContent(file.used);
            file.used = state;
        }
        return changed;
    }

    /// clangd was started again: it reads all the files
    void Reset() { m_files.clear(); }
};
