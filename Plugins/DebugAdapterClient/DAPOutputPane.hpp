#pragma once

#include "DAPConsoleOutput.hpp"
#include "DAPModuleView.h"
#include "Notebook.h"
#include "RunDebug/DebugConsolePanel.hpp"
#include "dap/dap.hpp"

#include <wx/panel.h>

class DAPOutputPane : public wxPanel
{
    Notebook* m_notebook = nullptr;
    DAPConsoleOutput* m_consoleTab = nullptr;
    DAPModuleView* m_moduleTab = nullptr;
    DebugConsolePanel* m_debugConsole = nullptr;

public:
    DAPOutputPane(wxWindow* parent);
    virtual ~DAPOutputPane() = default;

    DebugConsolePanel* GetDebugConsole() const { return m_debugConsole; }

    void AddEvent(dap::ModuleEvent* event);
    void AddEvent(dap::OutputEvent* event);
};
