#include "LSPRustAnalyzerDetector.hpp"

#include "Rust/clCargo.hpp"
#include "StringUtils.h"

LSPRustAnalyzerDetector::LSPRustAnalyzerDetector()
    : LSPDetector("rust-analyzer")
{
}

bool LSPRustAnalyzerDetector::DoLocate()
{
    const auto analyzer_path = clCargo::FindTool("rust-analyzer");
    if (analyzer_path.empty()) {
        return false;
    }

    wxString command;
    command << analyzer_path;
    StringUtils::WrapWithQuotes(command);
    SetCommand(command);

    // Add support for the languages
    GetLanguages().Add("rust");
    SetConnectionString("stdio");
    return true;
}
