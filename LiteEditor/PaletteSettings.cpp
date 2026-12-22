#include "PaletteSettings.hpp"

#include "codelite_events.h"
#include "event_notifier.h"
#include "frame.h"
#include "options_dlg2.h"

PaletteSettings::PaletteSettings()
{
    EventNotifier::Get()->Bind(wxEVT_GOTO_ANYTHING_SHOWING, &PaletteSettings::OnPaletteShowing, this);
    EventNotifier::Get()->Bind(wxEVT_GOTO_ANYTHING_SELECTED, &PaletteSettings::OnPaletteSelected, this);
}

PaletteSettings::~PaletteSettings()
{
    EventNotifier::Get()->Unbind(wxEVT_GOTO_ANYTHING_SHOWING, &PaletteSettings::OnPaletteShowing, this);
    EventNotifier::Get()->Unbind(wxEVT_GOTO_ANYTHING_SELECTED, &PaletteSettings::OnPaletteSelected, this);
}

void PaletteSettings::LoadOptions()
{
    // The names of the options are only in the window. They do not change, so make it once, and do not show it
    if (!m_options.empty()) {
        return;
    }
    const PreferencesDialog dialog(clMainFrame::Get());
    for (const auto& [page, label] : dialog.GetOptionNames()) {
        wxString text;
        text << _("Settings") << " > " << page << " > " << label;
        m_options.insert({text, {page, label}});
    }
}

void PaletteSettings::OnPaletteShowing(clGotoEvent& event)
{
    event.Skip();
    LoadOptions();
    for (const auto& [text, _unused] : m_options) {
        event.GetEntries().push_back(clGotoEntry(text, wxEmptyString, wxID_ANY));
    }
}

void PaletteSettings::OnPaletteSelected(clGotoEvent& event)
{
    event.Skip();
    const auto iter = m_options.find(event.GetEntry().GetDesc());
    if (iter != m_options.end()) {
        const Option option = iter->second;
        // Not inside this event: the palette is still open
        clMainFrame::Get()->CallAfter([option]() { clMainFrame::Get()->ShowSettings(option.page, option.label); });
    }
}
