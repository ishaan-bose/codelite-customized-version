#include "CommandMatcher.hpp"

#include <algorithm>
#include <vector>
#include <wx/crt.h>

namespace
{
// The best score of one typed word. All the scores of the words are added
constexpr int kNameWord = 100;
constexpr int kNameWordStart = 90;
constexpr int kNameInside = 60;
constexpr int kNameInitials = 70;
constexpr int kAlias = 55;
constexpr int kPathWordStart = 50;
constexpr int kPathInside = 30;
constexpr int kNameTypo = 25;
constexpr int kPathTypo = 10;

// Added once, for the whole text
constexpr int kNameIsQuery = 400;
constexpr int kNameStartsWithQuery = 200;
constexpr int kNameContainsQuery = 50;

std::vector<wxString> SplitWords(const wxString& text)
{
    std::vector<wxString> words;
    wxString word;
    for (const wxUniChar ch : text) {
        if (wxIsalnum(ch) || ch == '+' || ch == '#') {
            word << ch;
        } else if (!word.empty()) {
            words.push_back(word);
            word.clear();
        }
    }
    if (!word.empty()) {
        words.push_back(word);
    }
    return words;
}

/// The typing errors that are forgiven in a word
size_t GetAllowedErrors(const wxString& word)
{
    if (word.length() < 4) {
        return 0;
    }
    return word.length() < 8 ? 1 : 2;
}

bool HasTypoOf(const std::vector<wxString>& words, const wxString& typed)
{
    const size_t allowed = GetAllowedErrors(typed);
    if (allowed == 0) {
        return false;
    }
    return std::any_of(words.begin(), words.end(), [&](const wxString& word) {
        // The user may not be done with the word: compare with its start too. The first letter is usually right, and
        // without this check there are too many matches
        if (word[0] != typed[0]) {
            return false;
        }
        for (size_t length : {typed.length() - 1, typed.length(), typed.length() + 1, word.length()}) {
            if (CommandMatcher::EditDistance(typed, word.Left(length), allowed) <= allowed) {
                return true;
            }
        }
        return false;
    });
}

bool HasWordStart(const std::vector<wxString>& words, const wxString& typed)
{
    return std::any_of(words.begin(), words.end(), [&](const wxString& word) { return word.StartsWith(typed); });
}

wxString GetInitials(const std::vector<wxString>& words)
{
    wxString initials;
    for (const wxString& word : words) {
        initials << word[0];
    }
    return initials;
}
} // namespace

size_t CommandMatcher::EditDistance(const wxString& a, const wxString& b, size_t limit)
{
    const std::wstring first = a.ToStdWstring();
    const std::wstring second = b.ToStdWstring();
    const size_t rows = first.length();
    const size_t columns = second.length();
    if ((rows > columns ? rows - columns : columns - rows) > limit) {
        return limit + 1;
    }

    std::vector<size_t> before_last(columns + 1);
    std::vector<size_t> last(columns + 1);
    std::vector<size_t> current(columns + 1);
    for (size_t column = 0; column <= columns; ++column) {
        last[column] = column;
    }
    for (size_t row = 1; row <= rows; ++row) {
        current[0] = row;
        for (size_t column = 1; column <= columns; ++column) {
            const size_t cost = first[row - 1] == second[column - 1] ? 0 : 1;
            current[column] = std::min({last[column] + 1, current[column - 1] + 1, last[column - 1] + cost});
            if (row > 1 && column > 1 && first[row - 1] == second[column - 2] && first[row - 2] == second[column - 1]) {
                // two letters in the wrong order
                current[column] = std::min(current[column], before_last[column - 2] + 1);
            }
        }
        std::swap(before_last, last);
        std::swap(last, current);
    }
    return std::min(last[columns], limit + 1);
}

std::optional<int>
CommandMatcher::Match(const wxString& query, const wxString& name, const wxString& path, const wxArrayString& aliases)
{
    const wxString typed = query.Lower().Trim().Trim(false);
    if (typed.empty()) {
        return 0;
    }

    const wxString lower_name = name.Lower();
    const wxString lower_path = path.Lower();
    const std::vector<wxString> typed_words = SplitWords(typed);
    if (typed_words.empty()) {
        // Only punctuation
        return lower_name.Contains(typed) ? std::optional<int>{kNameInside} : std::nullopt;
    }
    const std::vector<wxString> name_words = SplitWords(lower_name);
    const std::vector<wxString> path_words = SplitWords(lower_path);

    int score = 0;
    for (const wxString& word : typed_words) {
        if (std::find(name_words.begin(), name_words.end(), word) != name_words.end()) {
            score += kNameWord;
        } else if (HasWordStart(name_words, word)) {
            score += kNameWordStart;
        } else if (word.length() > 1 && typed_words.size() == 1 && GetInitials(name_words).StartsWith(word)) {
            score += kNameInitials;
        } else if (lower_name.Contains(word)) {
            score += kNameInside;
        } else if (std::any_of(aliases.begin(), aliases.end(), [&](const wxString& alias) {
                       return HasWordStart(SplitWords(alias.Lower()), word);
                   })) {
            score += kAlias;
        } else if (HasWordStart(path_words, word)) {
            score += kPathWordStart;
        } else if (lower_path.Contains(word)) {
            score += kPathInside;
        } else if (HasTypoOf(name_words, word)) {
            score += kNameTypo;
        } else if (HasTypoOf(path_words, word)) {
            score += kPathTypo;
        } else {
            return std::nullopt;
        }
    }

    if (lower_name == typed ||
        std::any_of(aliases.begin(), aliases.end(), [&](const wxString& alias) { return alias.Lower() == typed; })) {
        score += kNameIsQuery;
    } else if (lower_name.StartsWith(typed)) {
        score += kNameStartsWithQuery;
    } else if (lower_name.Contains(typed)) {
        score += kNameContainsQuery;
    }
    return score;
}
