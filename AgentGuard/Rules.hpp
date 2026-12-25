#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

/// The rules about folders and files that an AI agent may see. No windows and no CodeLite code here, so that the tests
/// can attack them alone.
namespace AgentRules
{
namespace fs = std::filesystem;

/// How a folder is shared with the lock
enum class Share {
    kWritable, ///< a permitted folder: the agent works here
    kReadOnly, ///< a library or a tool outside the project
};

/// Is `path` equal to `folder`, or inside it? Both must be canonical. This compares the text only
bool IsInside(const fs::path& path, const fs::path& folder);

/// May `path` be shared with a lock? Links are resolved first. Returns the real folder, or nullopt, and then `why` is
/// one sentence for the user.
std::optional<fs::path> CheckFolder(const std::string& path, const fs::path& home, Share share, std::string& why);

/// The files with saved logins that exist inside `folder` (for example Cargo's login). They are hidden in the lock.
std::vector<fs::path> FindSecretFiles(const fs::path& folder, const fs::path& home);

/// All `.git` folders and files inside `folder`. They are read-only in the lock: they hold commands that git runs.
/// The search stops after `maxEntries` entries, and `complete` is false then.
std::vector<fs::path> FindGitFolders(const fs::path& folder, size_t maxEntries, bool& complete);

/// The real path of `path` when it exists and is inside one of `folders`, nullopt otherwise. A relative path starts at
/// the first folder. A link that leads out of the folders gives nullopt.
std::optional<fs::path> ResolveInside(const std::string& path, const std::vector<fs::path>& folders);

/// Is `host` a plain host name (letters, digits, dots and dashes, with a dot)? Numbers (IP addresses) are refused
bool IsHostName(const std::string& host);

/// Replace every character that could mislead a reader (control characters, invisible or text-direction characters)
/// by a visible code, for example "\x1b" or "<U+202E>". New lines are kept if `keepNewLines` is true
std::string MakeVisible(const std::string& text, bool keepNewLines);
} // namespace AgentRules
