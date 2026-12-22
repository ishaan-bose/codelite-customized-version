#include "CompletionMatcher.hpp"

#include <algorithm>
#include <vector>

namespace
{
bool IsUpper(char ch) { return ch >= 'A' && ch <= 'Z'; }
bool IsLower(char ch) { return ch >= 'a' && ch <= 'z'; }
bool IsDigit(char ch) { return ch >= '0' && ch <= '9'; }
char ToLower(char ch) { return IsUpper(ch) ? static_cast<char>(ch - 'A' + 'a') : ch; }
/// Bytes of a multi-byte character are part of a word
bool IsWordChar(char ch) { return IsUpper(ch) || IsLower(ch) || IsDigit(ch) || (ch & 0x80); }

/// Does a word start at `pos`? `push_back` has 2 words, `GetXMLNode` has 3
bool IsWordStart(std::string_view text, size_t pos)
{
    if (!IsWordChar(text[pos])) {
        return pos == 0;
    }
    if (pos == 0 || !IsWordChar(text[pos - 1])) {
        return true;
    }
    if (!IsUpper(text[pos])) {
        return false;
    }
    return !IsUpper(text[pos - 1]) || (pos + 1 < text.size() && IsLower(text[pos + 1]));
}

/// Every letter of `filter` starts a word of `text`, or follows the letter before it
bool MatchInitials(std::string_view filter, std::string_view text)
{
    // `reachable[t]`: the letters so far match, and the last one is text[t]
    std::vector<bool> reachable(text.size(), false);
    for (size_t f = 0; f < filter.size(); ++f) {
        std::vector<bool> next(text.size(), false);
        bool any_before = (f == 0);
        bool found = false;
        for (size_t t = 0; t < text.size(); ++t) {
            if (filter[f] == ToLower(text[t])) {
                const bool follows = f > 0 && t > 0 && reachable[t - 1];
                next[t] = follows || (any_before && IsWordStart(text, t));
                found = found || next[t];
            }
            any_before = any_before || reachable[t];
        }
        if (!found) {
            return false;
        }
        reachable.swap(next);
    }
    return true;
}

/// The letters of `filter` are in `text`, in this order. The first one starts a word
bool MatchScattered(std::string_view filter, std::string_view text)
{
    size_t f = 0;
    for (size_t t = 0; t < text.size() && f < filter.size(); ++t) {
        if (filter[f] == ToLower(text[t]) && (f > 0 || IsWordStart(text, t))) {
            ++f;
        }
    }
    return f == filter.size();
}
} // namespace

std::optional<int> CompletionMatcher::Match(std::string_view filter, std::string_view text)
{
    if (filter.empty()) {
        return 0;
    }
    if (filter.size() > text.size()) {
        return std::nullopt;
    }

    std::string lc_filter{filter};
    std::ranges::transform(lc_filter, lc_filter.begin(), ToLower);
    std::string lc_text{text};
    std::ranges::transform(lc_text, lc_text.begin(), ToLower);

    // Text that was typed with upper case letters prefers entries with the same case
    const bool any_case = (lc_filter == filter);
    auto with_case = [&](int score, size_t pos) {
        return score + (any_case || text.substr(pos, filter.size()) == filter ? 1 : 0);
    };

    size_t pos = lc_text.find(lc_filter);
    if (pos == 0) {
        return with_case(filter.size() == text.size() ? kExact : kPrefix, 0);
    }

    const size_t first_pos = pos;
    for (; pos != std::string::npos; pos = lc_text.find(lc_filter, pos + 1)) {
        if (IsWordStart(text, pos)) {
            return with_case(kWordStart, pos);
        }
    }
    if (MatchInitials(lc_filter, text)) {
        return kInitials;
    }
    if (first_pos != std::string::npos) {
        return with_case(kSubstring, first_pos);
    }
    if (MatchScattered(lc_filter, text)) {
        return kScattered;
    }
    return std::nullopt;
}

int CompletionMatcher::GetRank(int server_index, int usage_count, bool is_nearby)
{
    // Move the entry up by some places. The order of the server is still the main thing
    constexpr int kMaxUsageCount = 10;
    constexpr int kPlacesPerUsage = 3;
    constexpr int kPlacesNearby = 10;
    return server_index - (std::clamp(usage_count, 0, kMaxUsageCount) * kPlacesPerUsage) -
           (is_nearby ? kPlacesNearby : 0);
}
