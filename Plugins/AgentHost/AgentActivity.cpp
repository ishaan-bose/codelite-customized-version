#include "AgentActivity.hpp"

#include "clThemedListCtrl.h"

#include <map>
#include <wx/datetime.h>
#include <wx/sizer.h>

namespace
{
constexpr size_t kMaxRows = 1000;

wxString GetKindName(const wxString& kind)
{
    const std::map<wxString, wxString> names = {
        {"start", _("Started")},
        {"program", _("Program")},
        {"site", _("Internet")},
        {"action", _("Asked CodeLite")},
        {"warning", _("Warning")},
        {"stop", _("Stop")},
        {"error", _("Error")},
    };
    const auto name = names.find(kind);
    return name == names.end() ? kind : name->second;
}
} // namespace

AgentActivity::AgentActivity(wxWindow* parent)
    : wxPanel(parent)
{
    SetSizer(new wxBoxSizer(wxVERTICAL));
    m_list = new clThemedListCtrl(this);
    m_list->AppendTextColumn(_("Time"));
    m_list->AppendTextColumn(_("What"));
    m_list->AppendTextColumn(_("Details"));
    m_list->SetShowHeader(true);
    GetSizer()->Add(m_list, wxSizerFlags(1).Expand());
}

AgentActivity::~AgentActivity() = default;

void AgentActivity::AddRow(const wxString& kind, const wxString& text)
{
    if (m_list->GetItemCount() >= kMaxRows) {
        m_list->DeleteItem(0);
    }
    wxVector<wxVariant> columns;
    columns.push_back(wxDateTime::Now().FormatISOTime());
    columns.push_back(GetKindName(kind));
    wxString line = text;
    line.Replace("\n", " ");
    columns.push_back(line.length() > 500 ? line.Left(500) + "..." : line);
    m_list->AppendItem(columns);
    m_list->EnsureVisible(m_list->RowToItem(static_cast<int>(m_list->GetItemCount()) - 1));
}
