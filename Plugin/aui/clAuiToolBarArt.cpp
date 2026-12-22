//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// copyright            : (C) 2014 Eran Ifrah
// file name            : cl_aui_tb_are.cpp
//
// -------------------------------------------------------------------------
// A
//              _____           _      _     _ _
//             /  __ \         | |    | |   (_) |
//             | /  \/ ___   __| | ___| |    _| |_ ___
//             | |    / _ \ / _  |/ _ \ |   | | __/ _ )
//             | \__/\ (_) | (_| |  __/ |___| | ||  __/
//              \____/\___/ \__,_|\___\_____/_|\__\___|
//
//                                                  F i l e
//
//    This program is free software; you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation; either version 2 of the License, or
//    (at your option) any later version.
//
//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////

#include "clAuiToolBarArt.h"

#include "Theme/clTheme.hpp"
#include "clSystemSettings.h"
#include "codelite_events.h"
#include "drawingutils.h"
#include "editor_config.h"
#include "event_notifier.h"

#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/settings.h>

namespace
{
/// Draw the flat background of a tool that is pressed, switched on or under the mouse. Returns the tool without that
/// state: wxWidgets draws only the icon and the text
wxAuiToolBarItem DrawToolBackground(wxDC& dc, const wxAuiToolBarItem& item, const wxRect& rect)
{
    constexpr int ACTIVE = wxAUI_BUTTON_STATE_PRESSED | wxAUI_BUTTON_STATE_CHECKED;
    wxAuiToolBarItem flat = item;
    const int state = item.GetState();
    if ((state & wxAUI_BUTTON_STATE_DISABLED) == 0) {
        const bool active = (state & ACTIVE) != 0;
        if (active || (state & wxAUI_BUTTON_STATE_HOVER) != 0 || item.IsSticky()) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(clTheme::Get(active ? clThemeColour::kPressedBg : clThemeColour::kHoverBg));
            dc.DrawRoundedRectangle(rect, clTheme::Get(clThemeSize::kRadius));
        }
    }
    flat.SetState(state & ~(ACTIVE | wxAUI_BUTTON_STATE_HOVER));
    flat.SetSticky(false);
    return flat;
}
} // namespace

clAuiToolBarArt::clAuiToolBarArt()
{
    EventNotifier::Get()->Bind(wxEVT_CL_THEME_CHANGED, &clAuiToolBarArt::OnThemeChanged, this);
}

clAuiToolBarArt::~clAuiToolBarArt()
{
    EventNotifier::Get()->Unbind(wxEVT_CL_THEME_CHANGED, &clAuiToolBarArt::OnThemeChanged, this);
}

void clAuiToolBarArt::DrawPlainBackground(wxDC& dc, wxWindow* wnd, const wxRect& rect)
{
    wxUnusedVar(wnd);
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(clTheme::Get(clThemeColour::kPanelBg));
    dc.DrawRectangle(rect);
}

void clAuiToolBarArt::DrawBackground(wxDC& dc, wxWindow* wnd, const wxRect& rect)
{
    DrawPlainBackground(dc, wnd, rect);
}

void clAuiToolBarArt::DrawButton(wxDC& dc, wxWindow* wnd, const wxAuiToolBarItem& item, const wxRect& rect)
{
    wxAuiDefaultToolBarArt::DrawButton(dc, wnd, DrawToolBackground(dc, item, rect), rect);
}

void clAuiToolBarArt::DrawDropDownButton(wxDC& dc, wxWindow* wnd, const wxAuiToolBarItem& item, const wxRect& rect)
{
    wxAuiDefaultToolBarArt::DrawDropDownButton(dc, wnd, DrawToolBackground(dc, item, rect), rect);
}

void clAuiToolBarArt::OnThemeChanged(wxCommandEvent& event)
{
    event.Skip();
    UpdateColoursFromSystem();
}

void clAuiToolBarArt::DrawGripper(wxDC& dc, wxWindow* wnd, const wxRect& rect)
{
    wxAuiDefaultToolBarArt::DrawGripper(dc, wnd, rect);
}

/*static*/ void clAuiToolBarArt::SetBitMap(wxAuiToolBarItem& item, const wxBitmap& bitmap)
{
    size_t brightness = DrawingUtils::IsThemeDark() ? 0 : 255;
    // ConvertToDisabled() keeps the size and the scale factor of `bitmap`. Do not rescale the result to a fixed size:
    // that drops the scale factor and gives a low resolution image on high DPI displays.
    wxBitmap disabledBitmap = bitmap.ConvertToDisabled(brightness);
    disabledBitmap.SetScaleFactor(bitmap.GetScaleFactor());
    item.SetBitmap(bitmap);
    item.SetDisabledBitmap(disabledBitmap);
}

void clAuiToolBarArt::AddTool(wxAuiToolBar* toolbar,
                              int toolId,
                              const wxString& label,
                              const wxBitmap& bitmap,
                              const wxString& shortHelpString,
                              wxItemKind item_kind)
{
    size_t brightness = DrawingUtils::IsThemeDark() ? 0 : 255;
    // ConvertToDisabled() keeps the size and the scale factor of `bitmap`. Do not rescale the result to a fixed size:
    // that drops the scale factor and gives a low resolution image on high DPI displays.
    wxBitmap disabled_bmp = bitmap.ConvertToDisabled(brightness);
    disabled_bmp.SetScaleFactor(bitmap.GetScaleFactor());
    wxString help_string = shortHelpString.empty() ? label : shortHelpString;
    auto real_kind = item_kind;
    if (item_kind == wxITEM_DROPDOWN) {
        real_kind = wxITEM_NORMAL;
    }
    toolbar->AddTool(toolId, label, bitmap, disabled_bmp, real_kind, help_string, help_string, nullptr);
    if (item_kind == wxITEM_DROPDOWN) {
        toolbar->SetToolDropDown(toolId, true);
    }
}

void clAuiToolBarArt::Finalise(wxAuiToolBar* toolbar) { wxUnusedVar(toolbar); }
