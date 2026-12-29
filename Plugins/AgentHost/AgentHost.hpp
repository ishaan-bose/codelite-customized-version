//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// Copyright            : (C) 2026 The CodeLite Team
// File name            : AgentHost.hpp
//
// -------------------------------------------------------------------------
// A
//              _____           _      _     _ _
//             /  __ \         | |    | |   (_) |
//             | /  \/ ___   __| | ___| |    _| |_ ___
//             | |    / _ \ / _  |/ _ \ |   | | __/ _ )
//             | \__/\ (_) | (_| |  __/ |___| | ||  __/
//              \____/\___/ \__,_|\___\_____/_|\__\___|
//
//                                                  F i l e
//
//    This program is free software; you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation; either version 2 of the License, or
//    (at your option) any later version.
//
//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "AgentHostPage.hpp"
#include "AgentManager.hpp"
#include "AgentTools.hpp"
#include "plugin.h"

#include <functional>
#include <map>
#include <memory>
#include <vector>

class wxCustomStatusBarFieldText;

class AgentHost : public IPlugin
{
public:
    AgentHost(IManager* manager);
    ~AgentHost() override;

    //--------------------------------------------
    // Abstract methods
    //--------------------------------------------
    void CreateToolBar(clToolBarGeneric* toolbar) override;
    /**
     * @brief Add the "AI" menu to the menu bar, before "Help". It is not a part of the menu of the plugins
     */
    void CreatePluginMenu(wxMenu* pluginsMenu) override;

    /**
     * @brief Unplug the plugin. Perform here any cleanup needed (e.g. unbind events, destroy allocated windows)
     */
    void UnPlug() override;

protected:
    void OnUseAI(wxCommandEvent& event);
    /// The same as the check box in the Project AI Settings
    void OnUseAIInProject(wxCommandEvent& event);
    /// While AI is off, only the entry that switches it on can be used
    void OnMenuUI(wxUpdateUIEvent& event);
    void OnSettings(wxCommandEvent& event);
    void OnLaunchAgent(wxCommandEvent& event);
    void OnStopAI(wxCommandEvent& event);
    /// The key of "Force Stop" must work wherever the cursor is, also where the control would use the key itself
    void OnStopKey(wxKeyEvent& event);
    void OnShowChanges(wxCommandEvent& event);
    void OnProjectSettings(wxCommandEvent& event);
    void OnActivity(clCommandEvent& event);
    void OnProjectChanged(clCommandEvent& event);
    /// The keyboard shortcuts changed: show the new one in the tooltip of the side bar button
    void OnShortcutsUpdated(clCommandEvent& event);

    void ShowAgentTerminal(const AgentDescription& agent, const wxString& workingDirectory = wxEmptyString);
    /// Ask the user which agent to launch. The suggested agent (the last one launched, or the first one installed) is
    /// selected.
    /// Offer to open a project folder when nothing is open. False: there is still no project
    bool OpenProject();
    void ShowAgentsDialog();
    /// The page of the running agent in the main book, or nullptr if it is not running
    AgentHostPage* FindPage(const AgentDescription& agent) const;
    void ShowRunSign();
    /// The button in the side bar is only there while AI is on
    void ShowSideBarButton();

    std::unique_ptr<AgentManager> m_manager;
    std::unique_ptr<AgentTools> m_tools;
    std::shared_ptr<std::function<void()>> m_showAgentsDialog;
    bool m_hasSideBarButton = false;
    std::vector<int> m_menuIds;
    std::shared_ptr<wxCustomStatusBarFieldText> m_runSign; ///< only while the AI may start programs
};
