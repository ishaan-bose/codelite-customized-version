#include "clBootstrapWizard.h"

#include "ColoursAndFontsManager.h"
#include "CompilersDetectorManager.h"
#include "Theme/clTheme.hpp"
#include "drawingutils.h"
#include "globals.h"
#include "plugindata.h"

#include <vector>
#include <wx/msgdlg.h>
#include <wx/wupdlock.h>

namespace
{

wxArrayString miscPlugins;
wxArrayString GetMiscPlugins()
{
    if (miscPlugins.empty()) {
        miscPlugins.push_back("AutoSave");
        miscPlugins.push_back("CodeLite Vim");
        miscPlugins.push_back("ExternalTools");
        miscPlugins.push_back("CppChecker");
    }
    return miscPlugins;
}

wxArrayString basePlugins;
const wxArrayString& GetBasePlugins()
{
    if (basePlugins.empty()) {
        basePlugins.push_back("Source Code Formatter");
        basePlugins.push_back("EditorConfig");
        basePlugins.push_back("LanguageServerPlugin");
        basePlugins.push_back("DebugAdapterClient");
        basePlugins.push_back("Outline");
        basePlugins.push_back("SFTP");
        basePlugins.push_back("Remoty");
        basePlugins.push_back("Git");
        basePlugins.push_back("Word Completion");
        basePlugins.push_back("Diff Plugin");
        basePlugins.push_back("SmartCompletion");
        basePlugins.push_back("AgentHost");
    }
    return basePlugins;
}

wxArrayString cxxPlugins;
const wxArrayString& GetCxxPlugins()
{
    if (cxxPlugins.empty()) {
        cxxPlugins.insert(cxxPlugins.end(), GetBasePlugins().begin(), GetBasePlugins().end());
        cxxPlugins.push_back("Wizards");
        cxxPlugins.push_back("wxcrafter");
    }
    return cxxPlugins;
}

wxArrayString eosPlugins;
const wxArrayString& GetEOSWikiPlugins()
{
    if (eosPlugins.empty()) {
        eosPlugins.insert(eosPlugins.end(), GetBasePlugins().begin(), GetBasePlugins().end());
        eosPlugins.push_back("Wizards");
        eosPlugins.push_back("EOSWiki");
    }
    return eosPlugins;
}

wxArrayString webPlugins;
const wxArrayString& GetWebPlugins()
{
    if (webPlugins.empty()) {
        webPlugins.insert(webPlugins.end(), GetBasePlugins().begin(), GetBasePlugins().end());
        webPlugins.push_back("PHP");
    }
    return webPlugins;
}

wxArrayString allPlugins;
const wxArrayString& GetAllPlugins()
{
    if (allPlugins.empty()) {
        WX_APPEND_ARRAY(allPlugins, GetBasePlugins());
        WX_APPEND_ARRAY(allPlugins, GetCxxPlugins());
        WX_APPEND_ARRAY(allPlugins, GetWebPlugins());
        WX_APPEND_ARRAY(allPlugins, GetMiscPlugins());
        allPlugins.Sort();
    }
    return allPlugins;
}
const wxString SAMPLE_TEXT = R"(class Demo {
private:
    std::string m_str;
    int m_integer;

public:
    /**
     * Creates a new demo.
     * @param o The object
     */
    Demo(const Demo &other) {
        // Initialise with Zero
        int number = 0;
        m_str = other.m_str;
        m_integer = other.m_integer;
    }
};
)";
} // namespace

clBootstrapWizard::clBootstrapWizard(wxWindow* parent, bool firstTime)
    : clBoostrapWizardBase(parent)
    , m_firstTime(firstTime)
    , m_developmentProfile(0)
{
    // The text of the .wxcp file names a menu that this program does not have
    m_banner71->SetText(_("Customise colours"),
                        _("Select the editor theme from the list below.\n"
                          "You can change it later: File > Preferences > Theme and Fonts..."));

    // The first two entries are not the name of a colour scheme
    m_themePicker->Clear();
    m_themePicker->Append(_("Follow the system (dark or light)"));
    m_themePicker->Append(_("Colours of the desktop"));
    m_themePicker->Append(clThemeManager::Get().GetSchemes());

    const wxString& current = clThemeManager::Get().GetSettings().app_scheme;
    if (current == clThemeSettings::FOLLOW_SYSTEM) {
        m_themePicker->SetSelection(0);
    } else if (current == clThemeSettings::DESKTOP) {
        m_themePicker->SetSelection(1);
    } else {
        m_themePicker->SetStringSelection(current);
    }
    SetSelectedTheme(current);
    m_initialTheme = current;

    m_developmentProfile = clConfig::Get().Read("DevelopmentProfile", m_developmentProfile);
    m_radioBoxProfile->SetSelection(m_developmentProfile);
}

clBootstrapWizard::~clBootstrapWizard() { clConfig::Get().Write("DevelopmentProfile", m_developmentProfile); }

void clBootstrapWizard::SetSelectedTheme(const wxString& themeName)
{
    m_selectedTheme = themeName;
    DoUpdatePreview(themeName);
}

void clBootstrapWizard::OnThemeSelected(wxCommandEvent& event)
{
    switch (m_themePicker->GetSelection()) {
    case 0:
        SetSelectedTheme(clThemeSettings::FOLLOW_SYSTEM);
        break;
    case 1:
        SetSelectedTheme(clThemeSettings::DESKTOP);
        break;
    default:
        SetSelectedTheme(m_themePicker->GetStringSelection());
        break;
    }
}

void clBootstrapWizard::OnScanForCompilers(wxCommandEvent& event)
{
    wxBusyCursor bc;
    m_compilers.clear();

#ifndef __WXGTK__
    wxWindowUpdateLocker locker(m_wizardPageCompilers);
#endif

    CompilersDetectorManager detector;
    if (detector.Locate()) {
        m_cmdLnkBtnScanForCompilers->Hide();
        m_cmdLnkBtnDownloadCompiler->Hide();
        m_dvListCtrlCompilers->Show();

        m_compilers = detector.GetCompilersFound();
        for (size_t i = 0; i < m_compilers.size(); ++i) {
            if (m_compilers.at(i)->GetInstallationPath().empty()) {
                // An entry that only stands for a language (rustc): not a compiler that was found on this machine
                continue;
            }
            wxVector<wxVariant> cols;
            cols.push_back(m_compilers.at(i)->GetName());
            cols.push_back(m_compilers.at(i)->GetInstallationPath());
            m_dvListCtrlCompilers->AppendItem(cols);
        }

    } else {
        // nothing found on this machine, offer to download
        CompilersDetectorManager::MSWSuggestToDownloadMinGW(true);
    }
    m_wizardPageCompilers->GetSizer()->Layout();
}

clBootstrapData clBootstrapWizard::GetData()
{
    clBootstrapData data;
    data.compilers = m_compilers;
    data.selectedTheme = m_selectedTheme;
    data.useTabs = (m_radioBoxSpacesVsTabs->GetSelection() == 1);
    data.whitespaceVisibility = m_radioBoxWhitespaceVisibility->GetSelection();
    return data;
}

void clBootstrapWizard::OnInstallCompiler(wxCommandEvent& event)
{
    CompilersDetectorManager::MSWSuggestToDownloadMinGW(false);
}

void clBootstrapWizard::OnInstallCompilerUI(wxUpdateUIEvent& event)
{
#ifdef __WXMSW__
    event.Enable(true);
#else
    event.Enable(false);
#endif
}

wxArrayString clBootstrapWizard::GetSelectedPlugins()
{
    int profile = m_radioBoxProfile->GetSelection();
    if (profile == 0) {
        // Default, so load the lot
        return GetAllPlugins();
    } else if (profile == 1) {
        // C++
        return GetCxxPlugins();
    } else if (profile == 2) {
        // web developer
        return GetWebPlugins();
    } else {
        return GetEOSWikiPlugins();
    }
}

bool clBootstrapWizard::IsRestartRequired()
{
    // The first start needs no restart, unless the user chose something else than what runs now
    return (m_developmentProfile != m_radioBoxProfile->GetSelection()) || m_selectedTheme != m_initialTheme;
}

void clBootstrapWizard::OnFinish(wxWizardEvent& event)
{
    event.Skip();
    if (IsRestartRequired() || m_firstTime) {
        // user changed plugins
        clConfig conf("plugins.conf");
        PluginInfoArray plugins;
        conf.ReadItem(plugins);
        plugins.EnablePlugins(GetSelectedPlugins());
        conf.WriteItem(plugins);
    }
}

void clBootstrapWizard::OnCancelWizard(wxCommandEvent& event)
{
    ::wxMessageBox(_("You can always run this setup wizard from the menu:\nHelp > Setup Wizard..."),
                   "CodeLite",
                   wxOK | wxCENTER | wxICON_INFORMATION,
                   this);
    CallAfter(&clBootstrapWizard::EndModal, wxID_CANCEL);
}

void clBootstrapWizard::DoUpdatePreview(const wxString& themeName)
{
    // Populate the preview
    const bool is_scheme = themeName != clThemeSettings::FOLLOW_SYSTEM && themeName != clThemeSettings::DESKTOP;
    LexerConf::Ptr_t previewLexer =
        ColoursAndFontsManager::Get().GetLexer("c++", is_scheme ? themeName : clThemeManager::Get().GetEditorScheme());
    if (previewLexer) {
        previewLexer->Apply(m_stc24, true);
        previewLexer->ApplyWordSet(m_stc24, LexerConf::WS_CLASS, "Demo std string");
        previewLexer->ApplyWordSet(m_stc24, LexerConf::WS_VARIABLES, "other m_integer m_str");
        previewLexer->ApplyWordSet(m_stc24, LexerConf::WS_FUNCTIONS, "CallMethod");
    }

    m_stc24->SetEditable(true);
    m_stc24->SetText(SAMPLE_TEXT);
    m_stc24->HideSelection(true);
    m_stc24->SetEditable(false);
    ::clRecalculateSTCHScrollBar(m_stc24);
}
