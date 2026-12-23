#pragma once

#include "SnippetParser.hpp"
#include "codelite_exports.h"

#include <vector>

/// The state of a snippet after it was inserted: which field is active, and where the fields are while the user types.
/// It knows only positions, the editor part is in clSnippetManager
class WXDLLIMPEXP_CL SnippetSession
{
public:
    /// @param pos the position in the document where the text of the snippet starts
    SnippetSession(const Snippet& snippet, int pos);

    /// Text was added to the document
    void OnInserted(int pos, int length);
    /// Text was removed from the document
    void OnDeleted(int pos, int length);

    /// Move to the next field. The last one is field 0
    void Next();
    /// Move to the previous field. It stays on the first one
    void Previous();

    /// Is this the last field (number 0)? There is nothing left to fill in
    bool IsLast() const { return m_current + 1 == m_numbers.size(); }

    /// The active field. More than one range when the number is used more than once
    std::vector<SnippetRange> GetActive() const;

    /// The text of the snippet was removed, alone or with the text around it (e.g. a formatter replaced the whole file)
    bool IsGone() const { return m_isGone; }

    /// The whole snippet
    const SnippetRange& GetRange() const { return m_range; }
    bool Contains(int pos) const { return m_range.start <= pos && pos <= m_range.end; }

private:
    int GetActiveNumber() const { return m_numbers[m_current]; }

    SnippetRange m_range;
    std::vector<SnippetField> m_fields; // in the order of the text
    std::vector<int> m_numbers;         // the order to visit them: 1, 2, ..., 0
    size_t m_current = 0;
    bool m_isGone = false;
};
