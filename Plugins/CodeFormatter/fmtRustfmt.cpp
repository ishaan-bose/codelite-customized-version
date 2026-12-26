#include "fmtRustfmt.hpp"

fmtRustfmt::fmtRustfmt()
{
    SetName(kName);
    wxArrayString languages; // SetFileTypes() does not know the languages yet when CodeLite starts
    languages.Add("Rust");
    SetLanguages(languages);
    SetDescription(_("Format Rust code"));
    SetShortDescription(_("Rust formatter"));
    // With a file name, rustfmt also changes the files of all its modules. The user asked for this file only
    SetInplaceFormatter(false);
    SetConfigFilepath("$(WorkspacePath)/.rustfmt.toml");

    // GenericFormatter finds the program and the edition when it formats: Rust can be installed later
    SetCommand({kName,
                "--edition",
                kEditionMacro,
                "--config-path",
                R"#("$(CurrentFilePath)")#",
                "<",
                R"#("$(CurrentFileFullPath)")#"});
    SetEnabled(true);
}
