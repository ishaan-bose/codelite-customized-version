//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : breakpointmgr.h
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

#include "cl_editor.h"
#include "debugger.h"
#include "sessionmanager.h"

#include <list>
#include <set>
#include <vector>
#include <wx/arrstr.h>
#include <wx/string.h>

#define FIRST_INTERNAL_ID 10000

class BreakptMgr : public wxEvtHandler
{
    clDebuggerBreakpoint::Vec_t m_bps;                    // The vector of breakpoints
    clDebuggerBreakpoint::Vec_t m_pendingBreakpointsList; // These are any breakpoints that the debugger won't (yet)
                                                          // accept (often because they're in a plugin)

    int NextInternalID; // Used to give each bp a unique internal ID. Start at 10k to avoid confusion with gdb's IDs

    bool m_expectingControl;

protected:
    // Delete all breakpoint markers for this file, then re-mark with the currently-correct marker
    void DoRefreshFileBreakpoints(clEditor* editor);
    void DoProvideBestBP_Type(clEditor* editor,
                              const std::vector<clDebuggerBreakpoint>&
                                  li); // Tells the editor which is the most appropriate bp marker to show

    // Delete all line-type breakpoint markers in all editors
    // Done before refreshing after a delete, lest it was the last bp in a file
    void DeleteAllBreakpointMarkers();

    /**
     * Return the index of the bp with the passed id, in the vector that will normally be m_bps
     */
    int FindBreakpointById(double id, const std::vector<clDebuggerBreakpoint>& li);

    /**
     * Can gdb accept this alteration, or will be bp have to be replaced?
     */
    bool CanThisBreakpointBeUpdated(const clDebuggerBreakpoint& bp1, const clDebuggerBreakpoint& bp2) const;

    /**
     * Sets bp.bp_type to the value most appropriate to its contents
     */
    void SetBestBPType(clDebuggerBreakpoint& bp);

    /**
     * Ignore this bp
     */
    bool SetBPIgnoreCount(double bid, int ignorecount);

    /**
     * Enable or Disable this breakpoint
     */
    bool SetBPEnabledState(double bid, bool enable);

    /**
     * Set this breakpoint's condition to that in bp.condition
     */
    bool SetBPConditon(const clDebuggerBreakpoint& bp);

    /**
     * Set this breakpoint's command-list to that in bp.commandlist
     */
    bool SetBPCommands(const clDebuggerBreakpoint& bp);

    /// Add `new_bp` in this location, or replace the breakpoint that is already there. Updates the debugger as well
    void AddOrReplaceBreakpoint(const wxString& file, int lineno, const clDebuggerBreakpoint& new_bp);

    /// Replace a breakpoint of the running debugger
    void ReplaceInDebugger(const clDebuggerBreakpoint& old_bp, const clDebuggerBreakpoint& new_bp);

    /**
     * Clear the list of breakpoints
     */
    void Clear() { m_bps.clear(); }

    bool IsDuplicate(const clDebuggerBreakpoint& bp, const std::vector<clDebuggerBreakpoint>& bpList);

    void DoRemoveDuplicateBreakpoints();
    void OnWorkspaceClosed(wxCommandEvent& event);
    void OnPathMoved(clFileSystemEvent& event);

    /// Ask the user for the new ignore count. Return false when nothing was changed
    bool AskIgnoreCount(clDebuggerBreakpoint& bp);

    /// Let the user change the breakpoint in the "Properties" dialog. Return false when nothing was changed
    bool ShowProperties(clDebuggerBreakpoint& bp);

public:
    void SetExpectingControl(bool expectingControl) { this->m_expectingControl = expectingControl; }
    bool GetExpectingControl() const { return m_expectingControl; }
    BreakptMgr();
    ~BreakptMgr() override;

    /**
     * @brief refresh the breakpoints marker for a given editor
     * @param editor
     */
    void RefreshBreakpointsForEditor(clEditor* editor);

    /**
     * Refresh all line-type breakpoint markers in all editors
     */
    void RefreshBreakpointMarkers();

    /**
     * @brief add list of breakpoints to the stored breakpoints list
     * @param bps
     */
    void SetBreakpoints(const std::vector<clDebuggerBreakpoint>& bps);

    /**
     * @brief Store list of breakpoints in the pending-breakpoints list
     * @param bps
     */
    void SetPendingBreakpoints(const std::vector<clDebuggerBreakpoint>& bps)
    {
        m_pendingBreakpointsList.clear();
        m_pendingBreakpointsList = bps;
    }

    /**
     * @brief Returns true if there are pending breakpoints
     */
    bool PendingBreakpointsExist() { return !m_pendingBreakpointsList.empty(); }

    /**
     * Send again to the debugger any breakpoints that weren't accepted by the debugger the first time
     *  (e.g. because they're inside a plugin)
     */
    void ApplyPendingBreakpoints();

    /**
     * @brief delete all stored breakpoints related to file. this method should does not update the
     * debugger, so it must be called *before* starting the debugger
     * @param fileName
     */
    void DeleteAllBreakpointsByFileName(const wxString& fileName);

    /**
     * Add a breakpoint to the current debugger at the given line-number/file
     * Depending on the parameters, a temporary/ignored/conditional/commandlist bp can be created
     */
    bool AddBreakpointByLineno(const wxString& file,
                               int lineno,
                               const wxString& conditions = "",
                               bool is_temp = false,
                               bool is_disabled = false);

    /**
     * Add a breakpoint using the 'Properties' dialog
     * Depending on the parameters, a temporary/ignored/conditional/commandlist bp can be created
     */
    void AddBreakpoint();

    /**
     * Add a break point to the current debugger
     * all breakpoints will be passed to the debugger
     * once started
     */
    bool AddBreakpoint(const clDebuggerBreakpoint& bp);

    /**
     * Delete break point by id
     */
    bool DelBreakpoint(double id);

    /**
     * Delete break point by file and line
     */
    bool DelBreakpointByLineno(const wxString& file, const int lineno);

    /**
     * @brief ask for the message of a logpoint. Adds the logpoint, or changes the breakpoint of this line
     * @return false when nothing was changed
     */
    bool EditLogMessageByLineno(const wxString& file, int lineno);

    /**
     * @brief ask for the hit count: stop only from the Nth hit on. Adds a breakpoint, or changes the breakpoint of this
     * line
     * @return false when nothing was changed
     */
    bool EditHitCountByLineno(const wxString& file, int lineno);

    /**
     * @brief the program was started again by the same debugger: start to count from 0
     */
    void ResetHitCounts();

    /**
     * @brief delete all breakpoints from a given memort address
     * @param address the memory address
     * @return number of breakpoints removed
     */
    int DelBreakpointByAddress(const wxString& address);

    /**
     * @brief add breakpoint by memory address.
     * @param address the memory address
     * @return true of success, false otherwise
     */
    bool AddBreakpointByAddress(const wxString& address);
    /**
     * @brief return list of allmemory breakpoints
     */
    clDebuggerBreakpoint::Vec_t GetAllMemoryBreakpoints();

    /**
     * Summon the BreakptProperties dialog for a bp
     */
    void EditBreakpointByLineno(const wxString& file, const int lineno);

    /**
     * Set a breakpoint's ignore count
     */
    bool IgnoreByLineno(const wxString& file, const int lineno);

    /**
     * return list of breakpoints
     */
    clDebuggerBreakpoint::Vec_t GetBreakpoints();

    /**
     * When a breakpoint is added, the debugger_id it returns finally arrives here
     * Update the breakpoint with it
     */
    void SetBreakpointDebuggerID(const int internal_id, const int debugger_id);

    /**
     * @brief return the breakpoint for a given file/line
     */
    clDebuggerBreakpoint& GetBreakpoint(const wxString& fileName, const int lineno);
    const clDebuggerBreakpoint& GetBreakpoint(const wxString& fileName, const int lineno) const;

    /**
     * During a debug session the breakpoints can belong to a plugin (see clBreakpointEvents.hpp). Return true when this
     * is the case: `bp` is then the breakpoint of this line, and bp.IsNull() is true when there is none
     */
    static bool GetPluginBreakpoint(const wxString& file, int lineno, clDebuggerBreakpoint& bp);

    /**
     * Give the breakpoint of this line to the plugin. bp.IsNull(): delete it. Return false when the breakpoints do not
     * belong to a plugin
     */
    static bool SetPluginBreakpoint(const wxString& file, int lineno, const clDebuggerBreakpoint& bp);

    /**
     * Returns a string containing details of any breakpoints on this line
     */
    void GetTooltip(const wxString& fileName, int lineno, wxString& tip, wxString& title);

    /**
     * Update the m_bps with what the debugger really contains
     * from vector of breakpoints acquired from -break-list
     */
    void OnReconcileBreakpoints(clDebugEvent& event);

    /**
     * Clears the debugger_ids of all breakpoints.
     * Called when the debugger has stopped, so they're  no longer valid
     */
    void DebuggerStopped();

    /**
     * Enable/Disable all breakpoints. Only used while the debugger is running
     */
    void SetAllBreakpointsEnabledState(bool enabled);

    /**
     * UpdateUI for SetAllBreakpointsEnabledState
     */
    bool AreThereEnabledBreakpoints(bool enabled = true);

    /**
     * UpdateUI for SetAllBreakpointsEnabledState, disabled version
     */
    bool AreThereDisabledBreakpoints() { return AreThereEnabledBreakpoints(false); }

    /**
     * remove all breakpoints
     */
    void DelAllBreakpoints();

    /**
     * The 'edit a breakpoint' dialog
     */
    void EditBreakpoint(int index, bool& bpExist);

    /**
     * If the debugger is running but can't interact, pause it.
     * Return true if a pause was done, to flag that a restart is needed
     */
    bool PauseDebuggerIfNeeded();

    /**
     * Notification from the debugger that breakpoint id was just hit
     */
    void BreakpointHit(double id);

    /**
     * Move a breakpoint to another line, and keep its properties (condition, hit count etc.)
     */
    bool MoveBreakpoint(const wxString& file, int from_line, int to_line);

    /**
     * Get a unique id for a breakpoint, to use when the debugger isn't running
     */
    int GetNextID() { return ++NextInternalID; }

    /**
     * Save session
     */
    void SaveSession(SessionEntry& session);

    /**
     * \brief all the breakpoints of the user, also when the plugin of a debugger has them during a debug session
     */
    clDebuggerBreakpoint::Vec_t GetUserBreakpoints() const;

    /**
     * Load session
     */
    void LoadSession(const SessionEntry& session);
};
