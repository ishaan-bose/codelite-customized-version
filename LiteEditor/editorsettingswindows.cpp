#include "editorsettingswindows.h"

#include "frame.h"

#include <wx/xrc/xmlres.h>

wxDEFINE_EVENT(wxEVT_SETTINGS_OPEN_WINDOW, wxCommandEvent);

EditorSettingsWindows::EditorSettingsWindows(clPropertiesPage* page, OptionsConfigPtr options)
    : OptionsConfigPage(page, options)
{
    AddHeader(_("Settings with their own window"));
    AddWindow(_("Keyboard Shortcuts"),
              XRCID("configure_accelerators"),
              _("Change the keys, or use the keys of another editor."),
              _("keymap hotkey accelerator vs code visual studio clion"));
    AddWindow(_("Theme and Fonts"),
              XRCID("syntax_highlight"),
              _("The font of the code, and the colour of each kind of word."),
              _("colours and fonts syntax highlight"));
    AddWindow(_("Compilers and Toolchains"),
              XRCID("advance_settings"),
              _("The programs that build your code: GCC, Clang and others."),
              _("build settings gcc clang make cmake include path"));
    AddWindow(_("Code Intelligence"),
              XRCID("tags_options"),
              _("What the completion list shows, and where it looks for files."),
              _("code completion clangd include path"));
    AddWindow(_("GDB Debugger"),
              XRCID("debugger_settings"),
              _("The debugger and how it shows values."),
              _("debugger settings pretty print breakpoints"));
    // This one comes from a plugin, which can be off
    const wxMenuBar* menu_bar = clMainFrame::Get()->GetMainMenuBar();
    if (menu_bar && menu_bar->FindItem(XRCID("lldb_settings"))) {
        AddWindow(_("Debug Adapter Client"),
                  XRCID("lldb_settings"),
                  _("Debuggers for C++, Python and other languages."),
                  _("dap lldb gdb debugpy debugger settings"));
    }
    AddWindow(_("Environment Variables"),
              XRCID("add_envvar"),
              _("Values that are passed to the programs you build and run."),
              _("path env"));
    AddWindow(
        _("Manage Plugins"), XRCID("manage_plugins"), _("Switch parts of CodeLite on or off."), _("extension add-on"));
}

void EditorSettingsWindows::AddWindow(const wxString& label,
                                      int command,
                                      const wxString& description,
                                      const wxString& keywords)
{
    AddPropertyButton(label, _("Open..."), [this, command](const wxString&, const wxAny&) {
        wxCommandEvent event{wxEVT_SETTINGS_OPEN_WINDOW};
        event.SetInt(command);
        // Goes up to the Settings window
        GetPage()->GetEventHandler()->QueueEvent(event.Clone());
    });
    Describe(description, keywords);
}
