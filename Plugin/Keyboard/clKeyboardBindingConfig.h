//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// Copyright            : (C) 2015 Eran Ifrah
// File name            : clKeyboardBindingConfig.h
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

#pragma once

#include "clKeyboardManager.h"
#include "cl_standard_paths.h"
#include "codelite_exports.h"

#include <wx/filename.h>

class WXDLLIMPEXP_SDK clKeyboardBindingConfig
{
    MenuItemDataMap_t m_bindings;
    wxString m_keymap;
    bool m_isOldVersion = false;
    bool m_isBeforeSystemShortcuts = false;

public:
    clKeyboardBindingConfig() = default;
    virtual ~clKeyboardBindingConfig() = default;

    clKeyboardBindingConfig& Load();
    clKeyboardBindingConfig& Save();

    /// Make a copy of the file on the disk, before its content is moved to the new version
    /// Copy the file. `suffix` is added to its name
    void Backup(const wxString& suffix = ".v100.bak") const;

    /// Return true if the loaded file was saved before the shortcuts had an active keymap, and before a command could
    /// have more than one shortcut
    bool IsOldVersion() const { return m_isOldVersion; }
    /// Was the file saved before the keymaps got other shortcuts for the ones that GNOME uses itself?
    bool IsBeforeSystemShortcuts() const { return m_isBeforeSystemShortcuts; }

    void MigrateOldResourceID(wxString& resourceID) const;

    bool Exists() const
    {
        wxFileName fn(clStandardPaths::Get().GetUserDataDir(), "keybindings.conf");
        fn.AppendDir("config");
        return fn.Exists();
    }

    clKeyboardBindingConfig& SetBindings(const MenuItemDataMap_t& accels)
    {
        this->m_bindings = accels;
        return *this;
    }

    /// The name of the keymap preset that the bindings are based on
    clKeyboardBindingConfig& SetKeymap(const wxString& keymap)
    {
        this->m_keymap = keymap;
        return *this;
    }
    const wxString& GetKeymap() const { return m_keymap; }
    const MenuItemDataMap_t& GetBindings() const { return m_bindings; }
};
