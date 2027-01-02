#pragma once

#include "cl_command_event.h"
#include "codelite_exports.h"

#include <vector>
#include <wx/scrolwin.h>
#include <wx/stattext.h>

/// A row with an icon and a text that works like a link: it is highlighted under the mouse and sends wxEVT_BUTTON.
/// It can also be used with the keyboard (Tab, Enter and Space)
class WXDLLIMPEXP_SDK clLinkButton : public wxWindow
{
public:
    /// `bitmap` is the name of an icon. `detail` is shown in grey behind the text
    clLinkButton(wxWindow* parent,
                 wxWindowID id,
                 const wxString& bitmap,
                 const wxString& text,
                 const wxString& detail = wxEmptyString);
    ~clLinkButton() override;

    bool AcceptsFocus() const override { return true; }

protected:
    wxSize DoGetBestClientSize() const override;

private:
    void OnPaint(wxPaintEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnThemeChanged(clCommandEvent& event);
    void Click();

    wxString m_bitmap;
    wxString m_text;
    wxString m_detail;
    bool m_hover = false;
};

/// What an empty side bar view shows: buttons to open a folder or a workspace, and the last folders
class WXDLLIMPEXP_SDK clStartPanel : public wxScrolledWindow
{
public:
    clStartPanel(wxWindow* parent);
    ~clStartPanel() override;

    /// Remember that the user opened this folder
    static void AddRecentFolder(const wxString& path);
    /// The last folders that still exist, the newest first
    static wxArrayString GetRecentFolders();

    /// Ask the main frame to run a command of its menu bar
    static void RunCommand(const wxString& id);
    /// Ask the main frame to open a folder in the Explorer
    static void OpenFolder(const wxString& path);

private:
    void OnThemeChanged(clCommandEvent& event);
    void WrapText();
    void OnShow(wxShowEvent& event);
    void UpdateFolders();
    void AddTitle(wxSizer* sizer, const wxString& text);
    void AddLink(wxSizer* sizer, const wxString& bitmap, const wxString& text, const wxString& command);

    wxStaticText* m_text = nullptr;
    wxSizer* m_foldersSizer = nullptr;
    wxArrayString m_folders;
};
