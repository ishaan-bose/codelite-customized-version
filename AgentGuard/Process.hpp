#pragma once

#include <map>
#include <string>
#include <sys/types.h>
#include <utility>
#include <vector>

constexpr int kExitRefused = 125; // the lock was not started
constexpr int kExitStopped = 124; // the lock was ended from outside

/// Ends this program with a message for the user
[[noreturn]] void Refuse(const std::string& why);

/// The full path of a system tool. PATH is not used: a folder of the user could come first there
std::string FindTool(const std::string& name);

/// Starts `args`. The child is killed by Linux when this program ends, for whatever reason.
/// @param fds pairs of (our descriptor, descriptor in the child). Standard input, output and errors are inherited if
/// they are not in the list, all others are closed
pid_t Start(const std::vector<std::string>& args,
            const std::map<std::string, std::string>& env,
            const std::vector<std::pair<int, int>>& fds);

int OpenNull();
void WriteFile(const std::string& path, const std::string& text);

/// The options of bubblewrap for the folders of the system, read-only
void AddSystemFolders(std::vector<std::string>& options);

/// Starts `args`, gives it `input`, and returns its exit code. `output` gets what it prints
int RunTool(const std::vector<std::string>& args,
            const std::map<std::string, std::string>& env,
            const std::string& input,
            std::string& output);

/// The mode that new files of the user get (the umask of this program is stricter)
extern mode_t g_userUmask;
