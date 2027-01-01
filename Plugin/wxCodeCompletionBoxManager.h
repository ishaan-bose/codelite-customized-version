//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// Copyright            : (C) 2015 Eran Ifrah
// File name            : wxCodeCompletionBoxManager.h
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

#include "LSP/LSPEvent.h"
#include "codelite_exports.h"
#include "wxCodeCompletionBox.h"

#include <unordered_set>
#include <wx/event.h>

class wxStyledTextCtrl;
class WXDLLIMPEXP_SDK wxCodeCompletionBoxManager : public wxEvtHandler
{
    friend class wxCodeCompletionBox;

protected:
    wxCodeCompletionBox* m_box;
    wxStyledTextCtrl* m_stc;

protected:
    void DestroyCurrent();
    void InsertSelection(wxCodeCompletionBoxEntry::Ptr_t match, bool userTriggered);
    void InsertSelectionTemplateFunction(const wxString& selection);
    /// Insert an entry of a language server
    void ReplaceWordAtEveryCaret(wxStyledTextCtrl* ctrl,
                                 const wxString& text,
                                 int caret_offset,
                                 const std::unordered_set<wxChar>& allowed_delims);
    void InsertLSPSelection(wxStyledTextCtrl* ctrl, const wxCodeCompletionBoxEntry& entry);

    // Handle the current editor events
    void OnStcModified(wxStyledTextEvent& event);
    void OnStcCharAdded(wxStyledTextEvent& event);
    /// The edits of an entry that was already inserted arrived
    void OnLateEdits(LSPEvent& event);

    struct LateEdits {
        wxWeakRef<wxStyledTextCtrl> ctrl;
        wxString label;
        wxString text_before; // the text above the inserted entry
    };
    LateEdits m_lateEdits;
    void OnStcKeyDown(wxKeyEvent& event);
    void OnStcLeftDown(wxMouseEvent& event);
    void OnDismissBox(wxCommandEvent& event);
    void OnAppActivate(wxActivateEvent& event);
    void OnStcKillFocus(wxFocusEvent& event);

    /// Can the box be shown now? Destroys it if the user is in another window
    bool CanShowBox();
    /// Give the focus back to `ctrl`, but only if the list or its help window took it
    static void RestoreFocus(wxStyledTextCtrl* ctrl);

    void DoShowCCBoxTags(const TagEntryPtrVector_t& tags);
    void DoShowCCBoxLSPItems(const LSP::CompletionItem::Vec_t& items);
    void DoShowCCBoxEntries(const wxCodeCompletionBoxEntry::Vec_t& entries);
    void DoConnectStcEventHandlers(wxStyledTextCtrl* ctrl);

public:
    static wxCodeCompletionBoxManager& Get();

    wxCodeCompletionBoxManager();
    ~wxCodeCompletionBoxManager() override;

    /**
     * @brief uninitialize all event handlers and destroy the CC box manager
     */
    static void Free();

    /**
     * @brief destroy the current CC box
     */
    void DestroyCCBox();

    /**
     * @brief show the completion box
     * @param ctrl the wxSTC control requesting the completion box
     * @param entries list of entries to display
     * @param flags code completion box options. See wxCodeCompletionBox::eOptions
     * for possible values
     * @param eventObject all events fired by the cc box will have eventObject
     * as the event object (wxEvent::GetEventObject())
     */
    void ShowCompletionBox(wxStyledTextCtrl* ctrl,
                           const wxCodeCompletionBoxEntry::Vec_t& entries,
                           size_t flags,
                           int startPos,
                           wxEvtHandler* eventObject = nullptr,
                           const wxSize& control_size = wxDefaultSize);
    /**
     * @brief show the completion box
     * @param ctrl the wxSTC control requesting the completion box
     * @param entries list of entries to display
     * @param bitmaps alternative bitmap list to use
     * @param flags code completion box options. See wxCodeCompletionBox::eOptions
     * for possible values
     * @param eventObject all events fired by the cc box will have eventObject
     * as the event object (wxEvent::GetEventObject())
     */
    void ShowCompletionBox(wxStyledTextCtrl* ctrl,
                           const wxCodeCompletionBoxEntry::Vec_t& entries,
                           const wxCodeCompletionBox::BmpVec_t& bitmaps,
                           size_t flags,
                           int startPos,
                           wxEvtHandler* eventObject = nullptr,
                           const wxSize& control_size = wxDefaultSize);

    /**
     * @brief show the completion box
     * @param ctrl the wxSTC control requesting the completion box
     * @param tags list of entries to display
     * @param flags code completion box options. See wxCodeCompletionBox::eOptions
     * for possible values
     * @param eventObject all events fired by the cc box will have eventObject
     * as the event object (wxEvent::GetEventObject())
     */
    void ShowCompletionBox(wxStyledTextCtrl* ctrl,
                           const TagEntryPtrVector_t& tags,
                           size_t flags,
                           int startPos,
                           wxEvtHandler* eventObject = nullptr,
                           const wxSize& control_size = wxDefaultSize);

    /**
     * @brief show the completion box. Language Server Protocol version
     */
    void ShowCompletionBox(wxStyledTextCtrl* ctrl,
                           const LSP::CompletionItem::Vec_t& completions,
                           size_t flags = 0,
                           int startPos = wxNOT_FOUND,
                           wxEvtHandler* eventObject = nullptr,
                           const wxSize& control_size = wxDefaultSize);

    /**
     * @brief is the user in another window than `ctrl` and the completion box?
     */
    bool IsFocusElsewhere(const wxWindow* ctrl) const;

    /**
     * @brief do we have a completion box shown?
     */
    bool IsShown() const { return m_box != nullptr; }

    /**
     * @brief return the code completion box
     */
    wxCodeCompletionBox* GetCCWindow() { return m_box; }
};
