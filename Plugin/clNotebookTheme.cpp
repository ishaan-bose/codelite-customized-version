#include "clNotebookTheme.h"

#include "Theme/clTheme.hpp"

#include <wx/gdicmn.h>
#include <wx/settings.h>

clNotebookTheme clNotebookTheme::GetTheme(clNotebookTheme::eNotebookTheme theme)
{
    wxUnusedVar(theme);
    clNotebookTheme notebookTheme;
    notebookTheme.m_penColour = clTheme::Get(clThemeColour::kBorder);
    notebookTheme.m_activeTabPenColour = clTheme::Get(clThemeColour::kBorder);
    notebookTheme.m_innerPenColour = clTheme::Get(clThemeColour::kPanelBg);
    notebookTheme.m_bgColour = clTheme::Get(clThemeColour::kBarBg);
    notebookTheme.m_activeTabTextColour = clTheme::Get(clThemeColour::kText);
    notebookTheme.m_tabTextColour = clTheme::Get(clThemeColour::kDimText);
    notebookTheme.m_tabBgColour = clTheme::Get(clThemeColour::kBarBg);
    notebookTheme.m_activeTabBgColour = clTheme::Get(clThemeColour::kPanelBg);
    return notebookTheme;
}
