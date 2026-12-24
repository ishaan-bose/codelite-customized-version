#pragma once

#include "codelite_exports.h"

#include <utility>
#include <vector>
#include <wx/arrstr.h>
#include <wx/string.h>

/// One row of the Settings window, as text
struct clSettingInfo {
    wxString page;
    wxString name; ///< "header > label", in the language of the user
    wxString value;
    wxArrayString choices; ///< the possible values. Empty: a number (see `min` and `max`) or a text
    wxString description;
    wxString keywords; ///< other words for it. The search of the Settings window finds them too
    bool is_number = false;
    long min = 0;
    long max = 0;
};

/// Read and change the settings of the Settings window without the window: the same rows, the same limits and the same
/// way to save. The editor installs it, plugins use it
class WXDLLIMPEXP_SDK clSettingsAccess
{
public:
    struct Change {
        wxString name;  ///< clSettingInfo::name
        wxString value; ///< "on" and "off" for a checkbox
        wxString error; ///< filled by Change(): empty if it worked
    };

    virtual ~clSettingsAccess() = default;
    virtual std::vector<clSettingInfo> List() const = 0;
    /// Change all of them and save once. A value that is not possible fills `error`, the others are still changed
    virtual void Apply(std::vector<Change>& changes) = 0;

    struct Plugin {
        wxString name;
        wxString description;
        bool enabled = false; ///< after the next start
    };
    /// All the plugins that are installed
    virtual std::vector<Plugin> ListPlugins() const = 0;
    /// It takes effect after a restart
    virtual void EnablePlugin(const wxString& name, bool enable) = 0;

    static clSettingsAccess* Get();
    static void Set(clSettingsAccess* access);
};
