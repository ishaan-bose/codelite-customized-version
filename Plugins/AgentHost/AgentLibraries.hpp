#pragma once

#include <filesystem>
#include <map>
#include <set>
#include <string>

/// Which C and C++ libraries are installed. Only names and versions, never the folders: an AI agent gets this list.
/// Nothing here has windows or changes a file
namespace AgentLibraries
{
/// Name -> versions
using List = std::map<std::string, std::set<std::string>>;

/// The packages of Xmake. `folder` is ~/.xmake/packages
List ReadXmake(const std::filesystem::path& folder);

/// The installed packages in a file in the format of dpkg: /var/lib/dpkg/status, or installed/vcpkg/status of vcpkg
List ReadStatusFile(const std::filesystem::path& file);
/// The same for a folder with such files, for example installed/vcpkg/updates. Newer entries replace the ones in `list`
void ReadStatusFolder(const std::filesystem::path& folder, List& list);
} // namespace AgentLibraries
