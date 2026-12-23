#pragma once

#include "clSashGrabber.h"
#include "cl_command_event.h"
#include "wxTerminalCtrl/wxTerminalHistory.hpp"

#include <vector>
#include <wx/panel.h>
#include <wx/timer.h>

class wxAuiToolBar;
class wxAuiToolBarEvent;
class wxBoxSizer;
class wxButton;
class wxStaticText;
class wxStyledTextCtrl;
class wxStyledTextEvent;
class wxTextCtrl;

struct TargetRange {
    enum FailReason {
        NONE,
        REACHED_EOF,
        REACHED_SOF,
        EMPTY_RANGE,
        BAD_PATTERN,
    };
    int start_pos = wxNOT_FOUND;
    int end_pos = wxNOT_FOUND;
    FailReason why = NONE;

    TargetRange() = default;

    // this constructor is required to silence errors on macOS with latest clang
    TargetRange(int start, int end)
        : start_pos(start)
        , end_pos(end)
        , why(NONE)
    {
    }

    bool Equals(const TargetRange& other) const { return start_pos == other.start_pos && end_pos == other.end_pos; }
    bool IsOk() const { return start_pos != wxNOT_FOUND && end_pos != wxNOT_FOUND; }
    using Vec_t = std::vector<TargetRange>;
};

/// The find and replace bar. It is shown inside the editor that it searches, at the top right.
///
/// There is one bar for all the editors: it moves to the editor that is searched. It is not a child of the editor,
/// because Scintilla moves its child windows when it scrolls (see clStickyScroll).
class FindBar : public wxPanel, public clSashOwner
{
public:
    explicit FindBar(wxWindow* parent);
    ~FindBar() override;

    // clSashOwner: only used to stop a drag of the left side with Escape
    wxWindow* GetSashWindow() const override { return const_cast<FindBar*>(this); }
    int GetSashAt(const wxPoint& WXUNUSED(pt)) const override { return 0; }
    bool CancelSashDrag() override;

    /// Show or hide the bar. The selected text of the editor becomes the text to find
    bool Show(bool show = true) override;
    /// Show the bar and search for `find_what`. When it has more than one line, search in these lines instead
    bool Show(const wxString& find_what, bool show_replace);
    bool ShowForPlugins();

    wxStyledTextCtrl* GetEditor() { return m_sci; }
    void SetEditor(wxStyledTextCtrl* sci);

    /// allow outside controls to trigger the search
    void FindPrevious();
    void FindNext();

    size_t GetSearchFlags() const { return m_searchFlags; }
    wxString GetFindWhat() const;
    /// F3 in `sci`. With `use_selection`, the selected text becomes the text to find, unless it is the last match
    void FindFromEditor(wxStyledTextCtrl* sci, bool use_selection, bool is_next);

protected:
    enum eFindFlags {
        FIND_DEFAULT = 0,
        FIND_PREV = (1 << 0),
        FIND_INCREMENT = (1 << 1),
        FIND_GOTOLINE = (1 << 2),
    };

    // The user interface
    void CreateControls();
    void AddTools();
    void UpdateSizes();
    /// The width that the texts of the 2 buttons need now
    int MeasureButtons() const;
    void ShowReplaceRow(bool show);
    void UpdateTools();
    /// Move the bar to its place in the editor, or hide it while the editor is not visible
    void Place();
    wxWindow* GetParentFor(wxStyledTextCtrl* sci) const;
    void SetMessage(const wxString& message, bool is_error = false);
    bool DoShow(bool show, const wxString& find_what, bool show_replace);
    void FocusFindField();

    // Searching

    /**
     * @brief find text in the editor
     * @param find_flags FIND_PREV: search from the current position to the start of the document
     * @param target use this range for the search
     * @return the start and end positions of the match
     */
    TargetRange DoFind(size_t find_flags, const TargetRange& target = {});

    /// Same as the above. When there is no match, continue from the other end of the document
    TargetRange DoFindWithWrap(size_t find_flags);

    /// All the matches in `target`. Stops after `max_matches`, or after `max_time_ms` (0: no limit)
    TargetRange::Vec_t DoFindAll(const TargetRange& target, size_t max_matches = 0, long max_time_ms = 0);

    /// The whole document, or the lines of "Find in Selection"
    TargetRange GetSearchRange() const;

    // replace the current target
    // returns the length of the replacement text
    int DoReplace(const TargetRange& range);
    /// The text that replaces the match that DoFind() found last, with the groups of a regular expression
    wxString GetReplacement(const TargetRange& match) const;
    void DoReplaceAll();
    void DoSelectAll();

    /// Count the matches again, and mark them in the editor
    void RefreshMatches();
    void ClearMarks();
    /// "3 of 12"
    void UpdateCount();
    void ToggleFlag(int flag);
    void SetInSelection(bool in_selection);
    wxString GetEditorSelection() const;
    /// Put a text from an editor in the field, so that the search finds exactly this text
    void SetFindText(const wxString& text);
    /// Is the selection of the editor a match of the current search?
    bool IsMatchSelected();

    // Events
    void OnTool(wxCommandEvent& event);
    void OnText(wxCommandEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnCharHook(wxKeyEvent& event);
    void OnReplace(wxCommandEvent& event);
    void OnReplaceAll(wxCommandEvent& event);
    void OnFindNextCaret(wxCommandEvent& event);
    void OnFindPreviousCaret(wxCommandEvent& event);
    void FindWordAtCaret(wxCommandEvent& event, size_t find_flags);
    void OnReleaseEditor(clFindEvent& event);
    void OnEditorFocus(clCommandEvent& event);
    void OnEditorModified(wxStyledTextEvent& event);
    void OnEditorDestroyed(wxWindowDestroyEvent& event);
    void OnThemeChanged(clCommandEvent& event);
    void OnIdle(wxIdleEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnPaint(wxPaintEvent& event);
    void OnMouse(wxMouseEvent& event);
    void EndResize(bool keep);
    void OnCaptureLost(wxMouseCaptureLostEvent& event);

    void ShowMoreMenu();
    void ShowHistoryMenu(wxTextCtrl* ctrl);

    /// Add the "Find" text to the history, and save the history
    void UpdateFindHistory();
    /// Add the "Replace with" text to the history, and save the history
    void UpdateReplaceHistory();

private:
    wxStyledTextCtrl* m_sci = nullptr;
    wxWindow* m_home = nullptr; // the parent while the bar is not in use

    wxTextCtrl* m_textCtrlFind = nullptr;
    wxTextCtrl* m_textCtrlReplace = nullptr;
    wxAuiToolBar* m_expander = nullptr;
    wxAuiToolBar* m_options = nullptr;
    wxAuiToolBar* m_actions = nullptr;
    wxStaticText* m_message = nullptr;
    wxButton* m_buttonReplace = nullptr;
    wxButton* m_buttonReplaceAll = nullptr;
    int m_buttonWidth = 0; // the result of MeasureButtons() when the bar got its sizes
    wxBoxSizer* m_replaceRow = nullptr;

    size_t m_searchFlags = 0;
    bool m_highlightMatches = true;
    bool m_markLines = false;
    bool m_inSelection = false;
    TargetRange m_selectionRange; // the lines of "Find in Selection"

    TargetRange::Vec_t m_matches;
    bool m_tooManyMatches = false;
    TargetRange m_countedSelection; // the selection that the count was made for

    bool m_isActive = false; // the user opened the bar. It can be hidden while the editor is not visible
    bool m_atBottom = false; // the match is below the bar, so the bar is at the bottom
    bool m_isReplacing = false;
    int m_width = 0;
    int m_dragStart = wxNOT_FOUND;
    int m_dragWidth = 0;
    int m_dragOldWidth = 0; // the value of m_width before the drag

    wxTimer m_timer;
    wxTerminalHistory m_findHistory;
    wxTerminalHistory m_replaceHistory;
};
