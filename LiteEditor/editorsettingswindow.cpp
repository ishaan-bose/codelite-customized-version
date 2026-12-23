#include "editorsettingswindow.h"

#include "cl_config.h"
#include "frame.h"

#include <unordered_map>

EditorSettingsWindow::EditorSettingsWindow(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    AddHeader(_("Tabs"));

    const std::unordered_map<wxString, int> tab_height_map = {{"Tall", OptionsConfig::nbTabHt_Tall},
                                                              {"Medium", OptionsConfig::nbTabHt_Medium},
                                                              {"Short", OptionsConfig::nbTabHt_Short},
                                                              {"Tiny", OptionsConfig::nbTabHt_Tiny}};

    std::unordered_map<int, wxString> tab_height_map_reverse = {{OptionsConfig::nbTabHt_Tall, "Tall"},
                                                                {OptionsConfig::nbTabHt_Medium, "Medium"},
                                                                {OptionsConfig::nbTabHt_Short, "Short"},
                                                                {OptionsConfig::nbTabHt_Tiny, "Tiny"}};

    std::vector<wxString> tab_heights = {"Tall", "Medium", "Short", "Tiny"};

    AddProperty(_("Height"),
                tab_heights,
                tab_height_map_reverse.find(m_options->GetNotebookTabHeight())->second,
                [this, tab_height_map](const wxString& label, const wxAny& value) {
                    wxString value_str;
                    if (value.GetAs(&value_str)) {
                        // The notebooks re-measure their tabs when the preferences are saved: no restart is needed
                        m_options->SetNotebookTabHeight(tab_height_map.find(value_str)->second);
                    }
                });
    Describe(_("How tall the tabs of the files are."), _("tab size"));

    std::unordered_map<wxString, wxDirection> orientation_map = {
        {"Above", wxUP}, {"Below", wxDOWN}, {"Left", wxLEFT}, {"Right", wxRIGHT}, {"At the side", wxLEFT}};

    std::unordered_map<int, wxString> orientation_map_reverse = {
        {wxUP, "Above"}, {wxDOWN, "Below"}, {wxLEFT, "Left"}, {wxRIGHT, "Right"}, {wxLEFT, "At the side"}};

    std::vector<wxString> sidebar_tab_orientation = {"At the side", "Above", "Below"};
    AddProperty(_("Sidebar buttons position"),
                sidebar_tab_orientation,
                orientation_map_reverse[m_options->GetWorkspaceTabsDirection()],
                [this, orientation_map](const wxString&, const wxAny& value) mutable {
                    wxString str_value;
                    if (value.GetAs(&str_value)) {
                        m_options->SetWorkspaceTabsDirection(orientation_map[str_value]);
                    }
                });
    Describe(_("Where the icons of the side bar are."), _("side bar icons"));
    AddProperty(_("Output tabs orientation"),
                std::vector<wxString>{"Above", "Below"},
                orientation_map_reverse[m_options->GetOutputTabsDirection()],
                [this, orientation_map](const wxString&, const wxAny& value) mutable {
                    wxString str_value;
                    if (value.GetAs(&str_value)) {
                        m_options->SetOutputTabsDirection(orientation_map[str_value]);
                    }
                });
    Describe(_("Where the tabs of the bottom panel are: above or below it."), _("bottom panel output"));

    AddProperty(_("Show close button on tabs"), m_options->IsTabHasXButton(), UPDATE_BOOL_CB(SetTabHasXButton));
    Describe(_("Show an X on each tab."), _("x"));
    AddProperty(_("Dir parts in tab label"), m_options->GetTabShowPath(), UPDATE_INT_CB(SetTabShowPath));
    Describe(_("How many folder names to show in front of the file name."), _("path folder"));
    SetRange(0, 20);

    AddHeader(_("Status bar"));
    AddProperty(_("Show current line number"),
                clConfig::Get().Read(kConfigStatusbarShowLine, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigStatusbarShowLine));
    Describe(wxEmptyString, _("status line"));
    MoveToAdditional();
    AddProperty(_("Show current column"),
                clConfig::Get().Read(kConfigStatusbarShowColumn, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigStatusbarShowColumn));
    Describe(wxEmptyString, _("status"));
    MoveToAdditional();
    AddProperty(_("Show number of lines"),
                clConfig::Get().Read(kConfigStatusbarShowLineCount, false),
                UPDATE_CLCONFIG_BOOL_CB(kConfigStatusbarShowLineCount));
    Describe(_("The total number of lines in the file."), _("status"));
    MoveToAdditional();
    AddProperty(_("Show current position"),
                clConfig::Get().Read(kConfigStatusbarShowPosition, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigStatusbarShowPosition));
    Describe(_("The number of characters before the caret."), _("status"));
    MoveToAdditional();
    AddProperty(_("Show file length"),
                clConfig::Get().Read(kConfigStatusbarShowLength, false),
                UPDATE_CLCONFIG_BOOL_CB(kConfigStatusbarShowLength));
    Describe(_("The number of characters in the file."), _("status"));
    MoveToAdditional();
    AddProperty(_("Show number of selected chars"),
                clConfig::Get().Read(kConfigStatusbarShowSelectedChars, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigStatusbarShowSelectedChars));
    Describe(wxEmptyString, _("status selection"));
    MoveToAdditional();
    AddProperty(_("Show number of selected lines"),
                clConfig::Get().Read(kConfigStatusbarShowSelectedLines, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigStatusbarShowSelectedLines));
    Describe(wxEmptyString, _("status selection"));
    MoveToAdditional();

    AddHeader(_("Tool bar"));
    AddProperty(_("Space between button groups"),
                clConfig::Get().Read(kConfigToolbarGroupSpacing, 30),
                UPDATE_CLCONFIG_INT_CB(kConfigToolbarGroupSpacing));
    Describe(_("In pixels."), _("toolbar spacing"));
    SetRange(0, 200);
    MoveToAdditional();

    AddHeader(_("Window"));
    AddProperty(_("Frame title"),
                clConfig::Get().Read(kConfigFrameTitlePattern, wxString(kFrameTitleDefaultPattern)),
                UPDATE_CLCONFIG_TEXT_CB(kConfigFrameTitlePattern));
    Describe(_("You can use $filename, $project, $workspace and $fullpath."), _("window title"));
    MoveToAdditional();
    AddProperty(_("Show splashscreen"),
                clConfig::Get().Read("ShowSplashScreen", true),
                UPDATE_CLCONFIG_BOOL_CB("ShowSplashScreen"));
    Describe(_("The picture that is shown while CodeLite starts."), _("startup logo"));
    MoveToAdditional();
#ifdef __WXMSW__
    AddProperty(_("Use Direct2D editor drawings"),
                clConfig::Get().Read("Editor/UseDirect2D", true),
                UPDATE_CLCONFIG_BOOL_CB("Editor/UseDirect2D"));
    Describe(_("Draws the code with the graphics card."), _("gpu"));
    MoveToAdditional();
#endif
}
