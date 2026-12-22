#pragma once

#include "LSP/PythonTools.hpp"
#include "LSPDetector.hpp"

/// Finds basedpyright and ruff, see PythonTools.hpp
class WXDLLIMPEXP_SDK LSPPythonToolsDetector : public LSPDetector
{
public:
    /// @param name PythonTools::BASEDPYRIGHT or PythonTools::RUFF
    LSPPythonToolsDetector(const wxString& name)
        : LSPDetector(name)
    {
    }

    void GetLanguageServerEntry(LanguageServerEntry& entry) override { entry = m_entry; }

protected:
    bool DoLocate() override
    {
        auto entry = PythonTools::CreateServerEntry(GetName(), PythonTools::Settings::Load());
        if (!entry.has_value()) {
            return false;
        }
        m_entry = *entry;
        SetCommand(m_entry.GetCommand());
        return true;
    }

private:
    LanguageServerEntry m_entry;
};
