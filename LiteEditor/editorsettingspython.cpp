#include "editorsettingspython.h"

#include "codelite_events.h"
#include "event_notifier.h"

#include <algorithm>
#include <array>

namespace
{
const std::array<wxString, 4> TYPE_CHECKING_MODES = {"off", "basic", "standard", "strict"};

template <typename T>
clPropertiesPage::Callback_t SaveTo(T* setting)
{
    return [setting]([[maybe_unused]] const wxString& label, const wxAny& value) { value.GetAs(setting); };
}
} // namespace

EditorSettingsPython::EditorSettingsPython(wxWindow* parent, OptionsConfigPtr options)
    : OptionsConfigPage(parent, options)
    , m_settings(PythonTools::Settings::Load())
    , m_savedSettings(m_settings)
{
    Build();
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &EditorSettingsPython::OnConfigChanged, this);
}

EditorSettingsPython::~EditorSettingsPython()
{
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &EditorSettingsPython::OnConfigChanged, this);
}

void EditorSettingsPython::Build()
{
    AddHeader(_("Python tools (basedpyright and ruff)"));
    AddPropertyButton(PythonTools::GetStatusText(),
                      PythonTools::IsInstalled() ? _("Update...") : _("Install..."),
                      [this](const wxString&, const wxAny&) { CallAfter(&EditorSettingsPython::OnInstall); });
    AddProperty(_("Use these tools for Python"), m_settings.enabled, SaveTo(&m_settings.enabled));

    wxArrayString modes;
    for (const auto& mode : {_("Off"), _("Basic"), _("Standard"), _("Strict")}) {
        modes.Add(mode);
    }
    const auto where = std::ranges::find(TYPE_CHECKING_MODES, m_settings.type_checking);
    const size_t selected = where == TYPE_CHECKING_MODES.end() ? 1 : where - TYPE_CHECKING_MODES.begin();
    AddProperty(_("Check types"), modes, selected, [this, modes](const wxString&, const wxAny& value) {
        wxString mode;
        const int index = value.GetAs(&mode) ? modes.Index(mode) : wxNOT_FOUND;
        if (index != wxNOT_FOUND) {
            m_settings.type_checking = TYPE_CHECKING_MODES[index];
        }
    });
    AddProperty(_("Show code style warnings"), m_settings.lint, SaveTo(&m_settings.lint));
    AddProperty(_("Python program (empty: find it, also in .venv folders)"),
                m_settings.interpreter,
                SaveTo(&m_settings.interpreter));

    AddHeader(_("Format"));
    AddProperty(_("Format Python files with ruff"), m_settings.format, SaveTo(&m_settings.format));
    AddProperty(_("Format when a file is saved"), m_settings.format_on_save, SaveTo(&m_settings.format_on_save));
    AddProperty(_("Longest line"), m_settings.line_length, SaveTo(&m_settings.line_length));
}

void EditorSettingsPython::OnInstall()
{
    if (!PythonTools::Install(wxGetTopLevelParent(this))) {
        return;
    }
    wxCommandEvent event{wxEVT_PYTHON_TOOLS_CHANGED};
    EventNotifier::Get()->QueueEvent(event.Clone());

    Clear();
    Begin();
    Build();
    Finalize();
}

void EditorSettingsPython::OnConfigChanged(wxCommandEvent& event)
{
    event.Skip();
    m_settings.line_length = std::clamp(m_settings.line_length, 40, 320); // ruff refuses more than 320
    if (m_settings == m_savedSettings) {
        return;
    }
    m_settings.Save();
    m_savedSettings = m_settings;

    wxCommandEvent changed_event{wxEVT_PYTHON_TOOLS_CHANGED};
    EventNotifier::Get()->QueueEvent(changed_event.Clone());
}
