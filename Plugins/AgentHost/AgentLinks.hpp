#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

/// Web addresses in the text of an agent. No GUI, so the unit tests can use it
namespace AgentLinks
{
/// The web address at this place of the terminal, or an empty text. `rows` is the text that is on the screen, one
/// character for each cell. `width` is the number of cells in a row. An address that goes on in the next rows is put
/// together again
inline std::u32string FindAt(const std::vector<std::u32string>& rows, size_t row, size_t column, size_t width)
{
    struct Part {
        size_t begin = 0;
        size_t end = 0; // after the last character
    };
    // Also the lines of a box around the text end an address
    const auto is_gap = [](char32_t c) {
        return c <= U' ' || c == U'"' || c == U'<' || c == U'>' || c == U'`' || (c >= 0x2500 && c <= 0x259F) ||
               c == 0xA0;
    };
    const auto part_at = [&](const std::u32string& text, size_t where) {
        Part part{where, where};
        while (part.begin > 0 && !is_gap(text[part.begin - 1])) {
            --part.begin;
        }
        while (part.end < text.size() && !is_gap(text[part.end])) {
            ++part.end;
        }
        return part;
    };
    if (row >= rows.size() || column >= rows[row].size() || is_gap(rows[row][column])) {
        return {};
    }

    // A program breaks a long address only when the row is full. Some leave a small margin
    constexpr size_t kMargin = 4;
    const auto goes_on = [&](size_t end) { return end + kMargin >= width; };
    const auto first_part = [&](const std::u32string& text) {
        size_t where = 0;
        while (where < text.size() && is_gap(text[where])) {
            ++where;
        }
        return where < text.size() ? part_at(text, where) : Part{};
    };

    const Part clicked = part_at(rows[row], column);
    std::u32string address = rows[row].substr(clicked.begin, clicked.end - clicked.begin);
    size_t offset = column - clicked.begin;

    for (size_t i = row, begin = clicked.begin; i > 0 && address.find(U"://") == std::u32string::npos; --i) {
        if (first_part(rows[i]).begin != begin) {
            break; // there is other text before it
        }
        const std::u32string& previous = rows[i - 1];
        size_t last = previous.size();
        while (last > 0 && is_gap(previous[last - 1])) {
            --last;
        }
        if (last == 0 || !goes_on(last)) {
            break;
        }
        const Part part = part_at(previous, last - 1);
        address.insert(0, previous, part.begin, part.end - part.begin);
        offset += part.end - part.begin;
        begin = part.begin;
    }
    for (size_t i = row, end = clicked.end; i + 1 < rows.size() && goes_on(end); ++i) {
        const Part part = first_part(rows[i + 1]);
        const std::u32string next = rows[i + 1].substr(part.begin, part.end - part.begin);
        if (next.empty() || next.find(U"://") != std::u32string::npos) {
            break;
        }
        address += next;
        end = part.end;
    }

    size_t start = std::u32string::npos;
    for (const std::u32string_view scheme : {U"https://", U"http://"}) {
        start = std::min(start, address.find(scheme));
    }
    if (start == std::u32string::npos || offset < start) {
        return {};
    }
    address.erase(0, start);
    // The end of the sentence is not a part of it. A closing bracket is one only if the address has the opening one
    while (!address.empty()) {
        const char32_t last = address.back();
        const bool is_bracket = (last == U')' && address.find(U'(') == std::u32string::npos) ||
                                (last == U']' && address.find(U'[') == std::u32string::npos);
        if (!is_bracket && std::u32string_view(U".,;:!?'*").find(last) == std::u32string_view::npos) {
            break;
        }
        address.pop_back();
    }
    return address;
}

/// The login page of an agent sends the user back to a small web server of the agent. That one is in the lock, so the
/// browser of the user cannot reach it. With the other place that the agent supports (`manual`, it shows a code to
/// copy), the login works. Every other address stays as it is
inline std::string FixLoginAddress(const std::string& address, const std::string& manual)
{
    static const std::string kName = "redirect_uri=";
    size_t begin = address.find("?" + kName);
    if (begin == std::string::npos) {
        begin = address.find("&" + kName);
    }
    if (manual.empty() || begin == std::string::npos) {
        return address;
    }
    begin += 1 + kName.size();
    const size_t end = std::min(address.find_first_of("&#", begin), address.size());
    const std::string old = address.substr(begin, end - begin);
    bool is_local = false;
    for (const char* start :
         {"http%3A%2F%2Flocalhost%3A", "http%3A%2F%2F127.0.0.1%3A", "http://localhost:", "http://127.0.0.1:"}) {
        is_local = is_local || old.rfind(start, 0) == 0;
    }
    if (!is_local) {
        return address;
    }
    std::string encoded;
    for (const char c : manual) {
        encoded += c == ':' ? "%3A" : c == '/' ? "%2F" : std::string(1, c);
    }
    return address.substr(0, begin) + encoded + address.substr(end);
}
} // namespace AgentLinks
