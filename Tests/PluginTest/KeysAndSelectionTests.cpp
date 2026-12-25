#include "EditorView/clOccurrences.hpp"
#include "Keyboard/clCommandRunner.hpp"
#include "Keyboard/clKeymapPresets.hpp"
#include "globals.h"

#include <doctest.h>
#include <string>
#include <utility>
#include <vector>
#include <wx/app.h>
#include <wx/frame.h>
#include <wx/init.h>
#include <wx/stc/stc.h>
#include <wx/tokenzr.h>
#include <wx/utils.h>

namespace
{
using Ranges_t = std::vector<std::pair<int, int>>;

/// An editor needs a screen. Returns false without one
bool StartGui()
{
    static const bool is_ok = []() {
#ifdef __WXGTK__
        if (!wxGetEnv("DISPLAY", nullptr) && !wxGetEnv("WAYLAND_DISPLAY", nullptr)) {
            return false;
        }
#endif
        wxApp::SetInstance(new wxApp);
        return wxInitialize();
    }();
    return is_ok;
}

struct Editor {
    wxFrame* frame = nullptr;
    wxStyledTextCtrl* ctrl = nullptr;

    explicit Editor(const wxString& text)
    {
        frame = new wxFrame(nullptr, wxID_ANY, "test");
        ctrl = new wxStyledTextCtrl(frame);
        ctrl->SetMultipleSelection(true);
        ctrl->SetText(text);
    }
    ~Editor() { delete frame; }

    void Select(int start, int end)
    {
        ctrl->ClearSelections();
        ctrl->SetSelection(start, end);
    }
    Ranges_t GetSelections() const
    {
        Ranges_t ranges;
        for (int i = 0; i < ctrl->GetSelections(); ++i) {
            ranges.emplace_back(ctrl->GetSelectionNStart(i), ctrl->GetSelectionNEnd(i));
        }
        return ranges;
    }
};
constexpr int kWord = wxSTC_FIND_MATCHCASE | wxSTC_FIND_WHOLEWORD;
} // namespace

TEST_CASE("Occurrences and visible selection")
{
    if (!StartGui()) {
        MESSAGE("No screen: this test needs one, for example xvfb-run");
        return;
    }
    SUBCASE("a word is not found inside another word, and the search goes on from the start")
    {
        Editor editor{"i = if(i) I"};
        REQUIRE(editor.ctrl);
        editor.ctrl->GotoPos(7);
        REQUIRE(clOccurrences::SelectWord(editor.ctrl));
        CHECK(clOccurrences::AddNext(editor.ctrl, kWord) == 0);
        CHECK(editor.GetSelections() == Ranges_t{{7, 8}, {0, 1}});
        CHECK_FALSE(clOccurrences::AddNext(editor.ctrl, kWord).has_value());
        CHECK(editor.GetSelections().size() == 2);
    }
    SUBCASE("letters with more than one byte")
    {
        // "é" has 2 bytes
        Editor editor{wxString::FromUTF8("\xc3\xa9t\xc3\xa9 \xc3\xa9t\xc3\xa9")};
        REQUIRE(editor.ctrl);
        editor.Select(0, 5);
        CHECK(clOccurrences::AddNext(editor.ctrl, kWord) == 6);
        CHECK(editor.GetSelections() == Ranges_t{{0, 5}, {6, 11}});
        CHECK(clGetVisibleSelection(*editor.ctrl) == wxString::FromUTF8("\xc3\xa9t\xc3\xa9"));

        editor.Select(0, 5);
        CHECK(clOccurrences::SelectAll(editor.ctrl, kWord) == 2);
        CHECK(editor.GetSelections() == Ranges_t{{0, 5}, {6, 11}});
    }
    SUBCASE("the text is never a regular expression")
    {
        Editor editor{"a.b axb a.b f( f("};
        REQUIRE(editor.ctrl);
        editor.Select(0, 3);
        CHECK(clOccurrences::SelectAll(editor.ctrl, wxSTC_FIND_REGEXP) == 2);
        editor.Select(12, 14);
        CHECK(clOccurrences::AddNext(editor.ctrl, wxSTC_FIND_REGEXP) == 15);
    }
    SUBCASE("nothing to select")
    {
        Editor editor{" ( "};
        REQUIRE(editor.ctrl);
        editor.ctrl->GotoPos(0);
        CHECK_FALSE(clOccurrences::SelectWord(editor.ctrl));
        CHECK_FALSE(clOccurrences::AddNext(editor.ctrl, 0).has_value());
        CHECK(clOccurrences::SelectAll(editor.ctrl, 0) == 0);
    }
}

TEST_CASE("A shortcut must not take a key that is needed to type")
{
    for (const char* bad : {"S", "Shift-S", "/", "SPACE", "Shift-ENTER", "TAB", "DEL", "LEFT", "ESC", "S Ctrl-S"}) {
        CHECK_MESSAGE(!clCommandRunner::IsUsableShortcut(wxString(bad)), bad);
    }
    for (const char* good :
         {"Ctrl-S", "Alt-LEFT", "F5", "Shift-F12", "Ctrl-K S", "Shift-DEL", "Shift-INS", "Ctrl-ENTER", ""}) {
        CHECK_MESSAGE(clCommandRunner::IsUsableShortcut(wxString(good)), good);
    }
}

TEST_CASE("The main shortcut of a keymap reaches CodeLite on GNOME")
{
    CHECK(KeymapPresets::IsSystemShortcut("Alt-F7"));
    CHECK(KeymapPresets::IsSystemShortcut("Ctrl-Alt-F5"));
    CHECK_FALSE(KeymapPresets::IsSystemShortcut("Ctrl-Alt-F"));
    for (const auto& preset : KeymapPresets::GetAll()) {
        for (const auto& entry : preset.entries) {
            wxString main = wxString(entry.shortcuts).BeforeFirst('|');
            main.Trim();
            CHECK_MESSAGE(!KeymapPresets::IsSystemShortcut(main.ToStdString()),
                          (std::string(preset.name) + " " + entry.resource_id));
        }
    }
}

TEST_CASE("The keymap presets only have shortcuts that can be used")
{
    for (const auto& preset : KeymapPresets::GetAll()) {
        for (const auto& entry : preset.entries) {
            for (wxString shortcut : ::wxStringTokenize(entry.shortcuts, "|", wxTOKEN_STRTOK)) {
                shortcut.Trim().Trim(false);
                CHECK_MESSAGE(
                    clCommandRunner::IsUsableShortcut(shortcut), (std::string(preset.name) + " " + entry.resource_id));
            }
        }
    }
}
