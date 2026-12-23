#include "clStatusBar.h"

#include "ColoursAndFontsManager.h"
#include "CustomControls/IndicatorPanel.hpp"
#include "Theme/clTheme.hpp"
#include "aui/clAuiToolBarArt.h"
#include "bitmap_loader.h"
#include "clStrings.h"
#include "clToolBar.h"
#include "codelite_events.h"
#include "drawingutils.h"
#include "editor_config.h"
#include "event_notifier.h"
#include "fileextmanager.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "macros.h"

#include <algorithm>
#include <unordered_map>
#include <wx/activityindicator.h>
#include <wx/aui/auibar.h>
#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/fontenc.h>
#include <wx/fontmap.h>
#include <wx/menu.h>
#include <wx/settings.h>
#include <wx/stc/stc.h>
#include <wx/xrc/xmlres.h>

namespace
{
size_t STATUSBAR_SCM_IDX = 0;
size_t STATUSBAR_LINE_COL_IDX = 0;
size_t STATUSBAR_ANIMATION_COL_IDX = 0;
size_t STATUSBAR_WHITESPACE_INFO_IDX = 0;
size_t STATUSBAR_EOL_COL_IDX = 0;
size_t STATUSBAR_LANG_COL_IDX = 0;
size_t STATUSBAR_ENCODING_COL_IDX = 0;
size_t STATUSBAR_ICON_COL_IDX = 0;
size_t STATUSBAR_ERRORS_IDX = 0;
size_t STATUSBAR_WARNINGS_IDX = 0;
size_t STATUSBAR_DEBUGGER_IDX = 0;

const wxString SIDEBAR = PANE_LEFT_SIDEBAR;
const wxString SECONDARY_SIDEBAR = PANE_RIGHT_SIDEBAR;
const wxString BOTTOM_BAR = PANE_OUTPUT;

} // namespace

namespace
{
void GetWhitespaceInfo(wxStyledTextCtrl* ctrl, wxString& whitespace, wxString& eol)
{
    const int indent = ctrl->GetIndent() > 0 ? ctrl->GetIndent() : ctrl->GetTabWidth();
    whitespace << (ctrl->GetUseTabs() ? wxString::Format(_("Tab Size: %d"), ctrl->GetTabWidth())
                                      : wxString::Format(_("Spaces: %d"), indent));
    int eolMode = ctrl->GetEOLMode();
    switch (eolMode) {
    case wxSTC_EOL_CR:
        eol << "CR";
        break;
    case wxSTC_EOL_CRLF:
        eol << "CRLF";
        break;
    case wxSTC_EOL_LF:
        eol << "LF";
        break;
    default:
        break;
    }
}
} // namespace

namespace
{
/// Tell the user what a click on the field does. An empty text means that a click does nothing
void SetFieldAction(wxCustomStatusBarField::Ptr_t field, const wxString& action)
{
    field->SetTooltip(action);
    field->SetClickable(!action.empty());
}

/// The usual way to write the name of a language. `lexer` is the name of the lexer, for example "c++"
wxString GetLanguageLabel(const wxString& lexer)
{
    static const std::unordered_map<wxString, wxString> names = {
        {"text", _("Plain Text")},
        {"javascript", "JavaScript"},
        {"typescript", "TypeScript"},
        {"cmake", "CMake"},
        {"css", "CSS"},
        {"html", "HTML"},
        {"xml", "XML"},
        {"json", "JSON"},
        {"php", "PHP"},
        {"sql", "SQL"},
        {"yaml", "YAML"},
        {"scss", "SCSS"},
        {"fortran", "Fortran"},
        {"golang", "Go"},
        {"rust", "Rust"},
        {"asm", _("Assembly")},
        {"script", _("Shell Script")},
        {"ini", "INI"},
    };
    const wxString lower = lexer.Lower();
    auto iter = names.find(lower);
    if (iter != names.end()) {
        return iter->second;
    }
    return lower.empty() ? lower : lower.Left(1).Upper() + lower.Mid(1);
}
} // namespace
using clStatusBarArtNormal = wxCustomStatusBarArt;

clStatusBar::clStatusBar(wxWindow* parent, IManager* mgr)
    : wxCustomStatusBar(parent)
    , m_mgr(mgr)
{
    SetArt(wxCustomStatusBarArt::Ptr_t(new clStatusBarArtNormal("Normal")));

    EventNotifier::Get()->Bind(wxEVT_ACTIVE_EDITOR_CHANGED, &clStatusBar::OnPageChanged, this);
    EventNotifier::Get()->Bind(wxEVT_CL_THEME_CHANGED, &clStatusBar::OnThemeChanged, this);
    EventNotifier::Get()->Bind(wxEVT_CMD_PAGE_CHANGED, &clStatusBar::OnPageChanged, this);
    EventNotifier::Get()->Bind(wxEVT_ALL_EDITORS_CLOSED, &clStatusBar::OnAllEditorsClosed, this);
    EventNotifier::Get()->Bind(wxEVT_BUILD_STARTED, &clStatusBar::OnBuildStarted, this);
    EventNotifier::Get()->Bind(wxEVT_BUILD_ENDED, &clStatusBar::OnBuildEnded, this);
    EventNotifier::Get()->Bind(wxEVT_WORKSPACE_CLOSED, &clStatusBar::OnWorkspaceClosed, this);
    EventNotifier::Get()->Bind(wxEVT_EDITOR_CONFIG_CHANGED, &clStatusBar::OnEditorSettingsChanged, this);
    EventNotifier::Get()->Bind(wxEVT_GOTO_ANYTHING_SHOWING, &clStatusBar::OnGotoAnythingShowing, this);
    EventNotifier::Get()->Bind(wxEVT_GOTO_ANYTHING_SELECTED, &clStatusBar::OnActionSelected, this);

    Bind(wxEVT_STATUSBAR_CLICKED, &clStatusBar::OnFieldClicked, this);

    // [spacer][buttons][main text area]..
    wxCustomStatusBarField::Ptr_t button_field(new wxCustomStatusBarControlField(this, CreatePaneButtonsToolbar()));

    // add a spacer first
    InsertField(0, wxCustomStatusBarField::Ptr_t(new wxCustomStatusBarSpacerField(this, 10)));

    InsertField(1, button_field);

    // At the left: the state of the project. The fields are as wide as their content
    const int max_width = clTheme::Scale(260);
    const auto new_bitmap_field = [this, max_width]() {
        return wxCustomStatusBarField::Ptr_t(new wxCustomStatusBarBitmapField(this, max_width));
    };
    const auto new_text_field = [this]() {
        return wxCustomStatusBarField::Ptr_t(new wxCustomStatusBarFieldText(this, 0));
    };
    STATUSBAR_SCM_IDX = InsertField(2, new_bitmap_field());
    STATUSBAR_ERRORS_IDX = InsertField(3, new_bitmap_field());
    STATUSBAR_WARNINGS_IDX = InsertField(4, new_bitmap_field());
    STATUSBAR_DEBUGGER_IDX = InsertField(5, new_bitmap_field());

    auto* indicator = new IndicatorPanel(this);
    auto control = new wxCustomStatusBarControlField(this, indicator);
    control->SetSize(wxSize(GetTextExtent("Building Building").GetWidth(), wxNOT_FOUND));
    indicator->Hide();
    STATUSBAR_ANIMATION_COL_IDX = InsertField(6, wxCustomStatusBarField::Ptr_t(control));
    STATUSBAR_ICON_COL_IDX = InsertField(7, new_bitmap_field());

    // The messages use the space between the two sides. At the right: the state of the file
    STATUSBAR_LINE_COL_IDX = AddField(new_text_field());
    STATUSBAR_WHITESPACE_INFO_IDX = AddField(new_text_field());
    STATUSBAR_ENCODING_COL_IDX = AddField(new_text_field());
    STATUSBAR_EOL_COL_IDX = AddField(new_text_field());
    STATUSBAR_LANG_COL_IDX = AddField(new_text_field());
    AddSpacer(10);

    EventNotifier::Get()->Bind(wxEVT_DEBUG_STARTED, &clStatusBar::OnDebugStarted, this);
    EventNotifier::Get()->Bind(wxEVT_DEBUG_ENDED, &clStatusBar::OnDebugEnded, this);
    EventNotifier::Get()->Bind(wxEVT_BITMAPS_UPDATED, &clStatusBar::OnBitmapsUpdated, this);
    LoadBitmaps();
    CallAfter(&clStatusBar::DoUpdateHeight);
}

clStatusBar::~clStatusBar()
{
    EventNotifier::Get()->Unbind(wxEVT_ACTIVE_EDITOR_CHANGED, &clStatusBar::OnPageChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_CL_THEME_CHANGED, &clStatusBar::OnThemeChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_CMD_PAGE_CHANGED, &clStatusBar::OnPageChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_ALL_EDITORS_CLOSED, &clStatusBar::OnAllEditorsClosed, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILD_STARTED, &clStatusBar::OnBuildStarted, this);
    EventNotifier::Get()->Unbind(wxEVT_BUILD_ENDED, &clStatusBar::OnBuildEnded, this);
    EventNotifier::Get()->Unbind(wxEVT_WORKSPACE_CLOSED, &clStatusBar::OnWorkspaceClosed, this);
    EventNotifier::Get()->Unbind(wxEVT_EDITOR_CONFIG_CHANGED, &clStatusBar::OnEditorSettingsChanged, this);
    EventNotifier::Get()->Unbind(wxEVT_GOTO_ANYTHING_SHOWING, &clStatusBar::OnGotoAnythingShowing, this);
    EventNotifier::Get()->Unbind(wxEVT_GOTO_ANYTHING_SELECTED, &clStatusBar::OnActionSelected, this);
    EventNotifier::Get()->Unbind(wxEVT_DEBUG_STARTED, &clStatusBar::OnDebugStarted, this);
    EventNotifier::Get()->Unbind(wxEVT_DEBUG_ENDED, &clStatusBar::OnDebugEnded, this);
    EventNotifier::Get()->Unbind(wxEVT_BITMAPS_UPDATED, &clStatusBar::OnBitmapsUpdated, this);
    Unbind(wxEVT_STATUSBAR_CLICKED, &clStatusBar::OnFieldClicked, this);
}

void clStatusBar::OnBitmapsUpdated(clCommandEvent& event)
{
    event.Skip();
    LoadBitmaps();
    DoUpdateHeight();
}

void clStatusBar::LoadBitmaps()
{
    BitmapLoader* images = clGetManager()->GetStdIcons();
    m_bmpBuildError = images->LoadBitmap("error");
    m_bmpBuildWarnings = images->LoadBitmap("warning");
    m_paneButtons->SetToolBitmap(XRCID("sidebar-button"), images->LoadBitmap("sidebar"));
    m_paneButtons->SetToolBitmap(XRCID("bottombar-button"), images->LoadBitmap("bottombar"));
    m_paneButtons->SetToolBitmap(XRCID("secondary-sidebar-button"), images->LoadBitmap("secondary-sidebar"));
    UpdateProblems();
}

void clStatusBar::SetProblems(int errors, int warnings)
{
    if (errors != m_errors || warnings != m_warnings) {
        m_errors = errors;
        m_warnings = warnings;
        UpdateProblems();
    }
}

void clStatusBar::UpdateProblems()
{
    const auto update = [this](size_t index, const wxBitmap& bitmap, int count) {
        auto* field = GetField(index)->Cast<wxCustomStatusBarBitmapField>();
        CHECK_PTR_RET(field);
        field->SetBitmap(bitmap);
        field->SetLabel(wxString() << count);
        field->SetTooltip(wxString::Format(_("Errors: %d, warnings: %d\nClick to view"), m_errors, m_warnings));
        field->SetClickable(true);
    };
    update(STATUSBAR_ERRORS_IDX, m_bmpBuildError, m_errors);
    update(STATUSBAR_WARNINGS_IDX, m_bmpBuildWarnings, m_warnings);
    Refresh();
}

void clStatusBar::OnDebugStarted(clDebugEvent& event)
{
    event.Skip();
    auto* field = GetField(STATUSBAR_DEBUGGER_IDX)->Cast<wxCustomStatusBarBitmapField>();
    CHECK_PTR_RET(field);
    m_debugging = true;
    field->SetBitmap(clGetManager()->GetStdIcons()->LoadBitmap("start-debugger"));
    field->SetLabel(_("Debugging"));
    field->SetTooltip(_("A program is being debugged\nClick to show the debugger"));
    field->SetClickable(true);
    Refresh();
}

void clStatusBar::OnDebugEnded(clDebugEvent& event)
{
    event.Skip();
    auto* field = GetField(STATUSBAR_DEBUGGER_IDX)->Cast<wxCustomStatusBarBitmapField>();
    CHECK_PTR_RET(field);
    m_debugging = false;
    field->SetBitmap(wxNullBitmap);
    field->SetLabel(wxEmptyString);
    field->SetClickable(false);
    Refresh();
}

void clStatusBar::SetMessage(const wxString& message, int secondsToLive) { SetText(message, secondsToLive); }

void clStatusBar::OnPageChanged(wxCommandEvent& event)
{
    event.Skip();
    DoUpdateView();
}

void clStatusBar::OnThemeChanged(wxCommandEvent& event)
{
    event.Skip();
    DoUpdateColour();
    DoUpdateHeight();
}

void clStatusBar::DoUpdateHeight()
{
    const int text_height = GetTextExtent("Tp").GetHeight() + clTheme::Get(clThemeSize::kPadding);
    const int height = std::max(text_height, clTheme::Get(clThemeSize::kButton));
    if (GetSize().GetHeight() != height) {
        SetMinSize(wxSize(wxDefaultCoord, height));
        SetSize(wxDefaultCoord, wxDefaultCoord, wxDefaultCoord, height);
        GetParent()->SendSizeEvent();
    }
}

void clStatusBar::DoUpdateColour()
{
    IEditor* editor = m_mgr->GetActiveEditor();
    wxCustomStatusBarArt::Ptr_t art(nullptr);
    if (editor) {
        wxColour bgColour = editor->GetCtrl()->StyleGetBackground(0);
        if (DrawingUtils::IsDark(bgColour)) {
            // Using dark theme background
            art.reset(new clStatusBarArtNormal("Normal"));
            SetArt(art);
        } else {
            art.reset(new clStatusBarArtNormal("Normal"));
            SetArt(art);
        }
    } else {
        // Non editor, set "normal" art
        art.reset(new clStatusBarArtNormal("Normal"));
        SetArt(art);
    }
    Refresh();
}

void clStatusBar::SetLanguage(const wxString& lang)
{
    // Col 2
    wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_LANG_COL_IDX);
    CHECK_PTR_RET(field);

    field->Cast<wxCustomStatusBarFieldText>()->SetText(GetLanguageLabel(lang));
    SetFieldAction(field, lang.empty() ? wxString() : _("Change the language or the colour theme"));
}

void clStatusBar::SetLinePosColumn(const wxString& lineCol) { CallAfter(&clStatusBar::DoSetLinePosColumn, lineCol); }

void clStatusBar::DoSetLinePosColumn(const wxString& message)
{
    wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_LINE_COL_IDX);
    CHECK_PTR_RET(field);

    auto line_col_text = field->Cast<wxCustomStatusBarFieldText>();
    if (line_col_text->GetText() != message) {
        // new message, set it
        field->Cast<wxCustomStatusBarFieldText>()->SetText(message);
        SetFieldAction(field, message.empty() ? wxString() : _("Go to line"));
    }
}

void clStatusBar::OnAllEditorsClosed(wxCommandEvent& event)
{
    event.Skip();
    Clear();
}

void clStatusBar::Clear()
{
    SetMessage("");
    SetText("");
    SetBuildBitmap(wxNullBitmap, "");
    StopAnimation();
    SetLanguage("");
    ClearWhitespaceInfo();
    SetEncoding("");
}

void clStatusBar::OnBuildEnded(clBuildEvent& event)
{
    event.Skip();
    StopAnimation();
    if (event.GetErrorCount()) {
        SetBuildBitmap(m_bmpBuildError, _("Build ended with errors\nClick to view"));
    } else if (event.GetWarningCount()) {
        SetBuildBitmap(m_bmpBuildWarnings, _("Build ended with warnings\nClick to view"));
    } else {
        SetBuildBitmap(wxNullBitmap, "");
    }
}

void clStatusBar::OnBuildStarted(clBuildEvent& event)
{
    event.Skip();
    SetBuildBitmap(wxNullBitmap, "");
    StartAnimation(50, "");
}

void clStatusBar::SetBuildBitmap(const wxBitmap& bmp, const wxString& tooltip)
{
    wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_ICON_COL_IDX);
    CHECK_PTR_RET(field);
    field->Cast<wxCustomStatusBarBitmapField>()->SetBitmap(bmp);
    field->SetTooltip(tooltip);
    field->SetClickable(bmp.IsOk());
    Refresh();
}

void clStatusBar::OnWorkspaceClosed(clWorkspaceEvent& event)
{
    event.Skip();
    Clear();
}

void clStatusBar::StartAnimation(long refreshRate, const wxString& tooltip)
{
    wxUnusedVar(tooltip);
    wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_ANIMATION_COL_IDX);
    CHECK_PTR_RET(field);
    field->Cast<wxCustomStatusBarControlField>()->GetControl<IndicatorPanel>()->Show();
    field->Cast<wxCustomStatusBarControlField>()->GetControl<IndicatorPanel>()->Start(_("Building"));
    field->SetTooltip(_("Build is in progress\nClick to view the Build Log"));
}

void clStatusBar::StopAnimation()
{
    wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_ANIMATION_COL_IDX);
    CHECK_PTR_RET(field);
    field->Cast<wxCustomStatusBarControlField>()->GetControl<IndicatorPanel>()->Stop(_("Ready"));
    field->Cast<wxCustomStatusBarControlField>()->GetControl<IndicatorPanel>()->Hide();
    field->SetTooltip("");
}

void clStatusBar::OnFieldClicked(clCommandEvent& event) { DoFieldClicked(static_cast<size_t>(event.GetInt())); }

void clStatusBar::SetWhitespaceInfo()
{
    IEditor* activeEditor = clGetManager()->GetActiveEditor();
    CHECK_PTR_RET(activeEditor);

    wxString whitespaceInfo, eolMode;
    GetWhitespaceInfo(activeEditor->GetCtrl(), whitespaceInfo, eolMode);

    {
        wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_WHITESPACE_INFO_IDX);
        CHECK_PTR_RET(field);

        field->Cast<wxCustomStatusBarFieldText>()->SetText(whitespaceInfo);
        SetFieldAction(field, _("Use tabs or spaces, convert the indentation"));
    }

    {
        wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_EOL_COL_IDX);
        CHECK_PTR_RET(field);

        field->Cast<wxCustomStatusBarFieldText>()->SetText(eolMode);
        SetFieldAction(field, _("Change the line endings"));
    }
}

void clStatusBar::SetSourceControlBitmap(const wxBitmap& bmp,
                                         const wxString& label,
                                         const wxString& outputTabName,
                                         const wxString& tooltip)
{
    m_sourceControlTabName = outputTabName;
    m_bmpSourceControl = bmp;

    wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_SCM_IDX);
    CHECK_PTR_RET(field);

    field->Cast<wxCustomStatusBarBitmapField>()->SetBitmap(m_bmpSourceControl);
    field->Cast<wxCustomStatusBarBitmapField>()->SetTooltip(tooltip);
    field->Cast<wxCustomStatusBarBitmapField>()->SetLabel(label);
    field->SetClickable(bmp.IsOk() && !outputTabName.empty());
}

void clStatusBar::ClearWhitespaceInfo()
{
    {
        wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_WHITESPACE_INFO_IDX);
        CHECK_PTR_RET(field);

        field->Cast<wxCustomStatusBarFieldText>()->SetText(wxEmptyString);
        SetFieldAction(field, wxEmptyString);
    }

    {
        wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_EOL_COL_IDX);
        CHECK_PTR_RET(field);

        field->Cast<wxCustomStatusBarFieldText>()->SetText(wxEmptyString);
        SetFieldAction(field, wxEmptyString);
    }
}

void clStatusBar::SetEncoding(const wxString& enc)
{
    // Col 2
    wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_ENCODING_COL_IDX);
    CHECK_PTR_RET(field);

    wxString ucEnc = enc.Upper();
    field->Cast<wxCustomStatusBarFieldText>()->SetText(ucEnc);
    SetFieldAction(field, enc.empty() ? wxString() : _("Change the encoding of the file"));
}

void clStatusBar::OnEditorSettingsChanged(wxCommandEvent& event)
{
    event.Skip();
    DoUpdateView();
}

void clStatusBar::DoUpdateView()
{
    DoUpdateColour();

    // Update the language
    wxString language = "text";
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (editor) {
        LexerConf::Ptr_t lexer = ColoursAndFontsManager::Get().GetLexerForFile(editor->GetFileName().GetFullPath());
        if (lexer) {
            language = lexer->GetName();
        }
    }

    SetLanguage(language);

    wxString encodingName = wxFontMapper::GetEncodingName(EditorConfigST::Get()->GetOptions()->GetFileFontEncoding());
    SetEncoding(encodingName);
    SetWhitespaceInfo();
}

void clStatusBar::DoFieldClicked(size_t fieldIndex)
{
    if (fieldIndex == STATUSBAR_LINE_COL_IDX) {
        if (m_mgr->GetActiveEditor()) {
            wxCommandEvent evt(wxEVT_MENU, XRCID("goto_linenumber"));
            wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(evt);
        }
    } else if (fieldIndex == STATUSBAR_SCM_IDX) {
        if (m_sourceControlTabName.IsEmpty())
            return;
        wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_SCM_IDX);
        CHECK_PTR_RET(field);
        // Open the output view only if the bitmap is valid
        if (field->Cast<wxCustomStatusBarBitmapField>()->GetBitmap().IsOk()) {
            m_mgr->ShowManagementWindow(m_sourceControlTabName, true);
        }
    } else if (fieldIndex == STATUSBAR_ICON_COL_IDX) {
        wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_ICON_COL_IDX);
        CHECK_PTR_RET(field);
        // Open the output view only if the bitmap is valid
        if (field->Cast<wxCustomStatusBarBitmapField>()->GetBitmap().IsOk()) {
            m_mgr->ToggleOutputPane("Build");
        }
    } else if (fieldIndex == STATUSBAR_ERRORS_IDX || fieldIndex == STATUSBAR_WARNINGS_IDX) {
        m_mgr->ToggleOutputPane(PROBLEMS_TAB);
    } else if (fieldIndex == STATUSBAR_DEBUGGER_IDX && m_debugging) {
        m_mgr->ShowPane(PANE_DEBUGGER, true);
    } else if (fieldIndex == STATUSBAR_ANIMATION_COL_IDX) {
        m_mgr->ToggleOutputPane("Build");
    } else if (fieldIndex == STATUSBAR_ENCODING_COL_IDX) {
        // Show encoding menu
        wxMenu menu;
        wxFontEncoding fontEnc;
        OptionsConfigPtr options = EditorConfigST::Get()->GetOptions();
        size_t iEncCnt = wxFontMapper::GetSupportedEncodingsCount();
        std::map<int, wxString> encodingMenuItems;
        for (size_t i = 0; i < iEncCnt; i++) {
            fontEnc = wxFontMapper::GetEncoding(i);
            if (wxFONTENCODING_SYSTEM == fontEnc) { // skip system, it is changed to UTF-8 in optionsconfig
                continue;
            }

            wxString encodingName = wxFontMapper::GetEncodingName(fontEnc);
            wxMenuItem* itemEnc = menu.Append(wxID_ANY, encodingName, "", wxITEM_CHECK);
            itemEnc->Check(fontEnc == options->GetFileFontEncoding());
            encodingMenuItems.insert(std::make_pair(itemEnc->GetId(), encodingName));
        }
        int selectedId = GetPopupMenuSelectionFromUser(menu);
        if (encodingMenuItems.count(selectedId) == 0)
            return;

        // Change the encoding
        wxString selectedEncodingName = encodingMenuItems.find(selectedId)->second;
        ::clSetEditorFontEncoding(selectedEncodingName);
        // Update the status bar
        SetEncoding(selectedEncodingName);

    } else if (fieldIndex == STATUSBAR_LANG_COL_IDX) {
        if (m_mgr->GetActiveEditor()) {
            wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_LANG_COL_IDX);
            CHECK_PTR_RET(field);

            IEditor* editor = m_mgr->GetActiveEditor();
            LexerConf::Ptr_t lexer = ColoursAndFontsManager::Get().GetLexerForFile(editor->GetFileName().GetFullPath());
            if (lexer) {
                wxMenu menu;
                wxMenu* themesMenu = new wxMenu();
                wxMenu* langMenu = new wxMenu();

                // Create the themes menu
                std::map<int, wxString> themesMap;
                std::map<int, wxString> langsMap;
                wxArrayString themesArr = ColoursAndFontsManager::Get().GetAvailableThemesForLexer(lexer->GetName());
                for (size_t i = 0; i < themesArr.size(); ++i) {
                    wxMenuItem* itemTheme = themesMenu->Append(wxID_ANY, themesArr.Item(i), "", wxITEM_CHECK);
                    itemTheme->Check(themesArr.Item(i) == lexer->GetThemeName());
                    themesMap.insert(std::make_pair(itemTheme->GetId(), themesArr.Item(i)));
                }

                // Create the language menu
                wxArrayString langs = ColoursAndFontsManager::Get().GetAllLexersNames();
                for (size_t i = 0; i < langs.size(); ++i) {
                    wxMenuItem* itemLang = langMenu->Append(wxID_ANY, langs.Item(i), "", wxITEM_CHECK);
                    itemLang->Check(langs.Item(i) == lexer->GetName());
                    langsMap.insert(std::make_pair(itemLang->GetId(), langs.Item(i)));
                }
                menu.Append(wxID_ANY, _("Language"), langMenu);
                menu.Append(wxID_ANY, _("Colour Themes"), themesMenu);
                int selectedId = GetPopupMenuSelectionFromUser(menu);
                if (themesMap.count(selectedId)) {
                    // change the colour theme
                    wxBusyCursor bc;
                    clThemeManager::Get().SetEditorScheme(themesMap.find(selectedId)->second);

                } else if (langsMap.count(selectedId)) {
                    // change the syntax highlight for the file
                    wxBusyCursor bc;
                    editor->SetSyntaxHighlight(langsMap.find(selectedId)->second);
                    SetLanguage(langsMap.find(selectedId)->second);
                }
            }
        }
    } else if (fieldIndex == STATUSBAR_WHITESPACE_INFO_IDX) {
        if (m_mgr->GetActiveEditor()) {
            // show a popup menu when clicking on the TABS/SPACES
            // field
            wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_WHITESPACE_INFO_IDX);
            CHECK_PTR_RET(field);
            wxStyledTextCtrl* stc = m_mgr->GetActiveEditor()->GetCtrl();
            wxMenu menu;
            wxMenuItem* idConvertToTabs = menu.Append(wxID_ANY, _("Convert Indentations to Tabs"));
            wxMenuItem* idConvertToSpaces = menu.Append(wxID_ANY, _("Convert Indentations to Spaces"));
            menu.AppendSeparator();
            wxMenuItem* idUseTabs = menu.Append(wxID_ANY, _("Use Tabs"), "", wxITEM_CHECK);
            wxMenuItem* idUseSpaces = menu.Append(wxID_ANY, _("Use Spaces"), "", wxITEM_CHECK);

            // Check the proper tabs vs spaces option
            menu.Check(idUseSpaces->GetId(), !stc->GetUseTabs());
            menu.Check(idUseTabs->GetId(), stc->GetUseTabs());
            int selectedId = GetPopupMenuSelectionFromUser(menu);
            if (selectedId == wxID_NONE)
                return;

            if (selectedId == idConvertToTabs->GetId()) {
                wxCommandEvent evt(wxEVT_MENU, XRCID("convert_indent_to_tabs"));
                wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(evt);
            } else if (selectedId == idConvertToSpaces->GetId()) {
                wxCommandEvent evt(wxEVT_MENU, XRCID("convert_indent_to_spaces"));
                wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(evt);
            } else if (selectedId == idUseSpaces->GetId()) {
                stc->SetUseTabs(false);

                // Update the configuration
                OptionsConfigPtr options = EditorConfigST::Get()->GetOptions();
                options->SetIndentUsesTabs(false);
                EditorConfigST::Get()->SetOptions(options);

            } else if (selectedId == idUseTabs->GetId()) {
                stc->SetUseTabs(true);

                // Update the configuration
                OptionsConfigPtr options = EditorConfigST::Get()->GetOptions();
                options->SetIndentUsesTabs(true);
                EditorConfigST::Get()->SetOptions(options);
            }
            SetWhitespaceInfo();
        }
    } else if (fieldIndex == STATUSBAR_EOL_COL_IDX) {
        if (m_mgr->GetActiveEditor()) {
            // show a popup menu
            wxCustomStatusBarField::Ptr_t field = GetField(STATUSBAR_EOL_COL_IDX);
            CHECK_PTR_RET(field);

            wxStyledTextCtrl* stc = m_mgr->GetActiveEditor()->GetCtrl();
            wxMenu menu;

            wxMenuItem* idDisplayEOL = menu.Append(wxID_ANY, _("Display EOL"), "", wxITEM_CHECK);
            menu.AppendSeparator();

            wxMenuItem* idUseLf = menu.Append(wxID_ANY, _("Use Linux Format (LF)"), "", wxITEM_CHECK);
            wxMenuItem* idUseCrLf = menu.Append(wxID_ANY, _("Use Windows Format (CRLF)"), "", wxITEM_CHECK);
            menu.AppendSeparator();

            wxMenuItem* idConvertToCrLF = menu.Append(wxID_ANY, _("Convert to Windows Format"));
            wxMenuItem* idConvertToLf = menu.Append(wxID_ANY, _("Convert to Linux Format"));

            // Check the proper tabs vs spaces option
            menu.Check(idUseLf->GetId(), stc->GetEOLMode() == wxSTC_EOL_LF);
            menu.Check(idUseCrLf->GetId(), stc->GetEOLMode() == wxSTC_EOL_CRLF);
            menu.Check(idDisplayEOL->GetId(), stc->GetViewEOL());

            int selectedId = GetPopupMenuSelectionFromUser(menu);
            if (selectedId == wxID_NONE)
                return;

            if (selectedId == idConvertToCrLF->GetId()) {
                // This will also change the EOL mode to CRLF
                wxCommandEvent evt(wxEVT_MENU, XRCID("convert_eol_win"));
                wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(evt);
            } else if (selectedId == idConvertToLf->GetId()) {
                // This will also change the EOL mode to LF
                wxCommandEvent evt(wxEVT_MENU, XRCID("convert_eol_unix"));
                wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(evt);
            } else if (selectedId == idUseLf->GetId()) {
                stc->SetEOLMode(wxSTC_EOL_LF);
            } else if (selectedId == idUseCrLf->GetId()) {
                stc->SetEOLMode(wxSTC_EOL_CRLF);
            } else if (selectedId == idDisplayEOL->GetId()) {
                wxCommandEvent evt(wxEVT_MENU, XRCID("display_eol"));
                evt.SetInt(stc->GetViewEOL() ? 0 : 1);
                wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(evt);
            }

            // Update the whitespace info
            CallAfter(&clStatusBar::SetWhitespaceInfo);
        }
    }
}

void clStatusBar::OnGotoAnythingShowing(clGotoEvent& e)
{
    e.Skip();
    const wxBitmap& defaultBitmap = clGetManager()->GetStdIcons()->LoadBitmap("colour-pallette");
    m_gotoAnythingTableSyntax.clear();
    m_gotoAnythingTableThemes.clear();
    // Get list of languages
    wxArrayString langs = ColoursAndFontsManager::Get().GetAllLexersNames();
    for (size_t i = 0; i < langs.size(); ++i) {
        wxString text;
        text << _("Set Syntax: ") << langs.Item(i);
        m_gotoAnythingTableSyntax[text] = langs.Item(i);
        clGotoEntry entry(text, "", wxID_ANY);
        e.GetEntries().push_back(entry);
    }

    wxArrayString themes = ColoursAndFontsManager::Get().GetAllThemes();
    for (size_t i = 0; i < themes.size(); ++i) {
        wxString text;
        text << _("Select Theme: ") << themes.Item(i);
        m_gotoAnythingTableThemes[text] = themes.Item(i);
        clGotoEntry entry(text, "", wxID_ANY);
        entry.SetBitmap(defaultBitmap);
        e.GetEntries().push_back(entry);
    }
}

void clStatusBar::OnActionSelected(clGotoEvent& e)
{
    e.Skip();
    const clGotoEntry& entry = e.GetEntry();
    const wxString& desc = entry.GetDesc();
    if (m_gotoAnythingTableSyntax.count(desc)) {
        IEditor* editor = clGetManager()->GetActiveEditor();
        CHECK_PTR_RET(editor);
        wxBusyCursor bc;
        const wxString& lang = m_gotoAnythingTableSyntax[desc];

        editor->SetSyntaxHighlight(lang);
        SetLanguage(lang);
    } else if (m_gotoAnythingTableThemes.count(desc)) {
        clThemeManager::Get().SetEditorScheme(m_gotoAnythingTableThemes[desc]);
    }
}

wxAuiToolBar* clStatusBar::CreatePaneButtonsToolbar()
{
    wxAuiToolBar* toolbar = new wxAuiToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTB_NODIVIDER);
    toolbar->SetArtProvider(new clAuiToolBarArt());

    BitmapLoader* images = clGetManager()->GetStdIcons();
    toolbar->AddTool(
        XRCID("sidebar-button"), _("Show sidebar"), images->LoadBitmap("sidebar"), _("Show sidebar"), wxITEM_CHECK);
    toolbar->AddTool(XRCID("bottombar-button"),
                     _("Show output pane"),
                     images->LoadBitmap("bottombar"),
                     _("Show output pane"),
                     wxITEM_CHECK);
    toolbar->AddTool(XRCID("secondary-sidebar-button"),
                     _("Show secondary sidebar"),
                     images->LoadBitmap("secondary-sidebar"),
                     _("Show secondary sidebar"),
                     wxITEM_CHECK);
    toolbar->Realize();

    toolbar->Bind(wxEVT_TOOL, &clStatusBar::OnSidebar, this, XRCID("sidebar-button"));
    toolbar->Bind(wxEVT_UPDATE_UI, &clStatusBar::OnSidebarUI, this, XRCID("sidebar-button"));
    toolbar->Bind(wxEVT_TOOL, &clStatusBar::OnBottombar, this, XRCID("bottombar-button"));
    toolbar->Bind(wxEVT_UPDATE_UI, &clStatusBar::OnBottombarUI, this, XRCID("bottombar-button"));
    toolbar->Bind(wxEVT_TOOL, &clStatusBar::OnSecondarySidebar, this, XRCID("secondary-sidebar-button"));
    toolbar->Bind(wxEVT_UPDATE_UI, &clStatusBar::OnSecondarySidebarUI, this, XRCID("secondary-sidebar-button"));
    m_paneButtons = toolbar;
    return toolbar;
}

void clStatusBar::OnSecondarySidebarUI(wxUpdateUIEvent& event)
{
    wxAuiPaneInfo& info = clGetManager()->GetDockingManager()->GetPane(SECONDARY_SIDEBAR);
    if (info.IsOk()) {
        event.Check(info.IsShown());
    }
}

void clStatusBar::OnSecondarySidebar(wxCommandEvent& event)
{
    wxUnusedVar(event);
    wxAuiPaneInfo& info = clGetManager()->GetDockingManager()->GetPane(SECONDARY_SIDEBAR);
    CHECK_COND_RET(info.IsOk());

    if (!info.IsShown()) {
        clGetManager()->ShowPane(SECONDARY_SIDEBAR, true);
    } else {
        clGetManager()->ShowPane(SECONDARY_SIDEBAR, false);
    }
}

void clStatusBar::OnSidebarUI(wxUpdateUIEvent& event)
{
    wxAuiPaneInfo& info = clGetManager()->GetDockingManager()->GetPane(PANE_LEFT_SIDEBAR);
    if (info.IsOk()) {
        event.Check(info.IsShown());
    }
}

void clStatusBar::OnSidebar(wxCommandEvent& event)
{
    wxUnusedVar(event);
    clGetManager()->ToggleSidebarPane();
}

void clStatusBar::OnBottombarUI(wxUpdateUIEvent& event)
{
    wxAuiPaneInfo& info = clGetManager()->GetDockingManager()->GetPane(PANE_OUTPUT);
    if (info.IsOk()) {
        event.Check(info.IsShown());
    }
}

void clStatusBar::OnBottombar(wxCommandEvent& event)
{
    wxUnusedVar(event);
    clGetManager()->ToggleOutputPane();
}
