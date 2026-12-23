#include "SnippetSession.hpp"

#include <algorithm>
#include <utility>

SnippetSession::SnippetSession(const Snippet& snippet, int pos)
    : m_range{pos, pos + static_cast<int>(snippet.text.size())}
    , m_fields(snippet.fields)
{
    for (auto& field : m_fields) {
        field.range.start += pos;
        field.range.end += pos;
        m_numbers.push_back(field.number);
    }

    // 0 is the last one
    std::ranges::sort(m_numbers, {}, [](int number) { return std::pair{number == 0, number}; });
    const auto duplicates = std::ranges::unique(m_numbers);
    m_numbers.erase(duplicates.begin(), duplicates.end());
}

void SnippetSession::OnInserted(int pos, int length)
{
    // Where the text goes when it is added at the edge of 2 fields: into the active one
    const int active_number = GetActiveNumber();
    size_t active = m_fields.size();
    for (size_t i = 0; i < m_fields.size(); ++i) {
        const auto& field = m_fields[i];
        if (field.number == active_number && field.range.start <= pos && pos <= field.range.end) {
            active = i;
            break;
        }
    }
    const bool in_active = active < m_fields.size();

    for (size_t i = 0; i < m_fields.size(); ++i) {
        auto& range = m_fields[i].range;
        if (i == active || (in_active && Snippet::IsInside(m_fields, active, i))) {
            range.end += length;
        } else if (range.start > pos || (range.start == pos && (!in_active || i > active))) {
            range.start += length;
            range.end += length;
        } else if (range.end > pos) {
            range.end += length;
        }
    }

    if (pos < m_range.start || (pos == m_range.start && !in_active)) {
        m_range.start += length;
        m_range.end += length;
    } else if (pos <= m_range.end) {
        m_range.end += length;
    }
}

void SnippetSession::OnDeleted(int pos, int length)
{
    const SnippetRange deleted{pos, pos + length};
    if (deleted.start <= m_range.start && m_range.end <= deleted.end) {
        // The user can also type over a field that is the whole snippet: this is not the end of it
        const auto active = GetActive();
        m_isGone = m_isGone || deleted != m_range || std::ranges::find(active, m_range) == active.end();
    }

    auto update = [pos, length](SnippetRange& range) {
        for (int* edge : {&range.start, &range.end}) {
            if (*edge > pos) {
                *edge = std::max(pos, *edge - length);
            }
        }
    };
    update(m_range);
    for (auto& field : m_fields) {
        update(field.range);
    }
}

void SnippetSession::Next()
{
    if (!IsLast()) {
        ++m_current;
    }
}

void SnippetSession::Previous()
{
    if (m_current > 0) {
        --m_current;
    }
}

std::vector<SnippetRange> SnippetSession::GetActive() const
{
    std::vector<SnippetRange> ranges;
    for (const auto& field : m_fields) {
        if (field.number == GetActiveNumber()) {
            ranges.push_back(field.range);
        }
    }
    return ranges;
}
