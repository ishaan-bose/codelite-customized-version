#pragma once

#include "LSP/basic_types.h"
#include "codelite_exports.h"

#include <string>
#include <vector>
#include <wx/eventfilter.h>
#include <wx/stc/stc.h>
#include <wx/weakref.h>
#include <wx/window.h>

class IEditor;
class clPeekHeader;
class clThemedTreeCtrl;

/// Peek view: shows the code of a definition, or of the references, below a line of the editor. The user reads and
/// edits this code without leaving the editor.
///
/// - The view has the width of the editor, and it scrolls with it. An empty annotation makes room for it, so it does
/// not
///   hide the code below the line.
/// - When the file is open in a tab, the view shows the document of that tab. When it is not, the first change opens it
///   in a tab in the background. So a change is never lost, and saving is the same as for every other file.
///
/// This window is not a child of the editor: Scintilla moves its child windows when it scrolls (see clStickyScroll). It
/// is the visible part of the view, and the panel inside it has the full height. It deletes itself when it is closed.
class WXDLLIMPEXP_SDK clPeekView : public wxWindow, public wxEventFilter
{
public:
    /// Show `locations` below `line` of `editor`. `locations` must not be empty
    clPeekView(IEditor* editor, int line, const std::vector<LSP::Location>& locations);
    ~clPeekView() override;

    /// Close the view, and give the focus to the editor
    void CloseView();

    /// While the view has the focus, the commands of the main menu are for the view
    int FilterEvent(wxEvent& event) override;

private:
    /// Run a command of the main menu in the view
    /// @return false when the view does not have this command
    bool RunCommand(int command_id);
    /// The same, but it also stops the commands that would use the editor below the view
    /// @return false when the command can run as usual
    bool HandleCommand(int command_id);

    void OnIdle(wxIdleEvent& event);
    void OnCharHook(wxKeyEvent& event);
    void OnEditorCharHook(wxKeyEvent& event);
    void OnEditorUpdateUI(wxStyledTextEvent& event);
    void OnEditorModified(wxStyledTextEvent& event);
    void OnEditorDestroyed(wxWindowDestroyEvent& event);
    void OnActiveEditorChanged(wxCommandEvent& event);
    void OnThemeChanged(wxEvent& event);
    void OnCodeModified(wxStyledTextEvent& event);
    void OnCharAdded(wxStyledTextEvent& event);
    void OnTreeSelection(wxTreeEvent& event);
    void OnTreeActivated(wxTreeEvent& event);

    // The place in the editor
    void DoUpdate();
    void MakeRoom();
    void RemoveRoom();
    void ScrollIntoView();

    // The code
    void CreateTree();
    void ShowLocation(size_t index);
    void LoadFile(const wxString& path);
    void ApplyStyles(const wxString& path);
    void GoToLocation();
    void UpdateHeader();
    void OpenInTabForEditing();
    void OpenLocation();
    void Save();
    void UndoOrRedo(int command_id);
    IEditor* GetPeekedEditor() const;

    wxWeakRef<wxStyledTextCtrl> m_ctrl;
    /// The line of the editor that the view is attached to
    int m_line = 0;
    /// The editor is empty now: the next text replaces the old one
    bool m_allTextRemoved = false;
    int m_rows = 0;
    bool m_dirty = true;
    bool m_closing = false;

    wxWindow* m_panel = nullptr;
    clPeekHeader* m_header = nullptr;
    wxStyledTextCtrl* m_code = nullptr;
    clThemedTreeCtrl* m_tree = nullptr;

    std::vector<LSP::Location> m_locations;
    size_t m_current = 0;
    wxString m_path;
    /// The tab with the file, when there is one. The view shows its document
    wxWeakRef<wxStyledTextCtrl> m_shared;
    bool m_isShared = false;
    bool m_loading = false;
    bool m_openingTab = false;
    bool m_goToLocation = false;
    /// The text of the file, when it is not open in a tab
    std::string m_originalText;
};
