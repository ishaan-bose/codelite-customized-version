#include "GitChangePopup.hpp"

#include "ColoursAndFontsManager.h"
#include "lexer_configuration.h"

#include <algorithm>
#include <wx/button.h>
#include <wx/filename.h>
#include <wx/panel.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace
{
constexpr int kMaxLines = 14;

wxString GetTitle(const LineDiff::Hunk& hunk)
{
    switch (hunk.GetKind()) {
    case LineDiff::Hunk::Kind::kAdded:
        return wxString::Format(_("Added lines: %d"), hunk.count);
    case LineDiff::Hunk::Kind::kDeleted:
        return wxString::Format(_("Deleted lines: %d"), hunk.base_count);
    default:
        return wxString::Format(_("Modified lines: %d. The old text:"), hunk.count);
    }
}
} // namespace

GitChangePopup::GitChangePopup(wxStyledTextCtrl* editor,
                               const wxString& path,
                               const LineDiff::Hunk& hunk,
                               const wxString& old_text,
                               int hunk_index,
                               int hunk_count)
    : wxPopupTransientWindow(editor, wxBORDER_SIMPLE | wxPU_CONTAINS_CONTROLS)
    , m_hunkIndex(hunk_index)
    , m_oldText(old_text)
{
    auto* panel = new wxPanel(this);
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    panel->SetSizer(sizer);

    wxString title = GetTitle(hunk);
    title << "   " << wxString::Format(_("(change %d of %d)"), hunk_index + 1, hunk_count);
    sizer->Add(new wxStaticText(panel, wxID_ANY, title), wxSizerFlags().Border(wxALL, FromDIP(5)));

    if (hunk.base_count > 0) {
        auto* text = new wxStyledTextCtrl(panel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        auto lexer = ColoursAndFontsManager::Get().GetLexerForFile(wxFileName(path).GetFullName());
        if (lexer) {
            lexer->Apply(text, true);
        }
        for (int i = 0; i < text->GetMarginCount(); ++i) {
            text->SetMarginWidth(i, 0);
        }
        text->SetTabWidth(editor->GetTabWidth());
        text->SetZoom(editor->GetZoom());
        text->SetText(old_text);
        text->SetReadOnly(true);
        text->SetCaretStyle(wxSTC_CARETSTYLE_INVISIBLE);
        text->SetScrollWidth(1);
        text->SetScrollWidthTracking(true);
        text->SetUseVerticalScrollBar(hunk.base_count > kMaxLines);

        const int lines = std::min(hunk.base_count, kMaxLines);
        // One more line for the horizontal scrollbar
        const int height = (lines + 1) * text->TextHeight(0);
        const int width = std::max(FromDIP(400), editor->GetClientSize().GetWidth() * 2 / 3);
        text->SetMinSize(wxSize(width, height));
        sizer->Add(text, wxSizerFlags(1).Expand());
    }

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    auto add_button = [&](wxWindowID id, const wxString& label, bool enabled = true) {
        auto* button = new wxButton(panel, id, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
        button->Enable(enabled);
        buttons->Add(button, wxSizerFlags().Border(wxRIGHT, FromDIP(5)));
    };
    add_button(wxID_UNDO, _("Revert"));
    add_button(wxID_COPY, _("Copy old text"), hunk.base_count > 0);
    add_button(wxID_BACKWARD, _("Previous"), hunk_count > 1);
    add_button(wxID_FORWARD, _("Next"), hunk_count > 1);
    sizer->Add(buttons, wxSizerFlags().Border(wxALL, FromDIP(5)));

    // The popup is not in the sizer of its parent: give it the size of its content
    auto* popup_sizer = new wxBoxSizer(wxVERTICAL);
    popup_sizer->Add(panel, wxSizerFlags(1).Expand());
    SetSizerAndFit(popup_sizer);

    // The keyboard focus stays in the editor on GTK
    Bind(wxEVT_CHAR_HOOK, &GitChangePopup::OnKey, this);
    editor->Bind(wxEVT_KEY_DOWN, &GitChangePopup::OnKey, this);
    editor->Bind(wxEVT_STC_MODIFIED, &GitChangePopup::OnEditorModified, this);
}

void GitChangePopup::OnKey(wxKeyEvent& event)
{
    if (event.GetKeyCode() == WXK_ESCAPE && IsShown()) {
        DismissAndNotify();
    } else {
        event.Skip();
    }
}

void GitChangePopup::OnEditorModified(wxStyledTextEvent& event)
{
    event.Skip();
    // The change may not be there any more
    if ((event.GetModificationType() & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT)) && IsShown()) {
        DismissAndNotify();
    }
}

void GitChangePopup::OnDismiss()
{
    // The user clicked outside. A button that was clicked is still handling its event
    CallAfter([this]() { Destroy(); });
}
