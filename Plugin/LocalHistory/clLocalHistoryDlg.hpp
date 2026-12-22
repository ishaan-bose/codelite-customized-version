#pragma once

#include "clLocalHistoryStore.hpp"

#include <string>
#include <vector>
#include <wx/dataview.h>
#include <wx/dialog.h>
#include <wx/stc/stc.h>

/// Lists the versions of a file, with a preview. It ends with wxID_REPLACE (restore the selected version),
/// wxID_VIEW_DETAILS (compare it with the current file) or wxID_CANCEL
class clLocalHistoryDlg : public wxDialog
{
public:
    /// `current_text` is the text of the file now, in UTF-8
    clLocalHistoryDlg(wxWindow* parent,
                      const wxString& path,
                      const std::vector<clLocalHistoryStore::Version>& versions,
                      const std::string& current_text,
                      bool file_exists);

    const clLocalHistoryStore::Version* GetSelection() const;

    static wxString FormatTime(int64_t time_ms);
    /// Read a version as the editor does. The result is in UTF-8
    static std::string ReadText(const wxString& path);

private:
    void OnSelectionChanged(wxDataViewEvent& event);
    void OnButton(wxCommandEvent& event);
    void OnUpdateButton(wxUpdateUIEvent& event);
    void ShowPreview();

    const std::vector<clLocalHistoryStore::Version>& m_versions;
    const std::string& m_currentText;
    wxDataViewListCtrl* m_list = nullptr;
    wxStyledTextCtrl* m_preview = nullptr;
    bool m_fileExists = true;
};
