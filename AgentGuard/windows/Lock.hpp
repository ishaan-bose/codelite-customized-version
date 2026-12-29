#pragma once

// The lock on Windows: MXC (wxc-exec.exe) does the walls, this code prepares and checks them. See ../README.md

#ifdef _WIN32

#include "MxcPolicy.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace Lock
{
std::filesystem::path OwnFolder();
/// The folder of the user (%USERPROFILE%)
std::filesystem::path UserProfile();
/// MXC and the gate, in their place beside this program. Empty: missing
std::filesystem::path FindExecutor();
std::filesystem::path FindGate();

/// Can Windows make the lock that we need? Otherwise `why` says what to do
bool IsAvailable(bool needDenyPaths, std::string& why);

/// The variables that a program in a lock gets, before the ones of the start file
std::map<std::string, std::string> BaseEnvironment(const std::filesystem::path& home,
                                                   const std::filesystem::path& temp);

/// Run one program in a lock without internet and wait for it, for the safe points. `config` is a new private file
int RunAndWait(const MxcPolicy::Request& request,
               const std::filesystem::path& config,
               const std::string& input,
               std::string& output);

/// Runs inside a lock: the checks of the lock itself. See CheckFromInside() in guard.cpp
int InsideCheck(const std::string& paramsFile);

/// Runs inside a lock: the login of an agent, the try to continue and the normal start
int Steps(const std::string& stepsFile);
} // namespace Lock

#endif
