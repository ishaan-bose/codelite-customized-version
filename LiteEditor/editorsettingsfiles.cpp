#include "editorsettingsfiles.h"

#include "clLocaleManager.hpp"
#include "cl_config.h"
#include "fileutils.h"

#include <wx/fontmap.h>

EditorSettingsFiles::EditorSettingsFiles(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    wxArrayString locales;
    int selected_locale = FindAvailableLocales(&locales);
    wxArrayString astrEncodings;
    wxFontEncoding fontEnc;
    int selected_encoding = 0;
    size_t iEncCnt = wxFontMapper::GetSupportedEncodingsCount();
    for (size_t i = 0; i < iEncCnt; i++) {
        fontEnc = wxFontMapper::GetEncoding(i);
        if (wxFONTENCODING_SYSTEM == fontEnc) { // skip system, it is changed to UTF-8 in optionsconfig
            continue;
        }
        astrEncodings.Add(wxFontMapper::GetEncodingName(fontEnc));
        if (fontEnc == options->GetFileFontEncoding()) {
            selected_encoding = static_cast<int>(astrEncodings.size()) - 1;
        }
    }

    AddHeader(_("Files"));
    AddProperty(_("File text encoding"), astrEncodings, selected_encoding, UPDATE_TEXT_CB(SetFileFontEncoding));
    Describe(_("Used to open and save files. UTF-8 is right for almost all files."), _("utf-8 iso charset"));
    AddProperty(_("Resolve symlinks in file paths"),
                clConfig::Get().Read(kRealPathResolveSymlinks, true),
                [](const wxString& label, const wxAny& value) {
                    wxUnusedVar(label);
                    bool value_bool = true;
                    if (value.GetAs(&value_bool)) {
                        clConfig::Get().Write(kRealPathResolveSymlinks, value_bool);
                    }
                    FileUtils::RealPathSetModeResolveSymlinks(value_bool);
                });
    Describe(_("Show the real place of a file that was opened through a link."), _("symbolic link"));
    MoveToAdditional();

    AddHeader(_("Startup"));
    AddProperty(_("Load last session on startup"),
                clConfig::Get().Read(kConfigRestoreLastSession, true),
                UPDATE_CLCONFIG_BOOL_CB(kConfigRestoreLastSession));
    Describe(_("Open the files and the workspace of the last time."), _("restore reopen"));
    AddProperty(_("Allow only single instance"),
                clConfig::Get().Read(kConfigSingleInstance, clDefaultSingleInstance()),
                UPDATE_CLCONFIG_BOOL_CB(kConfigSingleInstance));
    Describe(_("Files that you open later are shown in the same window. Works after a restart."), _("one window"));
    MoveToAdditional();

    AddHeader(_("Language of the program"));
    AddProperty(_("Enable localization"), m_options->GetUseLocale(), UPDATE_BOOL_CB(SetUseLocale));
    Describe(_("Show CodeLite in another language, if there is a translation. Works after a restart."),
             _("translation language"));
    MoveToAdditional();
    AddProperty(_("Locale to use"), locales, selected_locale, UPDATE_TEXT_CB(SetPreferredLocale));
    Describe(_("The language to use. Works after a restart."), _("translation language"));
    MoveToAdditional();
}

int EditorSettingsFiles::FindAvailableLocales(wxArrayString* locales)
{
    const wxArrayString& cached_locales = clLocaleManager::get().GetCachedLocales();
    int system_default_locale = clLocaleManager::get().GetSystemDefaultLocale();
    wxString preferred_locale = m_options->GetPreferredLocale();

    int select = wxNOT_FOUND;
    // find the selection
    for (size_t i = 0; i < cached_locales.size(); ++i) {
        if (cached_locales[i] == preferred_locale) {
            select = static_cast<int>(i);
            break;
        }
    }

    locales->reserve(cached_locales.size());
    locales->insert(locales->end(), cached_locales.begin(), cached_locales.end());
    return (select != wxNOT_FOUND) ? select : system_default_locale;
}
