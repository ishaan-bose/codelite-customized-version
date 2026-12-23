//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2014 Eran Ifrah
// file name            : editorsettingscaret.cpp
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

#include "editorsettingscaret.h"

EditorSettingsCaret::EditorSettingsCaret(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    AddHeader(_("Caret and scrolling"));
    AddProperty(_("Caret blink period"), m_options->GetCaretBlinkPeriod(), UPDATE_INT_CB(SetCaretBlinkPeriod));
    Describe(_("In milliseconds. 0: the caret does not blink."), _("cursor"));
    SetRange(0, 5000);
    MoveToAdditional();
    AddProperty(_("Caret width"), m_options->GetCaretWidth(), UPDATE_INT_CB(SetCaretWidth));
    Describe(_("In pixels."), _("cursor"));
    SetRange(1, 10);
    MoveToAdditional();
    AddProperty(_("Use block caret"),
                m_options->HasOption(OptionsConfig::Opt_UseBlockCaret),
                UPDATE_OPTION_CB(Opt_UseBlockCaret));
    Describe(_("A block and not a thin line."), _("cursor"));
    MoveToAdditional();
    AddProperty(_("Allow caret to scroll beyond end of file"),
                m_options->GetScrollBeyondLastLine(),
                UPDATE_BOOL_CB(SetScrollBeyondLastLine));
    Describe(_("The last line can be scrolled up to the top."), _("cursor"));

    AddProperty(_("Allow caret to be placed beyond the end of line"),
                m_options->HasOption(OptionsConfig::Opt_AllowCaretAfterEndOfLine),
                UPDATE_OPTION_CB(Opt_AllowCaretAfterEndOfLine));
    Describe(_("You can click and type to the right of the end of a line."), _("cursor virtual space"));

    AddProperty(_("Caret jumps between word segments"),
                m_options->GetCaretUseCamelCase(),
                UPDATE_BOOL_CB(SetCaretUseCamelCase));
    Describe(_("Ctrl+Left and Ctrl+Right stop inside names such as myLongName."), _("cursor camel case"));

    AddProperty(_("Auto-adjust horizontal scrollbar width"),
                m_options->GetAutoAdjustHScrollBarWidth(),
                UPDATE_BOOL_CB(SetAutoAdjustHScrollBarWidth));
    Describe(_("The scroll bar is only as long as the longest line needs."));
}
