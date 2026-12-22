#pragma once

#include "SnippetSession.hpp"
#include "codelite_exports.h"

#include <vector>
#include <wx/event.h>
#include <wx/stc/stc.h>
#include <wx/string.h>

/// Inserts snippets, and moves the caret between their fields: Tab goes to the next field, Shift+Tab to the previous
/// one and Escape stops
class WXDLLIMPEXP_SDK clSnippetManager : public wxEvtHandler
{
protected:
    int InsertTextSimple(wxStyledTextCtrl* ctrl, const wxString& text);
    void SetCaretAt(wxStyledTextCtrl* ctrl, int pos);

public:
    clSnippetManager() = default;
    ~clSnippetManager() override = default;

    static clSnippetManager& Get();
    /**
     * @brief insert a code snippet into the editor. The only field is `|`, the place of the caret
     */
    void Insert(wxStyledTextCtrl* ctrl, const wxString& snippet);

    /**
     * @brief replace a range of the editor with a snippet that has numbered fields, for example
     * `for (int ${1:i} = 0; $1 < ${2:count}; ++$1) {\n\t$0\n}`. The first field is selected, and the snippet is active
     * until the user leaves it. The snippet uses the indentation and the line endings of the editor
     */
    void InsertWithFields(wxStyledTextCtrl* ctrl, int start, int end, const wxString& snippet);

    /**
     * @brief return true while a field of a snippet is selected in `ctrl` and the user did not type into it yet
     */
    bool IsFieldSelected(wxStyledTextCtrl* ctrl) const;

    /**
     * @brief go to the next or to the previous field of the active snippet
     * @return false when there is no active snippet in `ctrl`
     */
    bool MoveToField(wxStyledTextCtrl* ctrl, bool forward);

    /**
     * @brief forget the active snippets, their text stays
     */
    void Stop();

private:
    void SelectActiveField();
    /// Make the snippets that are complete inactive
    void PopCompleted();

    void OnModified(wxStyledTextEvent& event);
    void OnUpdateUI(wxStyledTextEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnDestroy(wxWindowDestroyEvent& event);

    wxStyledTextCtrl* m_ctrl = nullptr;
    /// A snippet can be inserted into a field of another snippet. The last one is the active one
    std::vector<SnippetSession> m_sessions;
};
