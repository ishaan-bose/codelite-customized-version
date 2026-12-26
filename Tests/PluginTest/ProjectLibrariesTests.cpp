#include "clProjectLibraries.hpp"

#include <doctest.h>

TEST_CASE("The libraries in a Cargo.toml")
{
    const auto entries = clProjectLibraries::ParseCargoToml(R"([package]
name = "app"
version = "0.1.0"

[dependencies]
serde = { version = "1.0", features = ["derive"] } # a comment
rand = "0.9"          # "quoted" # twice
my_json = { package = "serde_json", version = '1' }
tokio = { features = [
    "full",
    "rt",
], version = "1.40" }
local = { path = "../local" }
log.workspace = true
regex.version = "1.11"

[dev-dependencies]
rand = "0.9"
criterion = "0.5"

[dependencies.clap]
version = "4.5"
features = ["derive"]

[target.'cfg(windows)'.dependencies]
winapi = "0.3"

[features]
default = ["std"]

[[bin]]
name = "other"
)");
    std::vector<std::string> texts;
    for (const auto& entry : entries) {
        texts.push_back(entry.name + " " + entry.version);
    }
    CHECK(texts == std::vector<std::string>{"serde 1.0",
                                            "rand 0.9",
                                            "serde_json 1",
                                            "tokio ",
                                            "local ",
                                            "log ",
                                            "regex 1.11",
                                            "criterion 0.5",
                                            "clap 4.5",
                                            "winapi 0.3"});
    CHECK(entries[0].line == 5);
    CHECK(entries[1].line == 6);
    CHECK(entries[8].line == 20);
}

TEST_CASE("A Cargo.toml that the user is still typing")
{
    CHECK(clProjectLibraries::ParseCargoToml("").empty());
    CHECK(clProjectLibraries::ParseCargoToml("[dependencies").empty());
    CHECK(clProjectLibraries::ParseCargoToml("[dependencies]\nserde").empty());
    CHECK(clProjectLibraries::ParseCargoToml("[dependencies]\nserde = \n").size() == 1);
    CHECK(clProjectLibraries::ParseCargoToml("[dependencies]\r\nserde = \"1\"\r\n").at(0).version == "1");
}
