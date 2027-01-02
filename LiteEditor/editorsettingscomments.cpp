//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2008 by Eran Ifrah
// file name            : editorsettingscomments.cpp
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

#include "editorsettingscomments.h"

#include "commentconfigdata.h"

EditorSettingsComments::EditorSettingsComments(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    EditorConfigST::Get()->ReadObject(wxT("CommentConfigData"), &m_data);

    AddHeader(_("Comments"));
    AddProperty(_("Hitting ENTER in C comment, adds `*`"),
                m_data.GetAddStarOnCComment(),
                [this](const wxString& label, const wxAny& value) mutable {
                    bool value_bool;
                    if (value.GetAs(&value_bool)) {
                        m_data.SetAddStarOnCComment(value_bool);
                        EditorConfigST::Get()->WriteObject(wxT("CommentConfigData"), &m_data);
                    }
                });
    Describe(wxEmptyString, _("new line"));

    AddProperty(_("Hitting ENTER in C++ comment, adds `//`"),
                m_data.GetContinueCppComment(),
                [this](const wxString& label, const wxAny& value) mutable {
                    bool value_bool;
                    if (value.GetAs(&value_bool)) {
                        m_data.SetContinueCppComment(value_bool);
                        EditorConfigST::Get()->WriteObject(wxT("CommentConfigData"), &m_data);
                    }
                });
    Describe(wxEmptyString, _("new line"));

    AddHeader(_("Code navigation"));
    const std::vector<wxString> nav_choices = {"Alt+Click", "Ctrl+Click", "Ctrl+Alt+Click"};
    bool use_alt = m_options->HasOption(OptionsConfig::Opt_NavKey_Alt);
    bool use_ctrl = m_options->HasOption(OptionsConfig::Opt_NavKey_Control);
    // No key at all means the default: Alt+Click
    size_t nav_sel = (use_alt && use_ctrl) ? 2 : (use_ctrl ? 1 : 0);
    AddProperty(_("Go to definition with"), nav_choices, nav_sel, [this](const wxString& label, const wxAny& value) {
        wxUnusedVar(label);
        wxString value_str;
        if (value.GetAs(&value_str)) {
            m_options->EnableOption(OptionsConfig::Opt_NavKey_Control, value_str.StartsWith("Ctrl"));
            m_options->EnableOption(OptionsConfig::Opt_NavKey_Alt, value_str.Contains("Alt"));
            // Legacy option, no longer used
            m_options->EnableOption(OptionsConfig::Opt_NavKey_Shift, false);
        }
    });
    Describe(_("Hold the key and click a name to go to the place where it is defined."), _("mouse jump"));

    AddHeader(_("Generated doc comments"));
    AddProperty(
        _("Class template"), m_data.GetClassPattern(), [this](const wxString& label, const wxAny& value) mutable {
            wxString value_str;
            if (value.GetAs(&value_str)) {
                m_data.SetClassPattern(value_str);
                EditorConfigST::Get()->WriteObject(wxT("CommentConfigData"), &m_data);
            }
        });
    Describe(_("The comment that is written above a class."), _("doxygen"));
    MoveToAdditional();

    AddProperty(
        _("Function template"), m_data.GetFunctionPattern(), [this](const wxString& label, const wxAny& value) mutable {
            wxString value_str;
            if (value.GetAs(&value_str)) {
                m_data.SetFunctionPattern(value_str);
                EditorConfigST::Get()->WriteObject(wxT("CommentConfigData"), &m_data);
            }
        });
    Describe(_("The comment that is written above a function."), _("doxygen"));
    MoveToAdditional();

    AddProperty(
        _("Auto generate on ENTER"), m_data.IsAutoInsert(), [this](const wxString& label, const wxAny& value) mutable {
            bool value_bool;
            if (value.GetAs(&value_bool)) {
                m_data.SetAutoInsert(value_bool);
                EditorConfigST::Get()->WriteObject(wxT("CommentConfigData"), &m_data);
            }
        });
    Describe(_("Type /** above a function and press Enter to get the comment."), _("doxygen"));
    MoveToAdditional();

    AddProperty(
        _("Use Qt style docs"), m_data.IsUseQtStyle(), [this](const wxString& label, const wxAny& value) mutable {
            bool value_bool;
            if (value.GetAs(&value_bool)) {
                m_data.SetUseQtStyle(value_bool);
                EditorConfigST::Get()->WriteObject(wxT("CommentConfigData"), &m_data);
            }
        });
    Describe(_("Start with /*! and not with /**."), _("doxygen"));
    MoveToAdditional();

    // These are applied when the dialog is saved (see LSP::Manager::OnEditorConfigChanged)
    AddHeader(_("Checks while you type"));
    AddProperty(_("Show unused code in grey"),
                clConfig::Get().Read(kConfigGreyUnusedCode, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigGreyUnusedCode));
    Describe(_("Names and includes that nothing uses."), _("gray dead"));
    AddProperty(_("C++: common mistakes"),
                clConfig::Get().Read(kConfigCheckCommonMistakes, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigCheckCommonMistakes));
    Describe(_("Warn about silly mistakes: a hidden variable, a missing break, swapped arguments and more."),
             _("shadow fallthrough lint"));
    AddProperty(_("Light bulb for fixes"),
                clConfig::Get().Read(kConfigShowLightBulbs, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigShowLightBulbs));
    Describe(_("Show a light bulb beside the line numbers where CodeLite can fix or change the code."),
             _("lightbulb code action quick fix intention"));
    AddProperty(_("Offer missing libraries"),
                clConfig::Get().Read(kConfigShowMissingLibraries, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigShowMissingLibraries));
    Describe(_("Show a bar above the code when a library is missing. Nothing is downloaded without a click."),
             _("include crate package bar"));
#ifdef __WXGTK__
    AddProperty(_("C++: missing includes"),
                clConfig::Get().Read(kConfigCheckMissingIncludes, false),
                UPDATE_CLCONFIG_BOOL_CB(kConfigCheckMissingIncludes));
    Describe(_("Warn when a file uses something without its own #include."), _("clangd"));
    MoveToAdditional();
    AddProperty(_("C++: more possible bugs"),
                clConfig::Get().Read(kConfigCheckBugs, false),
                UPDATE_CLCONFIG_BOOL_CB(kConfigCheckBugs));
    Describe(_("More warnings about code that is probably wrong."), _("clangd clang-tidy"));
    MoveToAdditional();
    AddProperty(_("C++: slow code"),
                clConfig::Get().Read(kConfigCheckPerformance, false),
                UPDATE_CLCONFIG_BOOL_CB(kConfigCheckPerformance));
    Describe(_("Warnings about needless copies and similar."), _("clangd clang-tidy performance"));
    MoveToAdditional();
    AddProperty(_("C++: modern C++ style"),
                clConfig::Get().Read(kConfigCheckModernize, false),
                UPDATE_CLCONFIG_BOOL_CB(kConfigCheckModernize));
    Describe(_("Tips to use newer C++ features."), _("clangd clang-tidy"));
    MoveToAdditional();
#endif
}
