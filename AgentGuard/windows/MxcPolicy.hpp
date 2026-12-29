#pragma once

// The request for MXC (Microsoft Execution Containers) that describes a lock on Windows. No Windows code here, so that
// it can be checked on any system against the schema of MXC.

#include "json.hpp"

#include <map>
#include <string>
#include <vector>

namespace MxcPolicy
{
struct Request {
    std::string id;
    std::vector<std::string> command; ///< the program and its arguments
    std::string cwd;
    std::vector<std::string> writable;
    std::vector<std::string> readonly;
    std::vector<std::string> hidden; ///< files and folders that can not be read at all
    std::map<std::string, std::string> env;
    int proxyPort = 0; ///< 0: no internet at all. Else only the gate on 127.0.0.1 can be reached
};

/// One argument as Windows programs split a command line (CommandLineToArgvW)
std::string QuoteArg(const std::string& arg);
std::string CommandLine(const std::vector<std::string>& args);

/// The configuration for wxc-exec.exe. This is the list that decides what the lock can see: read it with care
nlohmann::json Make(const Request& request);

/// Does this answer of `wxc-exec --probe` allow the lock that we need? `why` says what is missing
bool IsProbeGood(const nlohmann::json& probe, bool needDenyPaths, std::string& why);
} // namespace MxcPolicy
