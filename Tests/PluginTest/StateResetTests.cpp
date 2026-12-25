#include "clStateReset.hpp"

#include <doctest.h>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace fs = std::filesystem;

namespace
{
/// A data folder of CodeLite and a project next to it
struct Folder {
    fs::path path = fs::temp_directory_path() / ("codelite reset " + std::to_string(getpid()));
    fs::path data = path / ".codelite";
    fs::path project = path / "my project";

    Folder()
    {
        fs::remove_all(path);
        Write(data / "config/default.layout", "layout");
        Write(data / "config/Default.session", "tabs");
        Write(data / "config/sessions.xml",
              "<Sessions><LastSession>" + (project / "app.workspace").string() + "</LastSession></Sessions>");
        Write(data / "config/codelite.conf",
              R"({"General":{"Theme":"Dark","sidebar/collapsed":true,"layout-size/default.layout/width":100},)"
              R"("workspaceTabOrder":{"tabs":[]}})");
        Write(data / "config/codelite.xml",
              "<LiteEditor><ArchiveObject Name=\"GeneralInfo\"/><Options Name=\"Fonts\"/></LiteEditor>");
        Write(data / "config/keybindings.conf", "keys");
        Write(data / "config/run-configurations.json", "run");
        Write(data / "agent/projects/1.json", "ai");
        Write(data / "local-history/1", "old text");
        Write(data / "lexers/lexers.json", "colours");
        Write(project / "main.cpp", "int main(){}");
        Write(project / "app.workspace", "workspace");
        Write(project / ".codelite/app.session", "breakpoints");
    }
    ~Folder() { fs::remove_all(path); }

    static void Write(const fs::path& file, const std::string& text)
    {
        fs::create_directories(file.parent_path());
        std::ofstream(file) << text;
    }
    static std::string Read(const fs::path& file)
    {
        std::ostringstream text;
        text << std::ifstream(file).rdbuf();
        return text.str();
    }
};
} // namespace

TEST_CASE("Reset session flushes the state and keeps the settings")
{
    Folder folder;
    clStateReset reset(folder.data);
    const auto result = reset.Reset(clStateReset::Level::kSession);
    CHECK(result.errors.empty());
    REQUIRE_FALSE(result.backup.empty());
    CHECK_FALSE(fs::exists(folder.data / "config/default.layout"));
    CHECK_FALSE(fs::exists(folder.data / "config/Default.session"));
    CHECK_FALSE(fs::exists(folder.data / "config/sessions.xml"));
    CHECK_FALSE(fs::exists(folder.project / ".codelite/app.session"));

    const std::string conf = Folder::Read(folder.data / "config/codelite.conf");
    CHECK(conf.find("Dark") != std::string::npos);
    CHECK(conf.find("sidebar") == std::string::npos);
    CHECK(conf.find("layout-size") == std::string::npos);
    CHECK(conf.find("workspaceTabOrder") == std::string::npos);
    const std::string xml = Folder::Read(folder.data / "config/codelite.xml");
    CHECK(xml.find("Fonts") != std::string::npos);
    CHECK(xml.find("GeneralInfo") == std::string::npos);
    CHECK(Folder::Read(folder.data / "config/keybindings.conf") == "keys");
    CHECK(Folder::Read(folder.project / "main.cpp") == "int main(){}");

    // CodeLite was used in between
    Folder::Write(folder.data / "config/default.layout", "new layout");
    REQUIRE(reset.Restore().has_value());
    CHECK(Folder::Read(folder.data / "config/default.layout") == "layout");
    CHECK(Folder::Read(folder.project / ".codelite/app.session") == "breakpoints");
    CHECK(Folder::Read(folder.data / "config/codelite.conf").find("sidebar") != std::string::npos);

    // Undo of the undo
    REQUIRE(reset.Restore().has_value());
    CHECK(Folder::Read(folder.data / "config/default.layout") == "new layout");
}

TEST_CASE("Reset everything keeps what belongs to the projects")
{
    Folder folder;
    clStateReset reset(folder.data);
    const auto result = reset.Reset(clStateReset::Level::kEverything);
    CHECK(result.errors.empty());
    CHECK_FALSE(fs::exists(folder.data / "config/keybindings.conf"));
    CHECK_FALSE(fs::exists(folder.data / "config/codelite.conf"));
    CHECK_FALSE(fs::exists(folder.data / "lexers"));
    CHECK(Folder::Read(folder.data / "config/run-configurations.json") == "run");
    CHECK(Folder::Read(folder.data / "agent/projects/1.json") == "ai");
    CHECK(Folder::Read(folder.data / "local-history/1") == "old text");
    CHECK(Folder::Read(folder.project / "main.cpp") == "int main(){}");
    CHECK(Folder::Read(folder.project / "app.workspace") == "workspace");

    Folder::Write(folder.data / "config/keybindings.conf", "new keys");
    Folder::Write(folder.data / "config/only-new.conf", "new");
    const auto restored = reset.Restore();
    REQUIRE(restored.has_value());
    CHECK(restored->errors.empty());
    CHECK(Folder::Read(folder.data / "config/keybindings.conf") == "keys");
    CHECK(Folder::Read(folder.data / "lexers/lexers.json") == "colours");
    CHECK_FALSE(fs::exists(folder.data / "config/only-new.conf"));
}

TEST_CASE("Nothing to reset, nothing to undo")
{
    Folder folder;
    clStateReset reset(folder.path / "empty");
    CHECK_FALSE(reset.Restore().has_value());
    CHECK(reset.Reset(clStateReset::Level::kSession).backup.empty());
}
