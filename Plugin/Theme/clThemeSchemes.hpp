#pragma once

#include "Theme/clTheme.hpp"

#include <array>
#include <optional>
#include <vector>

/// What a colour scheme is made of. Only the first three colours are needed: the others are computed when they are not
/// set. The names are the names of the editor themes (Runtime/lexers/lexers.json)
struct clThemeScheme {
    wxString name;
    wxColour editor_bg;
    wxColour text;
    wxColour accent;
    wxColour panel_bg;
    wxColour border;
    wxColour selection;
    bool high_contrast = false;

    bool IsDark() const;
};

using clThemePalette = std::array<wxColour, static_cast<size_t>(clThemeColour::kCount)>;

namespace clThemeSchemes
{
/// The schemes that CodeLite knows, with colours chosen by hand
const std::vector<clThemeScheme>& GetBuiltin();
std::optional<clThemeScheme> FindBuiltin(const wxString& name);
clThemePalette MakePalette(const clThemeScheme& scheme);
} // namespace clThemeSchemes

/// The part that talks to the native controls (GTK and Windows). On macOS it does almost nothing
namespace clThemeNative
{
bool IsSupported();
/// Remember the settings of the desktop. Call this before the first Apply()
void Initialise();
/// Is the desktop dark?
bool IsDesktopDark();
/// The font of the native controls. GTK and macOS: the one of the system, which already follows the settings
wxFont GetUIFont();
/// `palette`: the colours, or nullptr for the colours of the desktop
void Apply(const clThemePalette* palette, bool dark, const clThemeSettings& settings);
} // namespace clThemeNative

/// The desktop changed between dark and light
wxDECLARE_EVENT(wxEVT_DESKTOP_COLOURS_CHANGED, wxCommandEvent);
