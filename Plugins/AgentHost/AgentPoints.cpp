#include "AgentPoints.hpp"

#include "AgentLocks.hpp"
#include "AgentProject.hpp"
#include "event_notifier.h"
#include "file_logger.h"
#include "json.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <set>
#ifdef __WXMSW__
#include "../../AgentGuard/windows/MxcPolicy.hpp"
#include "../../AgentGuard/windows/WinUtil.hpp"
#else
#include <sys/wait.h>
#endif

wxDEFINE_EVENT(wxEVT_AGENT_POINT_SAVED, clCommandEvent);

using json = nlohmann::json;

namespace
{
#ifdef __WXMSW__
AgentCommandResult RunAndWait(const std::vector<std::string>& args, const std::string& input)
{
    AgentCommandResult result;
    result.code = WinUtil::Run(WinUtil::Wide(MxcPolicy::CommandLine(args)), input, result.output);
    return result;
}
#else
std::string Quote(const std::string& arg)
{
    std::string text = "'";
    for (const char c : arg) {
        text += c == '\'' ? std::string("'\\''") : std::string(1, c);
    }
    return text + "'";
}

AgentCommandResult RunAndWait(const std::vector<std::string>& args, const std::string& input)
{
    std::string command;
    for (const std::string& arg : args) {
        command += Quote(arg) + " ";
    }
    command += "2>/dev/null";
    AgentCommandResult result;
    FILE* pipe = popen(command.c_str(), input.empty() ? "re" : "we");
    if (pipe == nullptr) {
        return result;
    }
    if (input.empty()) {
        char buffer[4096];
        size_t n = 0;
        while ((n = fread(buffer, 1, sizeof(buffer), pipe)) > 0) {
            result.output.append(buffer, n);
        }
    } else {
        fwrite(input.data(), 1, input.size(), pipe);
    }
    const int status = pclose(pipe);
    result.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return result;
}
#endif

std::vector<std::string> PointCommand(const char* action, const wxString& folder)
{
    const wxString store = AgentProject::MakeDataFolder("safepoints") + "/" + AgentProject::GetKey(folder);
    return {AgentLocks::GetGuard().ToStdString(wxConvUTF8),
            "safepoint",
            action,
            store.ToStdString(wxConvUTF8),
            folder.ToStdString(wxConvUTF8)};
}

json RunPoint(std::vector<std::string> command, const std::vector<std::string>& args)
{
    command.insert(command.end(), args.begin(), args.end());
    const auto result = RunAgentCommand(command);
    return result.code == 0 ? json::parse(result.output, nullptr, false) : json();
}

/// The id of a point is made of the ids for each folder, in the order of the folders: "<id>,<id>"
wxString GetPart(const wxString& id, size_t index)
{
    const wxArrayString parts = wxSplit(id, ',', 0);
    return index < parts.size() ? parts[index] : wxString();
}
} // namespace

AgentCommandResult RunAgentCommand(const std::vector<std::string>& args, const std::string& input)
{
    auto work = std::async(std::launch::async, [&] { return RunAndWait(args, input); });
    while (work.wait_for(std::chrono::milliseconds(500)) != std::future_status::ready) {
        AgentLocks::Get().GiveSignOfLife();
    }
    return work.get();
}

bool AgentPoints::IsSaving() const
{
    return m_work.valid() && m_work.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

void AgentPoints::Save(const wxArrayString& folders, const wxString& label)
{
    if (IsSaving()) {
        return; // the one that is made now also has the changes until now
    }
    std::vector<std::vector<std::string>> commands;
    for (const wxString& folder : folders) {
        commands.push_back(PointCommand("save", folder));
        commands.back().push_back(label.ToStdString(wxConvUTF8));
    }
    m_work = std::async(std::launch::async, [commands] {
        wxString id;
        for (const auto& command : commands) {
            const auto result = RunAndWait(command, {});
            const json answer = result.code == 0 ? json::parse(result.output, nullptr, false) : json();
            if (!answer.is_object() || !answer.contains("id")) {
                id.clear();
                break;
            }
            id << (id.empty() ? "" : ",") << answer["id"].get<std::string>();
        }
        clCommandEvent event{wxEVT_AGENT_POINT_SAVED};
        event.SetString(id);
        EventNotifier::Get()->AddPendingEvent(event);
    });
}

std::vector<AgentPoints::Point> AgentPoints::List(const wxArrayString& folders)
{
    // The points of the folders belong together when they were made one after the other with the same label. A folder
    // without changes has no new point then, so take the newest one that is not later
    struct Entry {
        std::string id;
        std::string label;
        long long time; // in milliseconds
    };
    std::vector<std::vector<Entry>> all;
    std::map<long long, std::string> times; // of the first folder that has it
    for (const wxString& folder : folders) {
        std::vector<Entry> entries;
        const json answer = RunPoint(PointCommand("list", folder), {});
        for (const json& entry : answer.is_array() ? answer : json::array()) {
            entries.push_back(
                {entry.value("id", std::string()), entry.value("label", std::string()), entry.value("time", 0LL)});
            times.insert({entries.back().time, entries.back().label});
        }
        all.push_back(entries);
    }
    std::vector<Point> points;
    std::set<wxString> known;
    for (auto iter = times.rbegin(); iter != times.rend(); ++iter) {
        Point point;
        for (const auto& entries : all) {
            const auto where =
                std::ranges::find_if(entries, [&](const Entry& entry) { return entry.time <= iter->first + 2000; });
            if (where == entries.end()) {
                point.id.clear();
                break;
            }
            point.id << (point.id.empty() ? "" : ",") << where->id;
        }
        if (!point.id.empty() && known.insert(point.id).second) {
            point.label = wxString::FromUTF8(iter->second);
            point.time = wxDateTime(static_cast<time_t>(iter->first / 1000));
            points.push_back(point);
        }
    }
    return points;
}

std::optional<std::vector<AgentPoints::FileChange>> AgentPoints::GetChanges(const wxArrayString& folders,
                                                                            const wxString& id)
{
    std::vector<FileChange> changes;
    for (size_t i = 0; i < folders.size(); ++i) {
        const json answer = RunPoint(PointCommand("changes", folders[i]), {GetPart(id, i).ToStdString()});
        if (!answer.is_array()) {
            return std::nullopt;
        }
        for (const json& entry : answer) {
            changes.push_back({folders[i],
                               wxString::FromUTF8(entry.value("file", std::string())),
                               wxString::FromUTF8(entry.value("state", std::string()))});
        }
    }
    return changes;
}

wxString AgentPoints::GetDiff(const wxArrayString& folders, const FileChange& change, const wxString& id)
{
    auto command = PointCommand("diff", change.folder);
    command.push_back(GetPart(id, folders.Index(change.folder)).ToStdString());
    command.push_back(change.file.ToStdString(wxConvUTF8));
    const auto result = RunAgentCommand(command);
    wxString text = wxString::FromUTF8(result.output);
    return text.empty() ? wxString(result.output.c_str(), wxConvISO8859_1) : text;
}

wxArrayString AgentPoints::Restore(const wxArrayString& folders, const wxString& id)
{
    wxArrayString failed;
    for (size_t i = 0; i < folders.size(); ++i) {
        const json answer = RunPoint(PointCommand("restore", folders[i]), {GetPart(id, i).ToStdString()});
        if (!answer.is_object()) {
            failed.Add(folders[i]);
        }
    }
    return failed;
}
