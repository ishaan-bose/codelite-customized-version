#pragma once

#include "clLibraryCatalog.hpp"
#include "codelite_exports.h"

#include <optional>
#include <string>
#include <vector>

/// Reads xmake.lua and adds a library to it. Only the needed lines are added: the rest of the file stays as the user
/// wrote it. It understands the usual way to write the file, and refuses the rest, so that nothing breaks
class WXDLLIMPEXP_CL clXmakeFile
{
public:
    enum class Linking {
        kDefault, ///< what the package does by itself
        kStatic,
        kShared,
    };

    struct Options {
        std::string version; ///< for example "2.6.x". Empty: the newest one
        Linking linking = Linking::kDefault;
        std::string own_copy; ///< the name of the project, when it gets a copy that other projects do not use
    };

    /// The lines that a library needs
    struct Lines {
        std::string requires_line;             ///< add_requires("fmt")
        std::vector<std::string> target_lines; ///< add_packages("fmt")
    };

    explicit clXmakeFile(const std::string& text);

    /// The names of the targets, in the order of the file
    std::vector<std::string> GetTargets() const;

    /// Does this target use the library already?
    bool HasLibrary(const std::string& target, const clCppLibrary& library) const;

    /// Is the package asked for with add_requires()?
    bool HasRequires(const clCppLibrary& library) const;

    /// What stands in add_requires(), for example "fmt", "sfml 2.6.x" or "vcpkg::muparser"
    std::vector<std::string> GetRequires() const;

    /// The new text, or nullopt when this file is written in a way that CodeLite cannot change safely
    std::optional<std::string>
    AddLibrary(const std::string& target, const clCppLibrary& library, const Options& options) const;

    static Lines GetLines(const clCppLibrary& library, const Options& options);

private:
    /// A call such as add_files("src/*.cpp")
    struct Call {
        std::string name;
        std::vector<std::string> strings; ///< all the texts in it
        size_t begin = 0;
        size_t end = 0; ///< behind the last bracket
        int depth = 0;  ///< inside of how many blocks (if, for, function)
    };

    struct Target {
        std::string name;
        std::vector<Call> calls; ///< the first one is target() itself
        bool simple = true;      ///< false: written as target("name", function () ... end), or in a block
    };

    void Parse();
    const Target* FindTarget(const std::string& name) const;
    std::string GetIndent(size_t pos) const;

    std::string m_text;
    std::vector<Call> m_calls;
    std::vector<Target> m_targets;
    bool m_valid = true;
};
