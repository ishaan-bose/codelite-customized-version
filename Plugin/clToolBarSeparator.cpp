#include "clToolBarSeparator.h"

#include "Theme/clTheme.hpp"

clToolBarSeparator::clToolBarSeparator(clToolBarGeneric* parent)
    : clToolBarButtonBase(parent, wxID_SEPARATOR, INVALID_BITMAP_ID, "", kDisabled | kSeparator)
{
}

wxSize clToolBarSeparator::CalculateSize(wxDC& dc) const
{
    return wxSize(m_toolbar->GetXSpacer() + 1 + m_toolbar->GetXSpacer(), -1);
}

void clToolBarSeparator::Render(wxDC& dc, const wxRect& rect)
{
    // FillMenuBarBgColour(dc, rect);
    wxCoord xx = rect.GetX();
    xx += m_toolbar->GetXSpacer();

    dc.SetPen(clTheme::Get(clThemeColour::kBorder));
    dc.DrawLine(xx, rect.GetY() + 2, xx, rect.GetY() + rect.GetHeight() - 2);
}
