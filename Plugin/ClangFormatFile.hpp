#pragma once

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

/// Finds and reads the `.clang-format` file of a source file. This file has no wxWidgets code
namespace ClangFormatFile
{
struct Indentation {
    int width = 2;
    bool use_tabs = false;
    bool operator==(const Indentation&) const = default;
};

/// The file that clang-format uses for `folder`: it is in the folder, or in a folder above it. Empty when there is none
inline std::filesystem::path Find(std::filesystem::path folder)
{
    while (!folder.empty()) {
        for (const char* name : {".clang-format", "_clang-format"}) {
            std::error_code ec;
            const std::filesystem::path path = folder / name;
            if (std::filesystem::is_regular_file(path, ec)) {
                return path;
            }
        }
        if (folder == folder.parent_path()) {
            break;
        }
        folder = folder.parent_path();
    }
    return {};
}

/// Read the indentation of C and C++ code from the content of the file.
/// nullopt: the file does not say it (it is disabled, for another language, or it uses the style of the parent folder)
inline std::optional<Indentation> GetIndentation(std::string_view content)
{
    // One file can have several parts, one for each language. A part without a language is for all of them
    std::optional<Indentation> general;
    bool is_first_value = true;
    std::string language;
    std::string style;
    std::string indent_width;
    std::string use_tab;

    auto get_result = [&]() -> std::optional<Indentation> {
        if (is_first_value || style == "inheritparentconfig") {
            return std::nullopt;
        }
        Indentation result;
        // The other styles use 2, like LLVM
        if (style == "webkit" || style == "microsoft") {
            result.width = 4;
        }
        if (const int width = std::atoi(indent_width.c_str()); width > 0) {
            result.width = width;
        }
        result.use_tabs = !use_tab.empty() && use_tab != "never" && use_tab != "false";
        return result;
    };

    auto lower_trimmed = [](std::string_view text) {
        std::string result;
        for (char c : text) {
            if (!std::isspace(static_cast<unsigned char>(c)) && c != '\'' && c != '"') {
                result += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
        }
        return result;
    };

    std::optional<Indentation> cpp;
    auto finish_part = [&]() {
        if (language == "cpp" || language == "c") {
            cpp = cpp ? cpp : get_result();
        } else if (language.empty()) {
            general = general ? general : get_result();
        }
        is_first_value = true;
        language = style = indent_width = use_tab = {};
    };

    while (!content.empty()) {
        const size_t eol = content.find('\n');
        std::string_view line = content.substr(0, eol);
        content = eol == std::string_view::npos ? std::string_view{} : content.substr(eol + 1);
        if (line.starts_with("---") || line.starts_with("...")) {
            finish_part();
            continue;
        }
        line = line.substr(0, line.find('#'));
        const size_t colon = line.find(':');
        // A line that starts with a space is a part of another option
        if (colon == std::string_view::npos || std::isspace(static_cast<unsigned char>(line.front()))) {
            continue;
        }
        const std::string name = lower_trimmed(line.substr(0, colon));
        const std::string value = lower_trimmed(line.substr(colon + 1));
        if (name == "disableformat" && value == "true") {
            return std::nullopt;
        }
        is_first_value = false;
        if (name == "language") {
            language = value;
        } else if (name == "basedonstyle") {
            style = value;
        } else if (name == "indentwidth") {
            indent_width = value;
        } else if (name == "usetab") {
            use_tab = value;
        }
    }
    finish_part();
    return cpp ? cpp : general;
}
} // namespace ClangFormatFile
