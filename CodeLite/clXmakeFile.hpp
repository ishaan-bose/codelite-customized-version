#pragma once

#include "clLibraryCatalog.hpp"
#include "codelite_exports.h"

#include <map>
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
        std::vector<std::string> root_lines;   ///< above add_requires(), for a package or rule that Xmake does not know
        std::string requires_line;             ///< add_requires("fmt"). Empty when no package is needed
        std::vector<std::string> target_lines; ///< add_packages("fmt")
    };

    explicit clXmakeFile(const std::string& text);

    /// The names of the targets, in the order of the file
    std::vector<std::string> GetTargets() const;

    /// Does this target use the library already? For a library with switches: are they on?
    bool HasLibrary(const std::string& target, const clCppLibrary& library) const;

    /// Is the package asked for with add_requires(), with the switches of the library?
    bool HasRequires(const clCppLibrary& library) const;

    /// What stands in add_requires(), for example "fmt", "sfml 2.6.x" or "vcpkg::muparser"
    std::vector<std::string> GetRequires() const;

    /// The new text, or nullopt when this file is written in a way that CodeLite cannot change safely
    std::optional<std::string>
    AddLibrary(const std::string& target, const clCppLibrary& library, const Options& options) const;

    static Lines GetLines(const clCppLibrary& library, const Options& options);

    /// The same for this file: when it has the package already, the switches there stay on. For example
    /// add_requires("boost", {configs = {asio = true, thread = true}}). nullopt: the call has more than CodeLite
    /// writes. The line can be used outside of the lock of the AI: from the file come only a version, a label and
    /// switches
    std::optional<Lines> GetNewLines(const clCppLibrary& library, const Options& options) const;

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

    /// What add_requires() says about one package
    struct Requires {
        std::string label;                          ///< "~MyGame", or empty
        std::string version;                        ///< or empty
        std::map<std::string, std::string> options; ///< the text of alias, system and so on
        clCppLibrary::Configs configs;
    };

    void Parse();
    const Call* FindRequires(const clCppLibrary& library) const;
    std::optional<Requires> ReadRequires(const Call& call) const;
    bool HasPackage(const Target& target, const clCppLibrary& library) const;
    static bool HasCall(const std::vector<Call>& calls, const Call& wanted, bool first_text_only);
    static std::string WriteRequires(const clCppLibrary& library, const Requires& requires_);
    const Target* FindTarget(const std::string& name) const;
    std::string GetIndent(size_t pos) const;

    std::string m_text;
    std::vector<Call> m_calls;
    std::vector<Target> m_targets;
    bool m_valid = true;
};
