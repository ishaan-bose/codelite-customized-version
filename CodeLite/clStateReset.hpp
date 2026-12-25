#pragma once

#include "codelite_exports.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

/// Start CodeLite again with a clean state, when something is broken. Nothing is deleted: everything that is flushed
/// goes to a backup folder, and Restore() brings it back.
///
/// It works with the files only, so it must run when no CodeLite uses this data folder: at the start, before any
/// setting is read. The source code and the project files of the user are never touched.
class WXDLLIMPEXP_CL clStateReset
{
public:
    enum class Level {
        kSession,    ///< window layout, open tabs, breakpoints and the last workspace. The settings stay
        kEverything, ///< also all settings, as after a fresh installation
    };

    struct Backup {
        std::filesystem::path folder;
        std::string kind; ///< session, everything, or restored: what was there before Restore()
        std::string time;
        bool used = false; ///< it was restored already
    };

    struct Result {
        std::filesystem::path backup;    ///< empty: there was nothing to do
        std::vector<std::string> errors; ///< what could not be moved
    };

    /// `data_folder` is the folder with the settings, for example ~/.codelite
    explicit clStateReset(const std::filesystem::path& data_folder);

    Result Reset(Level level);
    /// Bring the newest backup back that was not restored yet. What is there now goes to a new backup, so doing it
    /// twice goes back again. nullopt: there is no backup
    std::optional<Result> Restore();

    /// The newest one is first
    std::vector<Backup> GetBackups() const;
    std::filesystem::path GetBackupsFolder() const;

    /// Files and folders in the data folder that belong to the projects of the user, not to the state of CodeLite:
    /// Reset Everything keeps them too
    static const std::vector<std::string>& GetProjectData();

private:
    struct Item {
        std::filesystem::path from; ///< where it belongs
        std::string name;           ///< where it is in the backup
        bool copy = false;          ///< the file stays, and only parts of it are removed
    };

    std::vector<Item> FindSessionItems() const;
    std::vector<Item> FindAllItems() const;
    Result Store(const std::string& kind, const std::vector<Item>& items) const;
    std::vector<Item> ReadItems(const std::filesystem::path& backup) const;

    std::filesystem::path m_data;
};
