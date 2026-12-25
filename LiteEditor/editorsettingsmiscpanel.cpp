//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : editorsettingsmiscpanel.cpp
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

#include "editorsettingsmiscpanel.h"

#include "cl_config.h"
#include "file_logger.h"
#include "frame.h"
#include "manager.h"
#include "webupdatethread.h"

#include <wx/msgdlg.h>

EditorSettingsMiscPanel::EditorSettingsMiscPanel(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    AddHeader(_("Web"));
    AddProperty(_("Web search URL"), m_options->GetWebSearchPrefix(), UPDATE_TEXT_CB(SetWebSearchPrefix));
    Describe(_("The start of the address for Edit > Search Selection on the Web."), _("google internet"));
    MoveToAdditional();
    if (WebUpdateJob::IsAvailable()) {
        AddHeader(_("Updates"));
        AddProperty(_("Check for new version on startup"),
                    clConfig::Get().Read(kConfigCheckForNewVersion, true),
                    UPDATE_CLCONFIG_BOOL_CB(kConfigCheckForNewVersion));
        Describe(wxEmptyString, _("update"));
        AddProperty(_("Only prompt for stable releases"),
                    clConfig::Get().Read("PromptForNewReleaseOnly", false),
                    UPDATE_CLCONFIG_BOOL_CB("PromptForNewReleaseOnly"));
        Describe(_("No messages about test versions."), _("update beta"));
    }

    AddHeader(_("Launch"));
    AddProperty(_("Clear output before launch"),
                clConfig::Get().Read(kConfigClearOutputOnLaunch, false),
                UPDATE_CLCONFIG_BOOL_CB(kConfigClearOutputOnLaunch));
    Describe(_("Empty the Output tab before a program starts."), _("run"));
    AddProperty(_("Switch to output on launch"),
                clConfig::Get().Read(kConfigShowOutputOnLaunch, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigShowOutputOnLaunch));
    Describe(_("Show the Output tab when a program starts."), _("run"));

    AddHeader(_("Log"));

    std::vector<wxString> log_levels = {
        FileLogger::GetVerbosityAsString(FileLogger::System),
        FileLogger::GetVerbosityAsString(FileLogger::Error),
        FileLogger::GetVerbosityAsString(FileLogger::Warning),
        FileLogger::GetVerbosityAsString(FileLogger::Info),
        FileLogger::GetVerbosityAsString(FileLogger::Dbg),
        FileLogger::GetVerbosityAsString(FileLogger::Trace),
    };

    int cur_log = clConfig::Get().Read(kConfigLogVerbosity, FileLogger::Error);

    AddProperty(_("Log file verbosity"),
                log_levels,
                FileLogger::GetVerbosityAsString(cur_log),
                [](const wxString&, const wxAny& value) {
                    wxString str;
                    if (value.GetAs(&str)) {
                        clConfig::Get().Write(kConfigLogVerbosity, FileLogger::GetVerbosityAsNumber(str));
                        FileLogger::SetGlobalLogVerbosity(FileLogger::GetVerbosityAsNumber(str));
                    }
                });
    Describe(_("How much CodeLite writes to its own log file."), _("debug trace"));
    MoveToAdditional();
#ifdef __WXGTK__
    AddProperty(_("Redirect stdout/stderr to file"),
                clConfig::Get().Read(kConfigRedirectLogOutput, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigRedirectLogOutput));
    Describe(_("Messages of CodeLite go to a file and not to the terminal it was started from. Works after a restart."),
             _("log"));
    MoveToAdditional();
#endif

    AddHeader(_("History"));
    AddPropertyButton(
        _("Forget recent workspaces and files"), _("Clear ") + wxT("\u232B"), [](const wxString&, const wxAny& value) {
            wxUnusedVar(value);
            ManagerST::Get()->ClearWorkspaceHistory();
            clMainFrame::Get()->GetMainBook()->ClearFileHistory();
            wxMessageBox(_("Success!"));
        });
    Describe(_("Empties the lists of recent files and workspaces."), _("history recent"));

    AddPropertyButton(
        _("Reset annoying dialogs answers"), _("Clear ") + wxT("\u232B"), [](const wxString&, const wxAny& value) {
            wxUnusedVar(value);
            clConfig::Get().ClearAnnoyingDlgAnswers();
            wxMessageBox(_("Success!"));
        });
    Describe(_("Ask again the questions that you answered with \"Do not show again\"."), _("warnings"));
}
