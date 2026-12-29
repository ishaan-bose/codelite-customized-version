#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"

#include <string>
#include <vector>
#include <wx/panel.h>
#include <wx/string.h>
#include <wx/timer.h>

class clLinkButton;
class clThemedListCtrl;
class wxDataViewEvent;
class wxStaticText;
class wxTimerEvent;

/// The libraries of a project, as they are written in xmake.lua and Cargo.toml. It reads files only
namespace clProjectLibraries
{
struct Library {
    wxString name;
    wxString version;     ///< can be empty
    bool is_there = true; ///< false: it is not on this computer yet
    bool is_crate = false;
    bool is_python = false;
    bool is_known = true; ///< false: CodeLite has no information about it
    wxString file;        ///< the xmake.lua or Cargo.toml
    int line = 0;         ///< its line there, counted from 0

    bool operator==(const Library& other) const = default;
};

/// An entry of Cargo.toml
struct CargoEntry {
    std::string name;    ///< on crates.io. The code can use another one: my_json = { package = "serde_json" }
    std::string version; ///< as it is written, for example "1.0". Can be empty
    int line = 0;
};
/// All the kinds of dependencies: normal, dev, build, the ones for one system, and of a workspace
WXDLLIMPEXP_SDK std::vector<CargoEntry> ParseCargoToml(const std::string& text);

/// `project`: a folder with pyproject.toml or requirements.txt
WXDLLIMPEXP_SDK std::vector<Library> ReadPython(const wxString& project);
/// `project`: a folder with xmake.lua, `text`: its content
WXDLLIMPEXP_SDK std::vector<Library> ReadXmake(const wxString& project, const std::string& text);
/// `folders`: the folders of the packages of one project, the one with Cargo.lock first
WXDLLIMPEXP_SDK std::vector<Library> ReadCargo(const wxArrayString& folders);

/// The text of a file: the one in the editor if it is open
WXDLLIMPEXP_SDK std::string ReadText(const wxString& path);
} // namespace clProjectLibraries

/// The "Libraries" page of the side bar: the libraries of the project, and a button to add one. Only projects that have
/// a package manager (Xmake and Cargo) have a list
class WXDLLIMPEXP_SDK clLibrariesPanel : public wxPanel
{
public:
    explicit clLibrariesPanel(wxWindow* parent);
    ~clLibrariesPanel() override;

private:
    /// Something can be different now: look at it in a moment, because changes often come in groups
    template <typename Event>
    void OnChanged(Event& event)
    {
        event.Skip();
        m_timer.StartOnce(kUpdateDelay);
    }
    void OnTimer(wxTimerEvent& event);
    void OnOpenItem(wxDataViewEvent& event);
    void OnItemMenu(wxDataViewEvent& event);
    void OnThemeChanged(clCommandEvent& event);
    std::vector<clProjectLibraries::Library> Read(bool& has_project) const;
    void UpdateLibraries();
    void UpdateHeader();
    void UpdateEmptyText();
    void UpdateSizes();
    void ShowDetails(const clProjectLibraries::Library& library);
    void GoToLine(const clProjectLibraries::Library& library);
    const clProjectLibraries::Library* GetSelection() const;

    static constexpr int kUpdateDelay = 300;

    std::vector<clProjectLibraries::Library> m_libraries;
    bool m_has_project = false;
    wxStaticText* m_title = nullptr;
    wxStaticText* m_empty = nullptr;
    clThemedListCtrl* m_list = nullptr;
    clLinkButton* m_add = nullptr;
    wxTimer m_timer;
};

/// A library was added to a project, or this failed. The windows that show libraries read them again
wxDECLARE_EXPORTED_EVENT(WXDLLIMPEXP_SDK, wxEVT_LIBRARIES_CHANGED, clCommandEvent);
