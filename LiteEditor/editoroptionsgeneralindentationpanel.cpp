//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : editoroptionsgeneralindentationpanel.cpp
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

#include "editoroptionsgeneralindentationpanel.h"

#include "cl_config.h"
#include "globals.h"

EditorOptionsGeneralIndentationPanel::EditorOptionsGeneralIndentationPanel(clPropertiesPage* page,
                                                                           OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    AddHeader(_("Indentation settings"));
    AddProperty(
        _("Disable Smart Indentation"), m_options->GetDisableSmartIndent(), UPDATE_BOOL_CB(SetDisableSmartIndent));
    Describe(_("When on, a new line is not indented for you."), _("auto indent"));
    AddProperty(_("Use tabs"), m_options->GetIndentUsesTabs(), UPDATE_BOOL_CB(SetIndentUsesTabs));
    Describe(_("Indent with tabs and not with spaces."), _("spaces"));
    AddProperty(_("Columns per indentation level"), m_options->GetIndentWidth(), UPDATE_INT_CB(SetIndentWidth));
    Describe(_("How many columns one press of the Tab key adds."), _("indent size spaces"));
    SetRange(0, 16); // 0: the same as the width of a tab
    AddProperty(_("Tab width"), m_options->GetTabWidth(), UPDATE_INT_CB(SetTabWidth));
    Describe(_("How wide a tab character is shown."), _("indent size"));
    SetRange(1, 16);

    AddHeader(_("Project style"));
    AddProperty(_("Use the .clang-format file"),
                clConfig::Get().Read(kConfigUseClangFormatFile, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigUseClangFormatFile));
    Describe(_("When a project has this file, its indentation is used and not the values above."), _("project style"));
}
