#include "FileContentTracker.hpp"

#include "file_logger.h"

#include <algorithm>
#include <string>

namespace
{
const wxString EMPTY_STRING;
}

bool FileContentTracker::exists(const wxString& filepath)
{
    FileState* dummy = nullptr;
    return find(filepath, &dummy);
}

void FileContentTracker::erase(const wxString& filepath)
{
    for (size_t i = 0; i < m_files.size(); ++i) {
        if (m_files[i].file_path == filepath) {
            m_files.erase(m_files.begin() + i);
            break;
        }
    }
}

std::vector<LSP::TextDocumentContentChangeEvent> FileContentTracker::changes_from(const wxString& before,
                                                                                  const wxString& after)
{
    // One change: the lines from the first difference to the last one. The end is a real place in the text, also when
    // the last line has no line break: a server can ignore a change with a line that does not exist, and after that it
    // has another text than the editor
    const std::wstring from = before.ToStdWstring();
    const std::wstring to = after.ToStdWstring();
    if (from == to) {
        return {};
    }

    LSP::TextDocumentContentChangeEvent event;
    for (size_t i = from.find(L'\r'); i != std::wstring::npos; i = from.find(L'\r', i + 1)) {
        if (i + 1 == from.length() || from[i + 1] != L'\n') {
            // An old line ending of the Mac. Without a range, this is the whole text
            event.SetText(after);
            return {event};
        }
    }

    const size_t shorter = std::min(from.length(), to.length());
    size_t start = 0;
    while (start < shorter && from[start] == to[start]) {
        ++start;
    }
    // Go back to the start of the line
    start = start == 0 ? 0 : from.rfind(L'\n', start - 1) + 1; // npos + 1 is 0

    size_t same_end = 0; // this many characters at the end are the same
    while (same_end < shorter - start && from[from.length() - 1 - same_end] == to[to.length() - 1 - same_end]) {
        ++same_end;
    }
    // Go forward to the start of a line
    const size_t line_break = from.find(L'\n', from.length() - same_end);
    same_end = line_break == std::wstring::npos ? 0 : from.length() - line_break - 1;
    const size_t end = from.length() - same_end;

    LSP::Position start_pos;
    start_pos.SetLine(std::count(from.begin(), from.begin() + start, L'\n'));
    start_pos.SetCharacter(0);

    LSP::Position end_pos;
    end_pos.SetLine(std::count(from.begin(), from.begin() + end, L'\n'));
    size_t column = 0; // in units of UTF-16
    for (size_t i = end; i > 0 && from[i - 1] != L'\n'; --i) {
        column += static_cast<unsigned long>(from[i - 1]) > 0xFFFF ? 2 : 1;
    }
    end_pos.SetCharacter(column);

    LSP::Range range;
    range.SetStart(start_pos).SetEnd(end_pos);
    event.SetRange(range);
    event.SetText(to.substr(start, to.length() - same_end - start));
    return {event};
}

bool FileContentTracker::find(const wxString& filepath, FileState** state)
{
    for (size_t i = 0; i < m_files.size(); ++i) {
        if (m_files[i].file_path == filepath) {
            *state = &m_files[i];
            return true;
        }
    }
    return false;
}

void FileContentTracker::update_content(const wxString& filepath, const wxString& content)
{
    FileState* statePtr = nullptr;
    if (find(filepath, &statePtr)) {
        statePtr->content = content;
    } else {
        FileState state;
        state.content = content;
        state.file_path = filepath;
        m_files.push_back(state);
    }
}

bool FileContentTracker::get_last_content(const wxString& filepath, wxString* content)
{
    FileState* state = nullptr;
    if (find(filepath, &state)) {
        *content = state->content;
        return true;
    }
    return false;
}
