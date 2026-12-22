#pragma once

#include "codelite_exports.h"

#include <optional>
#include <string>
#include <string_view>

/// Matching and ranking of the code completion entries. All the strings are UTF-8, and only ASCII letters are compared
/// without their case
namespace CompletionMatcher
{
/// The score of an entry: a higher score is a better match
enum Score {
    kScattered = 100, // the letters are in the entry, in this order. The first one starts a word
    kSubstring = 200, // the typed text is inside a word
    kInitials = 300,  // every letter starts a word, or follows the letter before it: `pb` -> `push_back`
    kWordStart = 400, // the typed text is the start of a word that is not the first one: `map` -> `unordered_map`
    kPrefix = 500,
    kExact = 600,
};

/// Does `text` match what the user typed? Return the score, or nothing when it does not match. An empty `filter`
/// matches everything
WXDLLIMPEXP_CL std::optional<int> Match(std::string_view filter, std::string_view text);

/// The place of an entry between the entries with the same score (lower is first).
/// @param server_index the place that the language server gave it
/// @param usage_count how many times the user picked it before
/// @param is_nearby the name is used in the lines around the caret
WXDLLIMPEXP_CL int GetRank(int server_index, int usage_count, bool is_nearby);
} // namespace CompletionMatcher
