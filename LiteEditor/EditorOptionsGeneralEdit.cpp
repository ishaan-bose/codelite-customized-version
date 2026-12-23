#include "EditorOptionsGeneralEdit.h"

#include "editor_config.h"
#include "globals.h"
#include "optionsconfig.h"

EditorOptionsGeneralEdit::EditorOptionsGeneralEdit(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    AddHeader(_("Edit"));
    AddProperty(_("Smart curly brackets"),
                m_options->GetAutoAddMatchedCurlyBraces(),
                UPDATE_BOOL_CB(SetAutoAddMatchedCurlyBraces));
    Describe(_("Typing { also adds }."), _("braces auto close"));
    AddProperty(_("Smart square brackets and parentheses"),
                m_options->GetAutoAddMatchedNormalBraces(),
                UPDATE_BOOL_CB(SetAutoAddMatchedNormalBraces));
    Describe(_("Typing ( or [ also adds the closing one."), _("auto close"));
    AddProperty(
        _("Auto complete closing bracket and parentheses"), m_options->IsSmartParen(), UPDATE_BOOL_CB(SetSmartParen));
    Describe(_("Typing ) or ] moves over one that is already there."), _("auto close skip"));
    AddProperty(
        _("Smart quotes"), m_options->GetAutoCompleteDoubleQuotes(), UPDATE_BOOL_CB(SetAutoCompleteDoubleQuotes));
    Describe(_("Typing a quote also adds the closing one."), _("auto close string"));
    AddProperty(_("Copying empty selection copies caret line"),
                m_options->GetCopyLineEmptySelection(),
                UPDATE_BOOL_CB(SetCopyLineEmptySelection));
    Describe(_("Ctrl+C without a selection copies the whole line."), _("clipboard"));
    AddProperty(
        _("Disable semicolon shift"), m_options->GetDisableSemicolonShift(), UPDATE_BOOL_CB(SetDisableSemicolonShift));
    Describe(_("When off, typing ; before a closing ) puts it behind the )."));

    AddHeader(_("Typing in Selection"));
    AddProperty(
        _("Wrap with quotes"), m_options->IsWrapSelectionWithQuotes(), UPDATE_BOOL_CB(SetWrapSelectionWithQuotes));
    Describe(_("Typing a quote puts quotes around the selected text."), _("surround"));
    AddProperty(
        _("Wrap with brackets"), m_options->IsWrapSelectionBrackets(), UPDATE_BOOL_CB(SetWrapSelectionBrackets));
    Describe(_("Typing a bracket puts brackets around the selected text."), _("surround"));

    AddHeader(_("Other"));
    AddProperty(
        _("Enable zoom with mouse scroll"), m_options->IsMouseZoomEnabled(), UPDATE_BOOL_CB(SetMouseZoomEnabled));
    Describe(_("Ctrl + mouse wheel changes the size of the code."), _("wheel font size"));
    AddProperty(_("Indent line comments"), m_options->GetIndentedComments(), UPDATE_BOOL_CB(SetIndentedComments));
    Describe(_("Put // at the start of the text, not at the start of the line."));
}
