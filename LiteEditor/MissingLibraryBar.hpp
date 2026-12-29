#pragma once

#include "cl_command_event.h"

#include <wx/event.h>
#include <wx/panel.h>
#include <wx/timer.h>
#include <wx/weakref.h>

class clEditor;
class wxBoxSizer;
class wxButton;
class wxStaticBitmap;
class wxStaticText;

/// A bar between the tabs and the code of one editor. It takes its space from the editor, so it covers no code.
///
/// It is not a child of the editor, because Scintilla moves its child windows when it scrolls (see clStickyScroll). It
/// deletes itself when the editor is destroyed. The buttons send wxEVT_BUTTON with wxID_OK or wxID_IGNORE.
class MissingLibraryBar : public wxPanel
{
public:
    MissingLibraryBar(wxWindow* parent, clEditor* editor);
    ~MissingLibraryBar() override;

    void SetTexts(const wxString& text, const wxString& button);
    clEditor* GetEditor() const { return m_editor; }

private:
    void Place();
    void WrapText(int width);
    void OnIdle(wxIdleEvent& event);
    void OnPaint(wxPaintEvent& event);
    void OnSize(wxSizeEvent& event);
    void OnThemeChanged(clCommandEvent& event);
    void OnEditorDestroyed(wxWindowDestroyEvent& event);
    void UpdateStyles();

    wxWeakRef<clEditor> m_editor;
    wxString m_message;
    wxBoxSizer* m_texts = nullptr;
    wxBoxSizer* m_buttons = nullptr;
    wxStaticBitmap* m_icon = nullptr;
    wxStaticText* m_text = nullptr;
    wxButton* m_button = nullptr;
    wxButton* m_ignore = nullptr;
};

/// Shows a MissingLibraryBar in the active editor when its code uses a library that the project does not have, and does
/// what the buttons say. It only offers something in projects with a package manager (Xmake and Cargo)
class MissingLibraries : public wxEvtHandler
{
public:
    MissingLibraries();
    ~MissingLibraries() override;

private:
    enum class Action {
        kNone,
        kAddLibrary, ///< open the window for C++, and start when nothing is left to decide
        kShowLibrary,
        kAddPython, ///< the same for Python
        kAddCrate,  ///< the same for Rust
        kBuild,     ///< it is in the project, and the build downloads it
    };

    struct Offer {
        Action action = Action::kNone;
        wxString project;
        wxString name;    ///< the header or the crate, as it is in the code
        wxString library; ///< the name in the list of libraries. Empty: there are several
        wxString text;
        wxString button;
    };

    template <typename Event>
    void OnChanged(Event& event)
    {
        event.Skip();
        // Not at once: the user can still be typing the name
        m_timer.StartOnce(kUpdateDelay);
    }
    void OnTimer(wxTimerEvent& event);
    void OnActiveEditorChanged(wxCommandEvent& event);
    void OnButton(wxCommandEvent& event);

    void Update();
    static Offer Find(clEditor* editor);
    static Offer FindHeader(const wxString& header, const wxString& file);
    static Offer FindNotDownloaded(const wxString& file);
    static Offer FindPython(const wxString& module, const wxString& file);
    static Offer FindCrate(const wxString& name, const wxString& file);
    static bool IsIgnored(const wxString& project, const wxString& name);

    static constexpr int kUpdateDelay = 600;
    wxTimer m_timer;
    wxWeakRef<MissingLibraryBar> m_bar;
    Offer m_offer; ///< what m_bar shows
};
