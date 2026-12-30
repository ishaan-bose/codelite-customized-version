#include "clStateReset.hpp"

#include "assistant/common/json.hpp"

#include <algorithm>
#include <ctime>
#include <fstream>
#include <sstream>
#include <wx/sstream.h>
#include <wx/xml/xml.h>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace
{
constexpr const char* kManifest = "reset.json";

std::optional<std::string> ReadFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

/// Write a new file first, so a full disk never leaves half a file
bool WriteFile(const fs::path& path, const std::string& text)
{
    fs::path temp = path;
    temp += ".new";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << text;
        if (!out.flush()) {
            return false;
        }
    }
    std::error_code ec;
    fs::rename(temp, path, ec);
    return !ec;
}

bool Move(const fs::path& from, const fs::path& to)
{
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::rename(from, to, ec);
    if (!ec) {
        return true;
    }
    // Another disk. Remove the old one only when the copy is complete
    ec.clear();
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove_all(to, ignored);
        return false;
    }
    fs::remove_all(from, ec);
    return !ec;
}

bool Copy(const fs::path& from, const fs::path& to)
{
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    return !ec;
}

bool Exists(const fs::path& path)
{
    std::error_code ec;
    return fs::exists(fs::symlink_status(path, ec));
}

/// codelite.conf has the settings and the state in one file. Remove the state: the sizes and the order of the panes
/// and tabs
void RemoveStateFromConfig(const fs::path& path)
{
    static const std::vector<std::string> kPrefixes = {"layout/",
                                                       "layout-size/",
                                                       "sidebar/",
                                                       "secondary_side_bar.",
                                                       "VisibleWorkspaceTabs",
                                                       "panel/main_tabs",
                                                       "splitter/",
                                                       "DebuggerToolBar/"};
    const auto text = ReadFile(path);
    json root = text ? json::parse(*text, nullptr, false) : json();
    if (!root.is_object()) {
        return;
    }
    root.erase("workspaceTabOrder");
    root.erase("outputTabOrder");
    if (auto general = root.find("General"); general != root.end() && general->is_object()) {
        for (auto it = general->begin(); it != general->end();) {
            const bool is_state = std::any_of(kPrefixes.begin(), kPrefixes.end(), [&it](const std::string& prefix) {
                return it.key().rfind(prefix, 0) == 0;
            });
            it = is_state ? general->erase(it) : std::next(it);
        }
    }
    WriteFile(path, root.dump(1, '\t', false, json::error_handler_t::replace));
}

/// The same for codelite.xml: the place of the window, the active layout and the detached panes
void RemoveStateFromXml(const fs::path& path)
{
    wxXmlDocument doc;
    if (!doc.Load(wxString::FromUTF8(path.string())) || doc.GetRoot() == nullptr) {
        return;
    }
    wxXmlNode* child = doc.GetRoot()->GetChildren();
    while (child) {
        wxXmlNode* next = child->GetNext();
        const wxString name = child->GetAttribute("Name");
        if (name == "GeneralInfo" || name == "DetachedPanesList" || name == "ActivePerspective") {
            doc.GetRoot()->RemoveChild(child);
            delete child;
        }
        child = next;
    }
    wxString content;
    wxStringOutputStream out(&content);
    if (doc.Save(out)) {
        WriteFile(path, content.ToStdString(wxConvUTF8));
    }
}

/// The workspace that CodeLite opens at the next start
fs::path GetLastWorkspace(const fs::path& sessions)
{
    wxXmlDocument doc;
    if (!Exists(sessions) || !doc.Load(wxString::FromUTF8(sessions.string())) || doc.GetRoot() == nullptr) {
        return {};
    }
    for (wxXmlNode* child = doc.GetRoot()->GetChildren(); child; child = child->GetNext()) {
        if (child->GetName() == "LastSession") {
            return fs::path(child->GetNodeContent().ToStdString(wxConvUTF8));
        }
    }
    return {};
}

std::string Now(const char* format)
{
    const std::time_t now = std::time(nullptr);
    char text[64];
    std::strftime(text, sizeof(text), format, std::localtime(&now));
    return text;
}
} // namespace

clStateReset::clStateReset(const fs::path& data_folder)
    : m_data(data_folder)
{
}

fs::path clStateReset::GetBackupsFolder() const { return m_data / "reset-backups"; }

const std::vector<std::string>& clStateReset::GetProjectData()
{
    static const std::vector<std::string> names = {
        "agent",                          // AI agents: what each project allows, their logins and the safe points
        "local-history",                  // the older versions of the files
        "Remoty",                         // the workspaces on other computers
        "subversion",                     // the Subversion accounts, and what it knows about each project
        "templates",                      // the project templates that the user made
        "unsaved",                        // the text that was not saved when CodeLite was killed
        "cpp-libraries.json",             // the libraries that the user added to the Add Library window
        "config/run-configurations.json", // how to run single files
        "config/sftp-settings.conf",      // the accounts for projects on other computers
    };
    return names;
}

std::vector<clStateReset::Item> clStateReset::FindSessionItems() const
{
    std::vector<Item> items;
    const auto add = [&](const fs::path& path, bool copy = false) {
        if (Exists(path)) {
            items.push_back({path, path.lexically_relative(m_data).string(), copy});
        }
    };
    const fs::path config = m_data / "config";
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(config, ec)) {
        if (entry.path().extension() == ".layout") {
            add(entry.path());
        }
    }
    add(config / "sessions.xml");
    add(config / "Default.session");
    add(config / "output-pane-layout.xml");
    add(config / "xdebug-perspective");
    add(m_data / "cmake.db"); // a cache of the CMake help
    add(config / "codelite.conf", true);
    add(config / "codelite.xml", true);

    // The open tabs and the breakpoints of a workspace are next to it, in a folder of CodeLite
    if (const fs::path workspace = GetLastWorkspace(config / "sessions.xml"); workspace.is_absolute()) {
        fs::path session = workspace.parent_path() / ".codelite" / workspace.filename();
        session.replace_extension(".session");
        if (Exists(session)) {
            items.push_back({session, "workspace/" + session.filename().string()});
        }
    }
    return items;
}

std::vector<clStateReset::Item> clStateReset::FindAllItems() const
{
    std::vector<Item> items;
    const auto& keep = GetProjectData();
    const std::string backups = GetBackupsFolder().filename().string();
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(m_data, ec)) {
        const std::string name = entry.path().filename().string();
        if (name == backups || std::find(keep.begin(), keep.end(), name) != keep.end()) {
            continue;
        }
        if (name != "config") {
            items.push_back({entry.path(), name});
            continue;
        }
        std::error_code ignored;
        for (const auto& file : fs::directory_iterator(entry.path(), ignored)) {
            const std::string path = name + "/" + file.path().filename().string();
            if (std::find(keep.begin(), keep.end(), path) == keep.end()) {
                items.push_back({file.path(), path});
            }
        }
    }
    // The session of the last workspace too
    for (auto& item : FindSessionItems()) {
        if (item.name.rfind("workspace/", 0) == 0) {
            items.push_back(std::move(item));
        }
    }
    return items;
}

clStateReset::Result clStateReset::Store(const std::string& kind, const std::vector<Item>& items) const
{
    Result result;
    if (items.empty()) {
        return result;
    }
    std::error_code ec;
    fs::create_directories(GetBackupsFolder(), ec);
    // It has settings, and settings can have names of servers and accounts
    fs::permissions(GetBackupsFolder(), fs::perms::owner_all, ec);
    const std::string name = Now("%Y-%m-%d_%H-%M-%S") + "_" + kind;
    fs::path folder = GetBackupsFolder() / name;
    for (int i = 2; !fs::create_directory(folder, ec); ++i) {
        if (ec || i > 100) {
            result.errors.push_back(folder.string());
            return result;
        }
        folder = GetBackupsFolder() / (name + "_" + std::to_string(i));
    }

    // First the list: if CodeLite ends in the middle, Restore() still knows where everything belongs
    json manifest{{"kind", kind}, {"time", Now("%Y-%m-%d %H:%M:%S")}, {"items", json::array()}};
    for (const Item& item : items) {
        manifest["items"].push_back({{"from", item.from.string()}, {"name", item.name}, {"copy", item.copy}});
    }
    if (!WriteFile(folder / kManifest, manifest.dump(2, ' ', false, json::error_handler_t::replace))) {
        result.errors.push_back((folder / kManifest).string());
        return result;
    }
    result.backup = folder;
    for (const Item& item : items) {
        const bool ok =
            item.copy ? Copy(item.from, folder / "files" / item.name) : Move(item.from, folder / "files" / item.name);
        if (!ok) {
            result.errors.push_back(item.from.string());
        }
    }
    return result;
}

clStateReset::Result clStateReset::Reset(Level level)
{
    const bool is_session = level == Level::kSession;
    Result result = Store(is_session ? "session" : "everything", is_session ? FindSessionItems() : FindAllItems());
    if (is_session && !result.backup.empty()) {
        // Only with a copy in the backup
        if (Exists(result.backup / "files/config/codelite.conf")) {
            RemoveStateFromConfig(m_data / "config/codelite.conf");
        }
        if (Exists(result.backup / "files/config/codelite.xml")) {
            RemoveStateFromXml(m_data / "config/codelite.xml");
        }
    }
    return result;
}

std::vector<clStateReset::Item> clStateReset::ReadItems(const fs::path& backup) const
{
    std::vector<Item> items;
    const auto text = ReadFile(backup / kManifest);
    const json manifest = text ? json::parse(*text, nullptr, false) : json();
    if (!manifest.is_object() || !manifest.contains("items")) {
        return items;
    }
    try {
        for (const json& item : manifest["items"]) {
            items.push_back({fs::path(item.at("from").get<std::string>()), item.at("name").get<std::string>()});
        }
    } catch (const json::exception&) {
        items.clear();
    }
    return items;
}

std::vector<clStateReset::Backup> clStateReset::GetBackups() const
{
    std::vector<Backup> backups;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(GetBackupsFolder(), ec)) {
        const auto text = ReadFile(entry.path() / kManifest);
        const json manifest = text ? json::parse(*text, nullptr, false) : json();
        if (manifest.is_object()) {
            backups.push_back({entry.path(),
                               manifest.value("kind", std::string()),
                               manifest.value("time", std::string()),
                               manifest.value("used", false)});
        }
    }
    std::sort(backups.begin(), backups.end(), [](const Backup& a, const Backup& b) {
        // Two in the same second: "..._restored" can sort before "..._session", so look at the time of the file too
        if (a.time != b.time) {
            return a.time > b.time;
        }
        std::error_code ignored;
        return fs::last_write_time(a.folder / kManifest, ignored) > fs::last_write_time(b.folder / kManifest, ignored);
    });
    return backups;
}

std::optional<clStateReset::Result> clStateReset::Restore()
{
    const auto backups = GetBackups();
    const auto where = std::find_if(backups.begin(), backups.end(), [](const Backup& backup) { return !backup.used; });
    if (where == backups.end()) {
        return std::nullopt;
    }
    const fs::path files = where->folder / "files";
    std::vector<Item> back;
    for (const Item& item : ReadItems(where->folder)) {
        if (Exists(files / item.name)) {
            back.push_back(item);
        }
    }

    // What is there now. After Reset Everything that is a complete new set of settings
    std::vector<Item> now = where->kind == "everything" ? FindAllItems() : std::vector<Item>();
    for (const Item& item : back) {
        const bool is_known =
            std::any_of(now.begin(), now.end(), [&item](const Item& other) { return other.name == item.name; });
        if (!is_known && Exists(item.from)) {
            now.push_back({item.from, item.name});
        }
    }
    // Mark it first: the new backup is the next one to restore
    const auto text = ReadFile(where->folder / kManifest);
    json manifest = json::parse(*text, nullptr, false);
    manifest["used"] = true;
    WriteFile(where->folder / kManifest, manifest.dump(2, ' ', false, json::error_handler_t::replace));

    Result result = Store(where->kind == "everything" ? "everything" : "restored", now);
    for (const Item& item : back) {
        if (Exists(item.from) || !Move(files / item.name, item.from)) {
            result.errors.push_back(item.from.string());
        }
    }
    result.backup = where->folder;
    return result;
}
