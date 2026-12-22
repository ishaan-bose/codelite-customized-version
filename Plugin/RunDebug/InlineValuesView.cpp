#include "InlineValuesView.hpp"

#include "EditorView/InlayHintsView.hpp"
#include "cl_config.h"
#include "drawingutils.h"
#include "lexer_configuration.h"

#include <unordered_set>

namespace
{
const wxString CONFIG_INLINE_VALUES = "Debugger/InlineValues";
const wxString CONFIG_STEP_MY_CODE = "Debugger/StepMyCodeOnly";

/// The editors that show values. Only compared, never used as pointers
std::unordered_set<const wxStyledTextCtrl*> s_ctrls;
} // namespace

namespace InlineValuesView
{
bool IsEnabled() { return clConfig::Get().Read(CONFIG_INLINE_VALUES, true); }
void SetEnabled(bool b) { clConfig::Get().Write(CONFIG_INLINE_VALUES, b); }

bool IsStepMyCodeOnly() { return clConfig::Get().Read(CONFIG_STEP_MY_CODE, true); }
void SetStepMyCodeOnly(bool b) { clConfig::Get().Write(CONFIG_STEP_MY_CODE, b); }

void Show(IEditor* editor, int stop_line, const SourceScan::Variables_t& variables)
{
    if (!editor) {
        return;
    }

    wxStyledTextCtrl* ctrl = editor->GetCtrl();
    Clear(ctrl);
    if (!IsEnabled()) {
        return;
    }

    const auto lang = SourceScan::GetLanguage(editor->GetFileName().GetFullName().ToStdString(wxConvUTF8));
    const auto values =
        SourceScan::GetInlineValues(ctrl->GetText().ToStdString(wxConvUTF8), lang, stop_line, variables);
    if (values.empty()) {
        return;
    }

    const wxColour bg_colour = ctrl->StyleGetBackground(wxSTC_STYLE_DEFAULT);
    ctrl->StyleSetFont(ANNOTATION_STYLE_INLINE_VALUE, ctrl->StyleGetFont(wxSTC_STYLE_DEFAULT));
    ctrl->StyleSetItalic(ANNOTATION_STYLE_INLINE_VALUE, true);
    ctrl->StyleSetBackground(ANNOTATION_STYLE_INLINE_VALUE, bg_colour);
    ctrl->StyleSetForeground(ANNOTATION_STYLE_INLINE_VALUE,
                             DrawingUtils::IsDark(bg_colour) ? wxColour(150, 160, 120) : wxColour(110, 110, 60));
    for (const auto& [line, text] : values) {
        ctrl->EOLAnnotationSetText(line, "    " + wxString::FromUTF8(text));
        ctrl->EOLAnnotationSetStyle(line, ANNOTATION_STYLE_INLINE_VALUE);
    }
    ctrl->EOLAnnotationSetVisible(wxSTC_EOLANNOTATION_STANDARD);
    s_ctrls.insert(ctrl);
}

void Clear(wxStyledTextCtrl* ctrl)
{
    if (s_ctrls.erase(ctrl) == 0) {
        return;
    }
    // Remove only our own text: other features can use this kind of annotation too
    for (int line = 0; line < ctrl->GetLineCount(); ++line) {
        if (ctrl->EOLAnnotationGetStyle(line) == ANNOTATION_STYLE_INLINE_VALUE) {
            ctrl->EOLAnnotationSetText(line, wxEmptyString);
        }
    }
    // The values were shown in place of the inlay hints
    InlayHintsView::Redraw(ctrl);
}
} // namespace InlineValuesView
