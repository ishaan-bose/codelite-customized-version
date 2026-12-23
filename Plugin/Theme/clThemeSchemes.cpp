#include "Theme/clThemeSchemes.hpp"

#include "drawingutils.h"

#include <algorithm>
#include <cmath>

namespace
{
clThemeScheme Make(const char* name,
                   const char* editor_bg,
                   const char* text,
                   const char* accent,
                   const char* panel_bg = nullptr,
                   const char* border = nullptr,
                   const char* selection = nullptr,
                   bool high_contrast = false)
{
    const auto colour = [](const char* value) { return value ? wxColour(value) : wxColour(); };
    return {name,
            colour(editor_bg),
            colour(text),
            colour(accent),
            colour(panel_bg),
            colour(border),
            colour(selection),
            high_contrast};
}

/// Relative luminance (WCAG)
double Luminance(const wxColour& colour)
{
    const auto channel = [](unsigned char value) {
        const double c = value / 255.0;
        return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(colour.Red()) + 0.7152 * channel(colour.Green()) + 0.0722 * channel(colour.Blue());
}

double Contrast(const wxColour& a, const wxColour& b)
{
    const double la = Luminance(a);
    const double lb = Luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

/// Move `colour` towards black or white until its contrast with `background` is at least `wanted`
wxColour EnsureContrast(const wxColour& colour, const wxColour& background, double wanted)
{
    const wxColour target = Contrast(*wxWHITE, background) >= Contrast(*wxBLACK, background) ? *wxWHITE : *wxBLACK;
    for (int percent = 0; percent < 100; percent += 10) {
        const wxColour candidate = clTheme::Blend(colour, target, percent);
        if (Contrast(candidate, background) >= wanted) {
            return candidate;
        }
    }
    return target;
}
} // namespace

bool clThemeScheme::IsDark() const { return DrawingUtils::IsDark(editor_bg); }

const std::vector<clThemeScheme>& clThemeSchemes::GetBuiltin()
{
    static const std::vector<clThemeScheme> schemes = {
        // Schemes added for the whole program
        Make("VS Code Dark", "#1F1F1F", "#CCCCCC", "#0078D4", "#181818", "#2B2B2B", "#04395E"),
        Make("VS Code Light", "#FFFFFF", "#3B3B3B", "#005FB8", "#F8F8F8", "#E5E5E5", "#CCE4F7"),
        Make("Monokai", "#272822", "#F8F8F2", "#66D9EF", "#1E1F1C", "#3B3C35", "#4B4C43"),
        Make("Nord", "#2E3440", "#D8DEE9", "#88C0D0", "#2B303B", "#3B4252", "#434C5E"),
        Make("Catppuccin Mocha", "#1E1E2E", "#CDD6F4", "#CBA6F7", "#181825", "#313244", "#45475A"),
        Make("Catppuccin Latte", "#EFF1F5", "#4C4F69", "#8839EF", "#E6E9EF", "#CCD0DA", "#CDC5EA"),
        Make("High Contrast Dark", "#000000", "#FFFFFF", "#6FC3DF", "#000000", "#6FC3DF", "#24536A", true),
        Make("High Contrast Light", "#FFFFFF", "#1A1A1A", "#0F4A85", "#FFFFFF", "#0F4A85", "#B9D4EE", true),

        // The schemes that were only for the editor
        Make("Atom One-Dark", "#282C34", "#ABB2BF", "#61AFEF", "#21252B", "#181A1F", "#2C4563"),
        Make("One Dark Pro", "#282C34", "#ABB2BF", "#61AFEF", "#21252B", "#181A1F", "#2C4563"),
        Make("Atom One Light", "#FFFFFF", "#383A42", "#4078F2", "#F4F4F5", "#DBDBDC"),
        Make("Alacritty: dracula", "#282A36", "#F8F8F2", "#BD93F9", "#21222C", "#191A21", "#44475A"),
        Make("Intellij Dracula", "#2B2B2B", "#BBBBBB", "#4A88C7", "#3C3F41", "#282828", "#2F5377"),
        Make("Gruvbox", "#383838", "#EBDBB2", "#D79921", "#2E2E2E", "#4A4742"),
        Make("Gruvbox Material Dark", "#292828", "#D4BE98", "#D8A657", "#212121", "#3A3735"),
        Make("Github-Gruvbox-Theme", "#22272E", "#ADBAC7", "#539BF5", "#1C2128", "#373E47"),
        Make("Tokyo Night", "#24283B", "#A9B1D6", "#7AA2F7", "#1F2335", "#15182A", "#343C5C"),
        Make("Tokyo Light", "#FAF1DC", "#343B58", "#34548A", "#F0E6CF", "#DACFB5"),
        Make("Solarized+", "#002B36", "#93A1A1", "#268BD2", "#00212B", "#0C3C48", "#0B4A66"),
        Make("Solarized Light (Alternate)", "#FDF6E3", "#586E75", "#268BD2", "#EEE8D5", "#DDD6C1"),
        Make("Tomorrow Night", "#1D1F21", "#C5C8C6", "#81A2BE", nullptr, nullptr),
        Make("Sublime Text 2", "#272822", "#CFBFAD", "#A6E22E"),
        Make("Tango Dark", "#2E3434", "#EEEEEC", "#729FCF"),
        Make("Xcode inspired", "#FFFFFF", "#262626", "#0A84FF"),
        Make("Classic Eclipse", "#FFFFFF", "#333333", "#7F0055"),
        Make("Dark Flash Builder", "#3F3F3F", "#DDDDCC", "#DFC47D"),
        Make("Emacsen", "#234059", "#B4C0C4", "#678CB1"),
        Make("Clasic Emacs", "#2F4F4F", "#F5DEB3", "#87CEFA"),
        Make("Gedit Original Oblivion", "#2E3436", "#D3D7CF", "#EDD400"),
        Make("BlueHippo", "#FFFFFF", "#262626", "#1E90FF"),
        Make("My vim dark", "#000000", "#C0C0C0", "#5F87D7"),
        Make("Oblivion", "#1E1E1E", "#D8D8D8", "#79ABFF"),
        Make("RecognEyes", "#101020", "#D0D0D0", "#00D0D0"),
        Make("Retta-light", "#2A2A2A", "#F8E1AA", "#E79E3C"),
        Make("Roboticket", "#F5F5F5", "#585858", "#295F94"),
        Make("Vim Desert", "#262626", "#E4E4E4", "#F0E68C"),
        Make("Vim Jellybeans Port", "#151515", "#D8D8D8", "#8197BF"),
        Make("Darkside", "#222324", "#BABABA", "#F08D24"),
        Make("Darkside-contrast", "#000000", "#BABABA", "#F08D24"),
        Make("Darkside-light", "#E0E0E0", "#222324", "#C1721D"),
        Make("Earthsong", "#36312C", "#EBD1B7", "#DB784D"),
        Make("Earthsong-contrast", "#12100F", "#EBD1B7", "#DB784D"),
        Make("Earthsong-light", "#FFFFFF", "#4D463E", "#DB784D"),
        Make("Legacy", "#212933", "#AEC2E0", "#748AA6"),
        Make("Legacy-contrast", "#080A0C", "#AEC2E0", "#748AA6"),
        Make("Legacy-light", "#FFFFFF", "#444444", "#748AA6"),
        Make("Alacritty: alabaster", "#F7F7F7", "#434343", "#325CC0"),
        Make("Alacritty: Mariana", "#343D46", "#D8DEE9", "#6699CC"),
        Make("Alacritty: ubuntu", "#300A24", "#EEEEEC", "#E95420"),
    };
    return schemes;
}

std::optional<clThemeScheme> clThemeSchemes::FindBuiltin(const wxString& name)
{
    const auto& schemes = GetBuiltin();
    const auto where = std::ranges::find_if(
        schemes, [&name](const clThemeScheme& scheme) { return scheme.name.IsSameAs(name, false); });
    return where == schemes.end() ? std::nullopt : std::make_optional(*where);
}

clThemePalette clThemeSchemes::MakePalette(const clThemeScheme& scheme)
{
    clThemePalette palette;
    const auto set = [&palette](
                         clThemeColour id, const wxColour& colour) { palette[static_cast<size_t>(id)] = colour; };
    const auto mix = [](const wxColour& under, const wxColour& over, int percent) {
        return clTheme::Blend(under, over, percent);
    };

    const bool dark = scheme.IsDark();
    const bool strong = scheme.high_contrast;
    const wxColour editor = scheme.editor_bg;
    const wxColour panel = scheme.panel_bg.IsOk() ? scheme.panel_bg : mix(editor, *wxBLACK, dark ? 18 : 3);
    const wxColour text = EnsureContrast(scheme.text, panel, 7.0);
    const wxColour accent = scheme.accent;
    const wxColour accent_text = Contrast(*wxWHITE, accent) >= 3.0 ? *wxWHITE : wxColour("#101010");
    const wxColour border = scheme.border.IsOk() ? scheme.border : mix(panel, text, 14);
    const wxColour selection = scheme.selection.IsOk() ? scheme.selection : mix(panel, accent, dark ? 32 : 22);

    set(clThemeColour::kPanelBg, panel);
    set(clThemeColour::kBarBg, panel);
    set(clThemeColour::kEditorBg, editor);
    set(clThemeColour::kInputBg, dark && !strong ? mix(editor, text, 9) : editor);
    set(clThemeColour::kPopupBg, dark && !strong ? mix(editor, text, 3) : editor);
    set(clThemeColour::kText, text);
    set(clThemeColour::kDimText, strong ? text : EnsureContrast(mix(panel, text, 65), panel, 4.5));
    set(clThemeColour::kDisabledText, mix(panel, text, 45));
    set(clThemeColour::kIcon, mix(panel, text, strong ? 100 : 85));
    set(clThemeColour::kBorder, border);
    set(clThemeColour::kInputBorder, strong ? border : mix(panel, text, dark ? 20 : 24));
    set(clThemeColour::kAccent, accent);
    set(clThemeColour::kAccentHover, mix(accent, dark ? *wxWHITE : *wxBLACK, 12));
    set(clThemeColour::kAccentText, accent_text);
    set(clThemeColour::kButtonBg, strong ? panel : mix(panel, text, dark ? 13 : 7));
    set(clThemeColour::kButtonHoverBg, mix(panel, text, dark ? 20 : 13));
    set(clThemeColour::kHoverBg, mix(panel, text, strong ? 18 : 8));
    set(clThemeColour::kPressedBg, mix(panel, text, strong ? 26 : 16));
    set(clThemeColour::kSelectionBg, selection);
    set(clThemeColour::kSelectionText, EnsureContrast(text, selection, 7.0));
    set(clThemeColour::kSelectionDimBg, mix(panel, text, 14));
    set(clThemeColour::kMatchBg, mix(panel, wxColour(dark ? "#EA9D34" : "#F6B94D"), dark ? 45 : 60));
    set(clThemeColour::kLink, EnsureContrast(accent, panel, 4.5));
    set(clThemeColour::kError, wxColour(dark ? "#F14C4C" : "#CD3131"));
    set(clThemeColour::kWarning, wxColour(dark ? "#CCA700" : "#BF8803"));
    set(clThemeColour::kSuccess, wxColour(dark ? "#73C991" : "#388A34"));
    set(clThemeColour::kInfo, wxColour(dark ? "#3794FF" : "#1A85FF"));
    return palette;
}

wxColour clTheme::Readable(const wxColour& colour, const wxColour& background)
{
    return EnsureContrast(colour, background, 4.5);
}
