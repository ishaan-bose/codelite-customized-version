//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2014 Eran Ifrah
// file name            : editorsettingsdockingwidows.cpp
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

#include "editorsettingsdockingwidows.h"

#include "imanager.h"

EditorSettingsDockingWindows::EditorSettingsDockingWindows(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    AddHeader(_("Switching tabs"));

    AddProperty(_("Mouse scroll switches tabs"),
                m_options->IsMouseScrollSwitchTabs(),
                UPDATE_BOOL_CB(SetMouseScrollSwitchTabs));
    Describe(_("Turn the mouse wheel over the tabs to go to the next one."), _("wheel"));
    AddProperty(_("Use preview tabs"), m_options->IsPreviewTabs(), UPDATE_BOOL_CB(SetPreviewTabs));
    Describe(_("One click in a file list shows the file in a tab that the next file replaces."), _("temporary keep"));
    AddProperty(_("Open files with"),
                std::vector<wxString>{_("Single click"), _("Double click")},
                m_options->IsOpenFilesWithSingleClick() ? _("Single click") : _("Double click"),
                [this](const wxString&, const wxAny& value) {
                    wxString str_value;
                    if (value.GetAs(&str_value)) {
                        m_options->SetOpenFilesWithSingleClick(str_value == _("Single click"));
                    }
                });
    Describe(_("How to open a file from the file lists in the side bar."), _("explorer mouse"));
#if !MAINBOOK_AUIBOOK
    AddProperty(_("Sort tab file list"),
                m_options->IsSortTabsDropdownAlphabetically(),
                UPDATE_BOOL_CB(SetSortTabsDropdownAlphabetically));
    Describe(_("Sort the list of open files by name."));
#endif

    AddProperty(_("Use Ctrl+TAB to switch tabs"), m_options->IsCtrlTabEnabled(), UPDATE_BOOL_CB(SetCtrlTabEnabled));
    Describe(_("Shows a list of the open files."), _("keyboard"));
#ifndef __WXGTK__
    AddProperty(
        _("Hide main tab bar"), clConfig::Get().Read("HideTabBar", false), UPDATE_CLCONFIG_BOOL_CB("HideTabBar"));
#endif
    AddHeader(_("Find in files"));
    AddProperty(_("Don't automatically fold search results"),
                m_options->GetDontAutoFoldResults(),
                UPDATE_BOOL_CB(SetDontAutoFoldResults));
    Describe(_("Show the results of all files at once."), _("find in files"));
    AddProperty(_("When searching, don't override search string with current selection"),
                m_options->GetDontOverrideSearchStringWithSelection(),
                UPDATE_BOOL_CB(SetDontOverrideSearchStringWithSelection));
    Describe(_("Keep the last search text, also when some text is selected."), _("find"));
    MoveToAdditional();
    AddHeader(_("Find next/Find previous"));
    AddProperty(_("Find next/Find previous actions override search string with current selection (like Find next at "
                  "caret/prev at caret)"),
                m_options->GetFindNextOrPreviousUseSelection(),
                UPDATE_BOOL_CB(SetFindNextOrPreviousUseSelection));
    Describe(_("Find Next searches for the selected text, and not for the last search text."), _("find f3"));
    MoveToAdditional();

    AddHeader(_("Bottom panel"));
    AddProperty(_("Hide the bottom panel when I click in the code"),
                m_options->GetHideOutputPaneOnUserClick(),
                UPDATE_BOOL_CB(SetHideOutputPaneOnUserClick));
    Describe(_("More room for the code. Off: it stays open until you close it."), _("output pane auto hide"));
    AddHeader(_("Bottom panel: keep it open when it shows"));
    AddProperty(_("Build"), m_options->GetHideOutputPaneNotIfBuild(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfBuild));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(
        _("Search results"), m_options->GetHideOutputPaneNotIfSearch(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfSearch));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(_("Replace results"),
                m_options->GetHideOutputPaneNotIfReplace(),
                UPDATE_BOOL_CB(SetHideOutputPaneNotIfReplace));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(_("References"),
                m_options->GetHideOutputPaneNotIfReferences(),
                UPDATE_BOOL_CB(SetHideOutputPaneNotIfReferences));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(_("Output"), m_options->GetHideOutputPaneNotIfOutput(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfOutput));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(_("Debugger"), m_options->GetHideOutputPaneNotIfDebug(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfDebug));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(_("Log"), m_options->GetHideOutputPaneNotIfTrace(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfTrace));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(_("Subversion"), m_options->GetHideOutputPaneNotIfSvn(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfSvn));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(
        _("CppCheck"), m_options->GetHideOutputPaneNotIfCppCheck(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfCppCheck));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(_("CScope"), m_options->GetHideOutputPaneNotIfCscope(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfCscope));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(_("Git"), m_options->GetHideOutputPaneNotIfGit(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfGit));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
    AddProperty(
        _("MemCheck"), m_options->GetHideOutputPaneNotIfMemCheck(), UPDATE_BOOL_CB(SetHideOutputPaneNotIfMemCheck));
    Describe(wxEmptyString, _("auto hide exception"));
    MoveToAdditional();
}
