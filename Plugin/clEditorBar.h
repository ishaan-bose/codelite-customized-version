#pragma once

#include "LSP/basic_types.h"
#include "clBreadcrumbs.hpp"
#include "clFileSystemEvent.h"
#include "cl_command_event.h"
#include "wxcrafter_plugin.hpp"

#include <optional>
#include <vector>
#include <wx/colour.h>
#include <wx/font.h>
#include <wx/stc/stc.h>

class WXDLLIMPEXP_SDK clEditorBar : public clEditorBarBase
{
public:
    struct ScopeEntry {
        wxString display_string;
        int line_number = wxNOT_FOUND;
        using vec_t = std::vector<ScopeEntry>;
        LSP::Range range;
        bool operator<(const ScopeEntry& right) const { return line_number < right.line_number; }
        bool is_ok() const { return !display_string.empty() && line_number != wxNOT_FOUND; }

        inline std::optional<std::pair<int, int>> GetScopeRange(wxStyledTextCtrl* ctrl) const
        {
            if (ctrl == nullptr || !range.IsOk()) {
                return std::nullopt;
            }
            int start_pos = ctrl->PositionFromLine(range.GetStart().GetLine());
            start_pos += range.GetStart().GetCharacter();

            int end_pos = ctrl->PositionFromLine(range.GetEnd().GetLine());
            end_pos += range.GetEnd().GetCharacter();
            return std::make_pair(start_pos, end_pos);
        }
    };

private:
    ScopeEntry::vec_t m_scopes;
    wxString m_scopesFile;
    wxFont m_textFont;
    wxRect m_scopeRect;
    wxBitmap m_functionBmp;

    // Breadcrumbs
    wxString m_filename;
    wxString m_filenameRelative;
    wxString m_projectFile;
    wxString m_projectName;
    wxArrayString m_breadcrumbs;

    wxRect m_filenameRect;

    // Bookmarks button
    wxBitmap m_bookmarksBmp;
    wxRect m_bookmarksRect;

    bool m_shouldShow = false;

    clBreadcrumbs* m_breadcrumbsCtrl = nullptr;
    wxArrayString m_folders; // The folder of each part, before the part of the file
    wxString m_scopeText;    // The function or the class of the caret

private:
    void DoRefreshColoursAndFonts();
    void CreateBookmarksBitmap();
    const clEditorBar::ScopeEntry& FindByLine(int lineNumber) const;
    void UpdateScope();
    void UpdateBreadcrumbs();
    void OnBreadcrumbClicked(wxCommandEvent& event);
    /// The files and the folders of `folder`, a click opens the file
    void ShowFolderMenu(size_t index);
    void AppendFolder(wxMenu* menu, const wxString& folder, wxMenu* top_menu, bool with_folders);

public:
    clEditorBar(wxWindow* parent);
    ~clEditorBar() override;
    void SetScopes(const wxString& filename, const clEditorBar::ScopeEntry::vec_t& entries);
    void UpdateScopesForCurrentEditor(const std::vector<LSP::SymbolInformation>& symbols);
    bool ShouldShow() const { return m_shouldShow; }
    void DoShow(bool s);
    void SetLabel(const wxString& text) override;
    void ClearLabel() { SetLabel(wxEmptyString); }
    wxString GetLabel() const override;
    /**
     * @brief Get the text of the current scope at the editor's cursor position.
     *
     * This function retrieves the text associated with the scope (such as a class,
     * struct, enum, or function) that contains the currently active line in the
     * editor. It returns an optional wxString containing the scope text if found,
     * otherwise returns std::nullopt.
     *
     * @return std::optional<wxString> The text of the current scope, or std::nullopt
     *         if no active editor is found or if the scope cannot be determined.
     */
    std::optional<wxString> GetCurrentScopeText() const;

protected:
    void OnButtonActions(wxCommandEvent& event) override;
    void OnButtonBookmarks(wxCommandEvent& event) override;
    void OnButtonScope(wxCommandEvent& event) override;
    void OnMarkerChanged(clCommandEvent& event);
    void OnEditorChanged(wxCommandEvent& e);
    void OnThemeChanged(clCommandEvent& e);
    void OnUpdate(clCodeCompletionEvent& event);
    void OnPathMoved(clFileSystemEvent& event);
};
