#include "clSizeTag.hpp"

#include "Theme/clTheme.hpp"
#include "drawingutils.h"

#include <wx/intl.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace
{
constexpr double kNormal = 10; // MB
constexpr double kBig = 100;
constexpr double kHeavy = 500;
} // namespace

wxWindow* clSizeTag::Create(wxWindow* parent, double mb, bool is_unknown)
{
    // "Orange" is not a colour of the schemes: it is between their yellow and red
    const auto get_orange = [] {
        const wxColour yellow = clTheme::Get(clThemeColour::kWarning);
        const wxColour red = clTheme::Get(clThemeColour::kError);
        return wxColour(
            (yellow.Red() + red.Red()) / 2, (yellow.Green() + red.Green()) / 2, (yellow.Blue() + red.Blue()) / 2);
    };

    wxString text;
    wxColour colour;
    if (mb >= kHeavy) {
        text = _("Heavy download"); // also when more comes on top
        colour = clTheme::Get(clThemeColour::kError);
    } else if (is_unknown) {
        text = _("Size unknown");
        colour = clTheme::Get(clThemeColour::kDimText);
    } else if (mb >= kBig) {
        text = _("Big");
        colour = get_orange();
    } else if (mb >= kNormal) {
        text = _("Normal");
        colour = clTheme::Get(clThemeColour::kInfo);
    } else {
        text = mb > 0 ? _("Lightweight") : _("Nothing to download");
        colour = clTheme::Get(clThemeColour::kSuccess);
    }

    auto* tag = new wxPanel(parent);
    tag->SetName("SizeTag");
    tag->SetBackgroundColour(colour);
    auto* label = new wxStaticText(tag, wxID_ANY, text);
    label->SetFont(label->GetFont().Bold());
    label->SetForegroundColour(DrawingUtils::IsDark(colour) ? *wxWHITE : *wxBLACK);
    tag->SetSizer(new wxBoxSizer(wxHORIZONTAL));
    tag->GetSizer()->Add(label, wxSizerFlags().Border(wxLEFT | wxRIGHT, clTheme::Get(clThemeSize::kPadding)));
    tag->SetToolTip(
        _("How much is downloaded, with everything that is still missing on this computer. Lightweight: less "
          "than 10 MB, Normal: up to 100 MB, Big: up to 500 MB, Heavy download: more"));
    label->SetToolTip(tag->GetToolTipText());
    return tag;
}
