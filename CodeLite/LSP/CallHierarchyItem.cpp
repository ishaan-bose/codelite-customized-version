#include "CallHierarchyItem.hpp"

void LSP::CallHierarchyItem::FromJSON(const JSONItem& json)
{
    m_name = json["name"].toString();
    m_detail = json["detail"].toString();
    m_kind = json["kind"].fromNumber(kSK_Function);

    LSP::Range range;
    range.FromJSON(json["selectionRange"]);
    m_location = LSP::Location{json["uri"].toString(), range};
    m_json = json.format(false);
}

nlohmann::json LSP::CallHierarchyItem::ToJSON() const
{
    auto json = nlohmann::json::parse(m_json.ToStdString(wxConvUTF8), nullptr, false);
    return json.is_discarded() ? nlohmann::json::object() : json;
}
