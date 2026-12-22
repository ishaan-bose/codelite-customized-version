#pragma once

#include "codelite_exports.h"

#include <string>
#include <string_view>
#include <vector>

/// A range of bytes (the positions of wxStyledTextCtrl are bytes)
struct SnippetRange {
    int start = 0;
    int end = 0;
    bool operator==(const SnippetRange&) const = default;
};

/// A place to fill in: `$1`, `${1:text}` or `${1|one,two|}`. Fields with the same number have the same text
struct SnippetField {
    int number = 0;
    SnippetRange range;
    /// The index of the field that has this one in its default text, or -1
    int parent = -1;
    bool operator==(const SnippetField&) const = default;
};

/// A snippet in the syntax of the Language Server Protocol, which is also the syntax of the VS Code snippets
struct WXDLLIMPEXP_CL Snippet {
    /// The text to insert, with the default text of the fields
    std::string text;
    /// In the order of the text. There is always a field number 0: the last place of the caret
    std::vector<SnippetField> fields;

    /// Is field `inner` in the default text of field `outer`?
    static bool IsInside(const std::vector<SnippetField>& fields, size_t inner, size_t outer);

    /// Is there a field to fill in (other than the last place of the caret)?
    bool HasFields() const;

    /// Never fails: what is not valid is kept as text. Variables (e.g. `$TM_FILENAME`) are replaced with their default
    /// text
    static Snippet Parse(std::string_view input);

    /// Make a snippet ready for a document: use its line endings and its indentation.
    /// @param line_indent the white space at the start of the line where the snippet is inserted
    /// @param indent_unit one level of indentation. It replaces the tabs at the start of the lines
    static std::string
    Indent(std::string_view input, std::string_view eol, std::string_view line_indent, std::string_view indent_unit);
};
