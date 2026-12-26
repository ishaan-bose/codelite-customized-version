#include "AgentLibraries.hpp"

#include <algorithm>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;

namespace
{
std::vector<fs::path> ListFolder(const fs::path& folder)
{
    std::vector<fs::path> entries;
    std::error_code ec;
    for (fs::directory_iterator iter{folder, ec}, end; !ec && iter != end; iter.increment(ec)) {
        entries.push_back(iter->path());
    }
    std::ranges::sort(entries);
    return entries;
}

void ReadInto(const fs::path& file, AgentLibraries::List& list)
{
    std::ifstream in{file};
    std::string name;
    std::string version;
    std::string status;
    const auto end_entry = [&]() {
        if (!name.empty() && !status.empty()) {
            list.erase(name);
            if (status.ends_with(" installed")) {
                list[name].insert(version);
            }
        }
        name.clear();
        version.clear();
        status.clear();
    };
    const auto read_value = [](const std::string& line, const std::string& key, std::string& value) {
        if (line.starts_with(key)) {
            value = line.substr(key.size());
        }
    };
    std::string line;
    bool is_feature = false;
    while (std::getline(in, line)) {
        if (line.empty()) {
            if (!is_feature) {
                end_entry();
            }
            name.clear();
            version.clear();
            status.clear();
            is_feature = false;
            continue;
        }
        is_feature = is_feature || line.starts_with("Feature: "); // vcpkg: a part of a package has an own entry
        read_value(line, "Package: ", name);
        read_value(line, "Version: ", version);
        read_value(line, "Status: ", status);
    }
    if (!is_feature) {
        end_entry();
    }
}
} // namespace

AgentLibraries::List AgentLibraries::ReadXmake(const fs::path& folder)
{
    // <first letter>/<name>/<version>/<hash>/manifest.txt. Without this file, the installation did not end
    List list;
    std::error_code ec;
    for (const auto& letter : ListFolder(folder)) {
        for (const auto& package : ListFolder(letter)) {
            for (const auto& version : ListFolder(package)) {
                if (std::ranges::any_of(ListFolder(version), [&ec](const fs::path& build) {
                        return fs::exists(build / "manifest.txt", ec);
                    })) {
                    list[package.filename().string()].insert(version.filename().string());
                }
            }
        }
    }
    return list;
}

AgentLibraries::List AgentLibraries::ReadStatusFile(const fs::path& file)
{
    List list;
    ReadInto(file, list);
    return list;
}

void AgentLibraries::ReadStatusFolder(const fs::path& folder, List& list)
{
    for (const auto& file : ListFolder(folder)) {
        ReadInto(file, list);
    }
}
