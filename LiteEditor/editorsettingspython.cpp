#include "editorsettingspython.h"

#include "codelite_events.h"
#include "event_notifier.h"

#include <algorithm>
#include <array>

namespace
{
const std::array<wxString, 4> TYPE_CHECKING_MODES = {"off", "basic", "standard", "strict"};
constexpr int MIN_LINE_LENGTH = 40;
constexpr int MAX_LINE_LENGTH = 320; // ruff refuses more

template <typename T>
clPropertiesPage::Callback_t SaveTo(T* setting)
{
    return [setting]([[maybe_unused]] const wxString& label, const wxAny& value) { value.GetAs(setting); };
}
} // namespace

EditorSettingsPython::EditorSettingsPython(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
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
    AddPropertyButton(_("Python tools"), GetInstallText(), [this](const wxString&, const wxAny&) {
        CallAfter(&EditorSettingsPython::OnInstall);
    });
    Describe(GetStatusDescription(), _("python basedpyright ruff"));
    m_statusLine = GetPage()->GetLastLine();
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
    Describe(_("How strict the checks of the types are."), _("python pyright"));
    AddProperty(_("Show code style warnings"), m_settings.lint, SaveTo(&m_settings.lint));
    Describe(wxEmptyString, _("python lint ruff"));
    AddProperty(_("Python program (empty: find it, also in .venv folders)"),
                m_settings.interpreter,
                SaveTo(&m_settings.interpreter));
    Describe(_("Leave it empty and CodeLite finds Python for you."), _("interpreter venv"));

    AddHeader(_("Format"));
    AddProperty(_("Format Python files with ruff"), m_settings.format, SaveTo(&m_settings.format));
    Describe(wxEmptyString, _("python"));
    AddProperty(_("Format when a file is saved"), m_settings.format_on_save, SaveTo(&m_settings.format_on_save));
    Describe(wxEmptyString, _("python"));
    AddProperty(_("Longest line"), m_settings.line_length, SaveTo(&m_settings.line_length));
    Describe(_("Longer lines are split when the file is formatted."), _("python line length"));
    SetRange(MIN_LINE_LENGTH, MAX_LINE_LENGTH);
}

wxString EditorSettingsPython::GetInstallText()
{
    return PythonTools::IsInstalled() ? _("Update...") : _("Install...");
}

wxString EditorSettingsPython::GetStatusDescription()
{
    return PythonTools::GetStatusText() + ". " + _("These two free programs find errors and format Python code.");
}

void EditorSettingsPython::OnInstall()
{
    if (!PythonTools::Install(wxGetTopLevelParent(GetPage()))) {
        return;
    }
    wxCommandEvent event{wxEVT_PYTHON_TOOLS_CHANGED};
    EventNotifier::Get()->QueueEvent(event.Clone());

    GetPage()->SetButtonTexts(m_statusLine, GetInstallText(), GetStatusDescription());
}

void EditorSettingsPython::OnConfigChanged(wxCommandEvent& event)
{
    event.Skip();
    m_settings.line_length = std::clamp(m_settings.line_length, MIN_LINE_LENGTH, MAX_LINE_LENGTH);
    if (m_settings == m_savedSettings) {
        return;
    }
    m_settings.Save();
    m_savedSettings = m_settings;

    wxCommandEvent changed_event{wxEVT_PYTHON_TOOLS_CHANGED};
    EventNotifier::Get()->QueueEvent(changed_event.Clone());
}
