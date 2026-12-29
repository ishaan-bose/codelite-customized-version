#include "clLocalHistoryDlg.hpp"

#include "ColoursAndFontsManager.h"
#include "Diff/clLineDiff.hpp"
#include "EditorView/clChangeMarkers.hpp"
#include "clThemedSplitterWindow.h"
#include "globals.h"
#include "lexer_configuration.h"

#include <algorithm>
#include <wx/button.h>
#include <wx/datetime.h>
#include <wx/filename.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace
{
constexpr int kNumberMargin = 0;
constexpr int kChangesMargin = 1;
} // namespace

clLocalHistoryDlg::clLocalHistoryDlg(wxWindow* parent,
                                     const wxString& path,
                                     const std::vector<clLocalHistoryStore::Version>& versions,
                                     const std::string& current_text,
                                     bool file_exists)
    : wxDialog(parent,
               wxID_ANY,
               wxString::Format(_("Local history: %s"), wxFileName(path).GetFullName()),
               wxDefaultPosition,
               wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
    , m_versions(versions)
    , m_currentText(current_text)
    , m_fileExists(file_exists)
{
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    SetSizer(sizer);

    auto* label = new wxStaticText(
        this, wxID_ANY, path, wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_START | wxST_NO_AUTORESIZE);
    sizer->Add(label, wxSizerFlags().Expand().Border(wxALL, FromDIP(5)));

    auto* splitter = new clThemedSplitterWindow(this);
    splitter->SetMinimumPaneSize(FromDIP(150));
    sizer->Add(splitter, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT, FromDIP(5)));

    m_list = new wxDataViewListCtrl(splitter, wxID_ANY);
    m_list->AppendTextColumn(_("Time"), wxDATAVIEW_CELL_INERT, FromDIP(160));
    m_list->AppendTextColumn(_("Saved"), wxDATAVIEW_CELL_INERT, FromDIP(100));
    m_list->AppendTextColumn(_("Size"), wxDATAVIEW_CELL_INERT, FromDIP(80));
    for (const auto& version : m_versions) {
        wxVector<wxVariant> row;
        row.push_back(FormatTime(version.time_ms));
        row.push_back(version.kind == clLocalHistoryStore::Kind::kBeforeSave ? _("Before a save")
                      : version.kind == clLocalHistoryStore::Kind::kUnsaved  ? _("Not saved")
                                                                             : _("Saved"));
        row.push_back(wxFileName::GetHumanReadableSize(wxULongLong(version.size), _("Empty")));
        m_list->AppendItem(row);
    }

    m_preview = new wxStyledTextCtrl(splitter, wxID_ANY);
    if (auto lexer = ColoursAndFontsManager::Get().GetLexerForFile(wxFileName(path).GetFullName())) {
        lexer->Apply(m_preview, true);
    }
    for (int i = 0; i < m_preview->GetMarginCount(); ++i) {
        m_preview->SetMarginWidth(i, 0);
    }
    m_preview->SetMarginType(kNumberMargin, wxSTC_MARGIN_NUMBER);
    m_preview->SetMarginWidth(kNumberMargin, m_preview->TextWidth(wxSTC_STYLE_LINENUMBER, "99999"));
    if (m_fileExists) {
        clChangeMarkers::SetupMargin(m_preview, kChangesMargin, FromDIP(4));
    }
    m_preview->SetScrollWidth(1);
    m_preview->SetScrollWidthTracking(true);
    m_preview->SetReadOnly(true);

    splitter->SplitVertically(m_list, m_preview, FromDIP(360));
    splitter->SetSashRatio(0.4, "local-history");

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->Add(new wxButton(this, wxID_REPLACE, _("Restore")), wxSizerFlags().Border(wxRIGHT, FromDIP(5)));
    if (m_fileExists) {
        buttons->Add(new wxButton(this, wxID_VIEW_DETAILS, _("Compare")), wxSizerFlags().Border(wxRIGHT, FromDIP(5)));
    }
    buttons->AddStretchSpacer();
    buttons->Add(new wxButton(this, wxID_CANCEL, _("Close")));
    sizer->Add(buttons, wxSizerFlags().Expand().Border(wxALL, FromDIP(5)));

    m_list->Bind(wxEVT_DATAVIEW_SELECTION_CHANGED, &clLocalHistoryDlg::OnSelectionChanged, this);
    for (int id : {wxID_REPLACE, wxID_VIEW_DETAILS}) {
        Bind(wxEVT_BUTTON, &clLocalHistoryDlg::OnButton, this, id);
        Bind(wxEVT_UPDATE_UI, &clLocalHistoryDlg::OnUpdateButton, this, id);
    }

    if (!m_versions.empty()) {
        // The newest version is often the same as the file: select the first one that is different
        size_t row = 0;
        for (size_t i = 0; m_fileExists && i < m_versions.size(); ++i) {
            if (ReadText(m_versions[i].file.wstring()) != m_currentText) {
                row = i;
                break;
            }
        }
        m_list->SelectRow(row);
        ShowPreview();
    }

    SetSize(FromDIP(wxSize(1000, 600)));
    CentreOnParent();
    m_list->SetFocus();
}

wxString clLocalHistoryDlg::FormatTime(int64_t time_ms)
{
    return wxDateTime(wxLongLong(time_ms)).Format("%Y-%m-%d %H:%M:%S");
}

std::string clLocalHistoryDlg::ReadText(const wxString& path)
{
    wxString text;
    BOM bom;
    ReadFileWithConversion(path, text, wxFONTENCODING_DEFAULT, &bom);
    return text.ToStdString(wxConvUTF8);
}

const clLocalHistoryStore::Version* clLocalHistoryDlg::GetSelection() const
{
    const int row = m_list->GetSelectedRow();
    return row >= 0 && row < static_cast<int>(m_versions.size()) ? &m_versions[row] : nullptr;
}

void clLocalHistoryDlg::OnSelectionChanged(wxDataViewEvent& event)
{
    event.Skip();
    ShowPreview();
}

void clLocalHistoryDlg::OnButton(wxCommandEvent& event) { EndModal(event.GetId()); }

void clLocalHistoryDlg::OnUpdateButton(wxUpdateUIEvent& event) { event.Enable(GetSelection() != nullptr); }

void clLocalHistoryDlg::ShowPreview()
{
    const auto* version = GetSelection();
    const std::string text = version ? ReadText(version->file.wstring()) : std::string{};
    m_preview->SetReadOnly(false);
    m_preview->SetText(wxString::FromUTF8(text));
    m_preview->SetReadOnly(true);
    if (!version || !m_fileExists) {
        return;
    }

    // Show what is different from the current text
    const auto hunks = LineDiff::Diff(LineDiff::SplitLines(m_currentText), LineDiff::SplitLines(text));
    clChangeMarkers::Show(m_preview, hunks);
    if (!hunks.empty()) {
        m_preview->SetFirstVisibleLine(std::max(0, m_preview->VisibleFromDocLine(hunks.front().start) - 3));
    }
}
