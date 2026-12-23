#include "EditorOptionsGeneralGuidesPanel.h"

#include "cl_config.h"
#include "optionsconfig.h"

EditorOptionsGeneralGuidesPanel::EditorOptionsGeneralGuidesPanel(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    AddHeader(_("Line numbers"));
    AddProperty(_("Display line numbers"), m_options->GetDisplayLineNumbers(), UPDATE_BOOL_CB(SetDisplayLineNumbers));
    AddProperty(_("Highlight current line number"),
                m_options->IsLineNumberHighlightCurrent(),
                UPDATE_BOOL_CB(SetLineNumberHighlightCurrent));
    AddProperty(
        _("Use relative line numbers"), m_options->GetRelativeLineNumbers(), UPDATE_BOOL_CB(SetRelativeLineNumbers));
    Describe(_("Shows how far each line is from the caret."), _("vim"));

    AddHeader(_("What to highlight?"));
    AddProperty(_("Indentation lines"),
                m_options->GetShowIndentationGuidelines(),
                UPDATE_BOOL_CB(SetShowIndentationGuidelines));
    Describe(_("Thin vertical lines that show the depth of a block."), _("indent guides"));
    AddProperty(
        _("Matching braces"), m_options->GetHighlightMatchedBraces(), UPDATE_BOOL_CB(SetHighlightMatchedBraces));
    Describe(_("Mark the partner of the bracket next to the caret."), _("brackets"));
    AddProperty(_("Modified lines"), m_options->IsTrackChanges(), UPDATE_BOOL_CB(SetTrackChanges));
    Describe(_("Mark the lines that you changed since the file was opened."), _("track changes"));
    AddProperty(_("Bracket pairs, a colour for each level"),
                clConfig::Get().Read(kConfigBracketPairColours, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigBracketPairColours));
    Describe(_("Brackets that belong together have the same colour."), _("rainbow"));
    AddProperty(_("Git changes in the margin"),
                clConfig::Get().Read(kConfigGitChangeMarkers, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigGitChangeMarkers));
    Describe(_("Mark added, changed and deleted lines next to the line numbers."), _("gutter diff"));

    AddHeader(_("Inlay hints"));
    AddProperty(_("Parameter names and types"),
                clConfig::Get().Read(kConfigInlayHints, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigInlayHints));
    Describe(_("Small grey notes inside the code, for example the name of each argument."), _("inlay hints"));

    AddHeader(_("Sticky scroll"));
    AddProperty(_("Keep the current function and blocks at the top"),
                clConfig::Get().Read(kConfigStickyScroll, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigStickyScroll));
    Describe(_("While you scroll, the start of the function stays visible."), _("sticky scroll"));

    AddHeader(_("Caret line"));
    AddProperty(_("Highlight caret line"), m_options->GetHighlightCaretLine(), UPDATE_BOOL_CB(SetHighlightCaretLine));
    Describe(_("Mark the line that you are typing in."), _("current line"));
#if wxCHECK_VERSION(3, 3, 0)
    AddProperty(_("Highlight with colour"),
                m_options->IsHighlightCaretLineWithColour(),
                UPDATE_BOOL_CB(SetHighlightCaretLineWithColour));
    Describe(_("Fill the line with the colour below, and not only a frame around it."), _("current line"));
    MoveToAdditional();
#endif
    AddProperty(_("Background colour"), m_options->GetCaretLineColour(), UPDATE_COLOUR_CB(SetCaretLineColour));
    Describe(wxEmptyString, _("current line"));
    MoveToAdditional();

    AddHeader(_("Right margin indicator"));
    AddProperty(_("Show right margin indicator"),
                m_options->IsShowRightMarginIndicator(),
                UPDATE_BOOL_CB(SetShowRightMarginIndicator));
    Describe(_("A vertical line that shows where a line of code becomes too long."), _("ruler column"));
    MoveToAdditional();
    AddProperty(_("Indicator column"), m_options->GetRightMarginColumn(), UPDATE_INT_CB(SetRightMarginColumn));
    Describe(_("The column of that vertical line."), _("ruler"));
    SetRange(1, 1000);
    MoveToAdditional();

    AddHeader(_("Debugger line"));
    AddProperty(_("Highlight debugger line"),
                m_options->HasOption(OptionsConfig::Opt_Mark_Debugger_Line),
                UPDATE_OPTION_CB(Opt_Mark_Debugger_Line));
    Describe(_("Mark the line where the program is stopped."), _("debug"));
    AddProperty(_("Background colour"), m_options->GetDebuggerMarkerLine(), UPDATE_COLOUR_CB(SetDebuggerMarkerLine));
    Describe(wxEmptyString, _("current line"));
    MoveToAdditional();

    AddHeader(_("Whitespace"));
    {
        wxArrayString options;
        options.Add(_("Invisible"));
        options.Add(_("Visible always"));
        options.Add(_("Visible after indentation"));
        AddProperty(_("Indentation visibility"),
                    options,
                    m_options->GetShowWhitespaces(),
                    [this, options](const wxString& label, const wxAny& value) {
                        wxString value_str;
                        if (value.GetAs(&value_str)) {
                            size_t where = options.Index(value_str);
                            if (where != wxString::npos) {
                                m_options->SetShowWhitespaces(static_cast<int>(where));
                            }
                        }
                    });
        Describe(_("Show spaces and tabs as small marks."), _("whitespace spaces tabs"));
    }

    {
        const wxArrayString options = {"Default", "Mac (CR)", "Unix (LF)", "Windows (CRLF)"};
        AddProperty(_("EOL Style"), options, m_options->GetEolMode(), UPDATE_TEXT_CB(SetEolMode));
        Describe(_("The line ending of new files."), _("end of line crlf lf"));
        MoveToAdditional();
    }

    long line_spacing = clConfig::Get().Read("extra_line_spacing", 0);
    AddProperty(_("Line spacing"), line_spacing, [&](const wxString& label, const wxAny& value) {
        wxUnusedVar(label);
        long spacing;
        if (value.GetAs(&spacing)) {
            clConfig::Get().Write("extra_line_spacing", static_cast<int>(spacing));
        }
    });
    Describe(_("Extra pixels between two lines."), _("line height"));
    MoveToAdditional();
}
