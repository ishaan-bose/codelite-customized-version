#pragma once

#include "JSON.h"
#include "LSP/basic_types.h"
#include "codelite_exports.h"

#include <vector>

namespace LSP
{

enum class CallHierarchyDirection {
    /// The functions that call the function
    Incoming,
    /// The functions that the function calls
    Outgoing,
};

/// A function in the call hierarchy
class WXDLLIMPEXP_CL CallHierarchyItem
{
public:
    void FromJSON(const JSONItem& json);

    /// The item, as it came from the server. The server needs all of it to find the calls of this function
    nlohmann::json ToJSON() const;

    const wxString& GetName() const { return m_name; }
    /// More information, for example the class of a method. Can be empty
    const wxString& GetDetail() const { return m_detail; }
    eSymbolKind GetKind() const { return m_kind; }
    /// The file of the function, and the range of its name
    const LSP::Location& GetLocation() const { return m_location; }

    /// The places of the calls. They are in the file of the function that calls. Empty for the first function
    void SetCalls(const std::vector<LSP::Range>& calls) { m_calls = calls; }
    const std::vector<LSP::Range>& GetCalls() const { return m_calls; }

private:
    wxString m_name;
    wxString m_detail;
    eSymbolKind m_kind = kSK_Function;
    LSP::Location m_location;
    std::vector<LSP::Range> m_calls;
    wxString m_json;
};

} // namespace LSP
