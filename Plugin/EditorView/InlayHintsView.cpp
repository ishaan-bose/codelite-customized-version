#include "InlayHintsView.hpp"

#include "InlayHintsText.hpp"
#include "clSTCHelper.hpp"
#include "cl_config.h"
#include "drawingutils.h"
#include "lexer_configuration.h"

#include <map>
#include <unordered_map>

namespace
{
struct EditorHints {
    std::map<int, wxString> lines;
    /// The hints are only valid for this text
    int document_length = 0;
};

/// The last hints of each editor. An entry is removed when its editor is destroyed
std::unordered_map<wxStyledTextCtrl*, EditorHints> s_hints;

void OnEditorDestroyed(wxWindowDestroyEvent& event)
{
    event.Skip();
    // Only compared, never used as a pointer. The event is also sent for the child windows
    std::erase_if(s_hints, [&event](const auto& entry) { return entry.first == event.GetEventObject(); });
}

void Draw(wxStyledTextCtrl* ctrl, const std::map<int, wxString>& lines)
{
    const wxColour bg_colour = ctrl->StyleGetBackground(wxSTC_STYLE_DEFAULT);
    ctrl->StyleSetFont(ANNOTATION_STYLE_INLAY_HINT, ctrl->StyleGetFont(wxSTC_STYLE_DEFAULT));
    ctrl->StyleSetItalic(ANNOTATION_STYLE_INLAY_HINT, true);
    ctrl->StyleSetBackground(ANNOTATION_STYLE_INLAY_HINT, bg_colour);
    ctrl->StyleSetForeground(ANNOTATION_STYLE_INLAY_HINT,
                             DrawingUtils::IsDark(bg_colour) ? wxColour(125, 130, 140) : wxColour(125, 125, 135));

    for (int line = 0; line < ctrl->GetLineCount(); ++line) {
        const wxString old_text = ctrl->EOLAnnotationGetText(line);
        // The debugger shows the values of the variables in the same place: they are more important
        if (!old_text.empty() && ctrl->EOLAnnotationGetStyle(line) != ANNOTATION_STYLE_INLAY_HINT) {
            continue;
        }
        auto iter = lines.find(line);
        const wxString new_text = iter == lines.end() ? wxString{} : iter->second;
        if (new_text != old_text) {
            ctrl->EOLAnnotationSetText(line, new_text);
        }
        if (!new_text.empty()) {
            ctrl->EOLAnnotationSetStyle(line, ANNOTATION_STYLE_INLAY_HINT);
        }
    }
    if (!lines.empty()) {
        ctrl->EOLAnnotationSetVisible(wxSTC_EOLANNOTATION_STANDARD);
    }
}
} // namespace

namespace InlayHintsView
{
bool IsEnabled() { return clConfig::Get().Read(kConfigInlayHints, true); }
void SetEnabled(bool b) { clConfig::Get().Write(kConfigInlayHints, b); }

void Show(wxStyledTextCtrl* ctrl, const std::vector<LSP::InlayHint>& hints)
{
    std::map<int, std::vector<InlayHintsText::Hint>> hints_per_line;
    for (const LSP::InlayHint& hint : hints) {
        const int pos = clSTCHelper::PositionFromLSP(ctrl, hint.GetPosition());
        const int line = ctrl->LineFromPosition(pos);
        hints_per_line[line].push_back({
            .offset = static_cast<size_t>(pos - ctrl->PositionFromLine(line)),
            .label = hint.GetLabel().ToStdString(wxConvUTF8),
            .kind = hint.IsType() ? InlayHintsText::Hint::Kind::Type : InlayHintsText::Hint::Kind::Parameter,
        });
    }

    std::map<int, wxString> lines;
    for (auto& [line, line_hints] : hints_per_line) {
        std::ranges::stable_sort(line_hints, {}, &InlayHintsText::Hint::offset);
        const std::string text = InlayHintsText::GetLineText(ctrl->GetLine(line).ToStdString(wxConvUTF8), line_hints);
        if (!text.empty()) {
            lines[line] = "    " + wxString::FromUTF8(text);
        }
    }

    if (!s_hints.contains(ctrl)) {
        ctrl->Bind(wxEVT_DESTROY, &OnEditorDestroyed);
    }
    EditorHints& entry = s_hints[ctrl];
    entry.lines = std::move(lines);
    entry.document_length = ctrl->GetLength();
    Draw(ctrl, entry.lines);
}

void Clear(wxStyledTextCtrl* ctrl)
{
    auto iter = s_hints.find(ctrl);
    if (iter != s_hints.end() && !iter->second.lines.empty()) {
        iter->second.lines.clear();
        Draw(ctrl, {});
    }
}

void Redraw(wxStyledTextCtrl* ctrl)
{
    auto iter = s_hints.find(ctrl);
    if (iter != s_hints.end() && iter->second.document_length == ctrl->GetLength()) {
        Draw(ctrl, iter->second.lines);
    }
}
} // namespace InlayHintsView
