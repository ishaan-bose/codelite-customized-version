#include "wxCodeCompletionBox.h"

#include "ColoursAndFontsManager.h"
#include "CompletionMatcher.hpp"
#include "Cxx/CxxTemplateFunction.h"
#include "LSP/LSPManager.hpp"
#include "StringUtils.h"
#include "Theme/clTheme.hpp"
#include "WindowUtils.hpp"
#include "bitmap_loader.h"
#include "cc_box_tip_window.h"
#include "clSnippetManager.hpp"
#include "cl_command_event.h"
#include "codelite_events.h"
#include "drawingutils.h"
#include "event_notifier.h"
#include "file_logger.h"
#include "fileextmanager.h"
#include "globals.h"
#include "ieditor.h"
#include "imanager.h"
#include "macros.h"
#include "wxCodeCompletionBoxManager.h"

#include <algorithm>
#include <functional>
#include <unordered_map>
#include <wx/app.h>
#include <wx/dataview.h>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/dcgraph.h>
#include <wx/dcmemory.h>
#include <wx/display.h>
#include <wx/font.h>
#include <wx/settings.h>
#include <wx/stc/stc.h>
#include <wx/wupdlock.h>

const size_t MAX_TOOLTIP_SIZE = 1 << 10; // 1KB

namespace
{
/// Move the selection of the list by `delta` rows. It stops at the first and at the last row
void MoveSelection(wxDataViewListCtrl* list, int delta)
{
    const int count = static_cast<int>(list->GetItemCount());
    if (count == 0) {
        return;
    }
    const int current = list->GetSelectedRow();
    const int row = current == wxNOT_FOUND ? 0 : std::clamp(current + delta, 0, count - 1);
    list->SelectRow(row);
    list->EnsureVisible(list->RowToItem(row));
}

/// The number of rows that a Page Up and a Page Down move
int RowsPerPage(wxDataViewListCtrl* list)
{
    // Some ports do not know it
    constexpr int kDefaultRowsPerPage = 10;
    const int rows = list->GetCountPerPage();
    return std::max(1, (rows == wxNOT_FOUND ? kDefaultRowsPerPage : rows) - 1);
}

constexpr int kTextColumn = 0;
constexpr int kKindColumn = 1;

/// The kind column is as wide as the longest word in it, the text column takes the rest of the width of the control
/// (but the scroll bar)
void FitColumnsToView(wxDataViewListCtrl* list, int kind_width)
{
    if (list->GetColumnCount() == 0) {
        return;
    }
    const int width = list->GetClientSize().x - wxSystemSettings::GetMetric(wxSYS_VSCROLL_X, list) - kind_width;
    if (width > 0) {
        list->GetColumn(kTextColumn)->SetWidth(width);
        list->GetColumn(kKindColumn)->SetWidth(kind_width);
    }
}

/// The word that is shown for the kind of a language server entry
wxString GetLSPKindName(int kind, bool is_cxx)
{
    switch (kind) {
    case LSP::CompletionItem::kKindMethod:
        return _("method");
    case LSP::CompletionItem::kKindFunction:
        return _("function");
    case LSP::CompletionItem::kKindConstructor:
        return _("constructor");
    case LSP::CompletionItem::kKindField:
        return is_cxx ? _("member") : _("field");
    case LSP::CompletionItem::kKindVariable:
        return _("variable");
    case LSP::CompletionItem::kKindClass:
        return _("class");
    case LSP::CompletionItem::kKindInterface:
        // clangd uses it for `using` and `typedef`
        return is_cxx ? _("type") : _("interface");
    case LSP::CompletionItem::kKindModule:
        return is_cxx ? _("namespace") : _("module");
    case LSP::CompletionItem::kKindProperty:
        return _("property");
    case LSP::CompletionItem::kKindUnit:
        return _("unit");
    case LSP::CompletionItem::kKindValue:
        return _("value");
    case LSP::CompletionItem::kKindEnum:
        return _("enum");
    case LSP::CompletionItem::kKindKeyword:
        return _("keyword");
    case LSP::CompletionItem::kKindSnippet:
        return _("snippet");
    case LSP::CompletionItem::kKindColor:
        return _("colour");
    case LSP::CompletionItem::kKindFile:
        return _("file");
    case LSP::CompletionItem::kKindReference:
        return is_cxx ? _("using") : _("reference");
    case LSP::CompletionItem::kKindFolder:
        return _("folder");
    case LSP::CompletionItem::kKindEnumMember:
        return _("enum value");
    case LSP::CompletionItem::kKindConstant:
        // clangd uses it for the macros
        return is_cxx ? _("macro") : _("constant");
    case LSP::CompletionItem::kKindStruct:
        return _("struct");
    case LSP::CompletionItem::kKindEvent:
        return _("event");
    case LSP::CompletionItem::kKindOperator:
        return _("operator");
    case LSP::CompletionItem::kKindTypeParameter:
        return _("type parameter");
    default:
        return wxEmptyString;
    }
}

/// clangd has blocks for the statements (`for`, `if`...), but only the keyword for the types. Add a block after the
/// keyword
void AddCxxBlock(wxCodeCompletionBoxEntry::Vec_t& entries, const wxString& keyword)
{
    static const std::unordered_map<wxString, std::pair<wxString, wxString>> blocks = {
        {"class", {"class name { }", "class ${1:name}\n{\npublic:\n\t$0\n};"}},
        {"struct", {"struct name { }", "struct ${1:name} {\n\t$0\n};"}},
        {"enum", {"enum class name { }", "enum class ${1:name} {\n\t$0\n};"}},
    };
    const auto where = blocks.find(keyword);
    if (where == blocks.end()) {
        return;
    }

    const auto keyword_entry = entries.back();
    auto block = wxCodeCompletionBoxEntry::New(where->second.first, keyword_entry->GetImgIndex());
    block->SetKindName(_("snippet"));
    block->SetInsertText(where->second.second);
    block->SetInsertRange(keyword_entry->GetInsertRange());
    block->SetFilterText(keyword);
    block->SetIsLSPSnippet(true);
    entries.push_back(block);
}

/// The word that is shown for the kind of a ctags entry
wxString GetTagKindName(const wxString& kind)
{
    if (kind == "prototype") {
        return _("function");
    } else if (kind == "enumerator") {
        return _("enum value");
    } else if (kind == "cenum") {
        return _("enum");
    } else if (kind == "cpp_keyword") {
        return _("keyword");
    }
    return kind;
}
} // namespace

wxCodeCompletionBox::BmpVec_t wxCodeCompletionBox::m_defaultBitmaps;
thread_local bool strip_html_tags = false;

wxCodeCompletionBox::wxCodeCompletionBox(wxWindow* parent, wxEvtHandler* eventObject, size_t flags)
    : wxCodeCompletionBoxBase(parent)
    , m_stc(nullptr)
    , m_startPos(wxNOT_FOUND)
    , m_eventObject(eventObject)
    , m_tipWindow(nullptr)
    , m_flags(flags)
{
    m_tooltipTimer = new wxTimer(this);
    Bind(wxEVT_TIMER, &wxCodeCompletionBox::OnTooltipWindowTimer, this, m_tooltipTimer->GetId());
    EventNotifier::Get()->Bind(wxEVT_LSP_COMPLETION_RESOLVED, &wxCodeCompletionBox::OnCompletionResolved, this);

    // Use the active editor's font (if any)
    wxColour bgColour;
    LexerConf::Ptr_t lexer = ColoursAndFontsManager::Get().GetLexer("c++");
    if (!lexer) {
        lexer = ColoursAndFontsManager::Get().GetLexer("text");
    }
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (editor) {
        bgColour = editor->GetCtrl()->StyleGetBackground(0);
    } else {
        bgColour = clSystemSettings::GetColour(wxSYS_COLOUR_3DSHADOW);
    }

    // bool isDark = DrawingUtils::IsDark(bgColour);
    clColours colours;
    colours.InitFromColour(bgColour);
    colours.SetSelItemBgColour(clSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT));
    colours.SetSelItemTextColour(clSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHTTEXT));
    colours.SetSelItemBgColourNoFocus(colours.GetSelItemBgColour());
    colours.SetSelItemTextColourNoFocus(colours.GetSelItemTextColour());

    SetBackgroundColour(colours.GetBorderColour());
    m_mainPanel->SetBackgroundColour(colours.GetBorderColour());
    m_ccFont = clTheme::UIFont();

    // The list is a native wxDataViewListCtrl: an icon and a text in one column. It has the colours of the editor
    m_list->SetBackgroundColour(colours.GetBgColour());
    m_list->SetForegroundColour(colours.GetItemTextColour());
    m_list->SetFont(m_ccFont);
    m_list->AppendIconTextColumn(wxEmptyString, wxDATAVIEW_CELL_INERT, wxCOL_WIDTH_DEFAULT, wxALIGN_LEFT, 0);
    m_list->AppendTextColumn(wxEmptyString, wxDATAVIEW_CELL_INERT, wxCOL_WIDTH_DEFAULT, wxALIGN_RIGHT, 0);
    ::AdjustDataViewAlternateColour(m_list);
    m_list->Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
        event.Skip();
        FitColumnsToView(m_list, m_kindColumnWidth);
    });

    // Calculate a suitable completion dialog width
    {
        wxClientDC dc(this);
        dc.SetFont(m_ccFont);

        wxSize textSize = dc.GetTextExtent(wxString('X', 70));
        SetSizeHints(textSize.GetWidth(), (textSize.GetHeight() * 10));
        SetSize(textSize.GetWidth(), (textSize.GetHeight() * 10));
    }

    // Set the default bitmap list
    BitmapLoader* bmpLoader = clGetManager()->GetStdIcons();
    m_bitmaps.push_back(bmpLoader->LoadBitmap("class")); // 0
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindClass, m_bitmaps.size() - 1});
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindConstructor, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("struct")); // 1
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindStruct, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("namespace")); // 2
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindModule, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("member_public")); // 3
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindVariable, m_bitmaps.size() - 1});
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindField, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("typedef")); // 4
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindInterface, m_bitmaps.size() - 1});
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindTypeParameter, m_bitmaps.size() - 1});
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindReference, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("member_private")); // 5
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindVariable, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("member_public")); // 6
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindVariable, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("member_protected")); // 7
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindVariable, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("function_private")); // 8
    m_bitmaps.push_back(bmpLoader->LoadBitmap("function_public"));  // 9
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindFunction, m_bitmaps.size() - 1});
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindMethod, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("function_protected")); // 10

    m_bitmaps.push_back(bmpLoader->LoadBitmap("macro")); // 11
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindText, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("enum")); // 12
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindEnum, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("enumerator")); // 13
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindEnumMember, m_bitmaps.size() - 1});
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindValue, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("mime-cpp"));    // 14
    m_bitmaps.push_back(bmpLoader->LoadBitmap("mime-h"));      // 15
    m_bitmaps.push_back(bmpLoader->LoadBitmap("mime-txt"));    // 16
    m_bitmaps.push_back(bmpLoader->LoadBitmap("cpp_keyword")); // 17
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindKeyword, m_bitmaps.size() - 1});
    m_lspCompletionItemImageIndexMap.insert({LSP::CompletionItem::kKindSnippet, m_bitmaps.size() - 1});

    m_bitmaps.push_back(bmpLoader->LoadBitmap("enum")); // 18

    InitializeDefaultBitmaps();

    m_bmpDown = wxXmlResource::Get()->LoadBitmap("cc-box-down");
    m_bmpDownEnabled = m_bmpDown.ConvertToDisabled();

    m_bmpUp = wxXmlResource::Get()->LoadBitmap("cc-box-up");
    m_bmpUpEnabled = m_bmpUp.ConvertToDisabled();
    StylePopupWindow(this);
}

wxCodeCompletionBox::~wxCodeCompletionBox()
{
    Unbind(wxEVT_TIMER, &wxCodeCompletionBox::OnTooltipWindowTimer, this, m_tooltipTimer->GetId());
    if (m_tooltipTimer) {
        m_tooltipTimer->Stop();
    }
    wxDELETE(m_tooltipTimer);
    EventNotifier::Get()->Unbind(wxEVT_LSP_COMPLETION_RESOLVED, &wxCodeCompletionBox::OnCompletionResolved, this);
    DoDestroyTipWindow();
}

void wxCodeCompletionBox::Reset(wxEvtHandler* eventObject, size_t flags)
{
    if (m_tooltipTimer) {
        m_tooltipTimer->Stop();
    }
    m_eventObject = eventObject;
    m_flags = flags;
    DoDestroyTipWindow();
    m_allEntries.clear();
    m_startPos = wxNOT_FOUND;
    m_isLSP = false;
    m_shownFilterLength = 0;
    m_nearbyWords.clear();
    m_selectionMoved = false;
    m_stc = nullptr;
    m_entries.clear();
    m_list->DeleteAllItems();
}

void wxCodeCompletionBox::ShowCompletionBox(wxStyledTextCtrl* ctrl,
                                            const wxCodeCompletionBoxEntry::Vec_t& entries,
                                            const wxSize& control_size)
{
    m_stc = ctrl;
    m_allEntries = entries;

    // Keep the start position
    if (m_startPos == wxNOT_FOUND) {
        m_startPos = m_stc->WordStartPosition(m_stc->GetCurrentPos(), true);
    }

    PrepareEntries();
    FilterResults();

    if (!(m_flags & kTriggerUser) && IsSingleExactMatch()) {
        DoDestroy();
        return;
    }

    if (m_entries.empty()) {
        // no entries to display
        DoDestroy();
        return;
    }

    DoShowCompletionBox(control_size);

    // Set the focus back to the completion control
    wxCodeCompletionBoxManager::RestoreFocus(m_stc);

    // Display the help window
    StartTooltipWindowTimer();
}

void wxCodeCompletionBox::PrepareEntries()
{
    if (m_isLSP) {
        // LSPCompletionsToEntries() sorted the entries in the order of the server. Keep it: the plugins may move
        // entries
        DoCollectNearbyWords();
        for (size_t i = 0; i < m_allEntries.size(); ++i) {
            m_allEntries[i]->m_serverIndex = static_cast<int>(i);
        }
    }

    // Fire "Showing" event
    if (!(m_flags & kNoShowingEvent)) {
        clCodeCompletionEvent ccEvent(wxEVT_CCBOX_SHOWING);
        ccEvent.SetEntries(m_allEntries);
        ccEvent.SetEventObject(this);
        ccEvent.SetWord(GetFilter());
        EventNotifier::Get()->ProcessEvent(ccEvent);
        m_allEntries.swap(ccEvent.GetEntries());
    }
    // Filter all duplicate entries from the list (based on simple string match)
    RemoveDuplicateEntries();

    if (m_isLSP) {
        const int count = static_cast<int>(m_allEntries.size());
        std::vector<std::pair<int, wxCodeCompletionBoxEntry::Ptr_t>> ranked;
        ranked.reserve(m_allEntries.size());
        for (const auto& entry : m_allEntries) {
            const int index = entry->m_serverIndex == wxNOT_FOUND ? count : entry->m_serverIndex;
            const bool is_nearby = m_nearbyWords.contains(entry->GetFilterText().ToStdString(wxConvUTF8));
            ranked.push_back({CompletionMatcher::GetRank(index, entry->GetWeight(), is_nearby), entry});
        }
        std::ranges::stable_sort(ranked, {}, [](const auto& p) { return p.first; });
        for (size_t i = 0; i < ranked.size(); ++i) {
            m_allEntries[i] = ranked[i].second;
        }
    }
    m_shownFilterLength = GetFilter().length();
}

void wxCodeCompletionBox::DoCollectNearbyWords()
{
    constexpr int kLinesAround = 50;
    m_nearbyWords.clear();
    const int line = m_stc->LineFromPosition(m_startPos);
    const int last_line = std::min(line + kLinesAround, m_stc->GetLineCount() - 1);
    const int start = m_stc->PositionFromLine(std::max(0, line - kLinesAround));

    // Skip the word that is being typed
    const int word_end = m_stc->WordEndPosition(m_startPos, true);
    const wxString text = m_stc->GetTextRange(start, m_startPos) + " " +
                          m_stc->GetTextRange(word_end, m_stc->GetLineEndPosition(last_line));

    std::string word;
    for (const char ch : text.ToStdString(wxConvUTF8) + " ") {
        if (wxIsalnum(static_cast<unsigned char>(ch)) || ch == '_' || (ch & 0x80)) {
            word += ch;
        } else if (!word.empty()) {
            m_nearbyWords.insert(word);
            word.clear();
        }
    }
}

void wxCodeCompletionBox::DoRequestEntries()
{
    IEditor* editor = clGetManager()->GetActiveEditor();
    if (editor && editor->GetCtrl() == m_stc) {
        LSP::Manager::GetInstance().CodeComplete(editor, LSP::CompletionItem::kTriggerForIncompleteCompletions);
    }
}

void wxCodeCompletionBox::UpdateEntries(const LSP::CompletionItem::Vec_t& completions, bool incomplete)
{
    const auto selected = m_list->GetSelectedRow();
    wxString selected_text;
    if (m_selectionMoved && selected != wxNOT_FOUND && static_cast<size_t>(selected) < m_entries.size()) {
        selected_text = m_entries[selected]->GetText();
    }

    m_flags = incomplete ? (m_flags | kIncomplete) : (m_flags & ~kIncomplete);
    m_isLSP = true;
    m_allEntries = LSPCompletionsToEntries(completions);
    PrepareEntries();
    DoUpdateList();

    if (selected_text.empty()) {
        return;
    }
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i]->GetText() == selected_text) {
            DoMoveSelection(static_cast<int>(i));
            break;
        }
    }
}

void wxCodeCompletionBox::DoMoveSelection(int delta)
{
    m_selectionMoved = true;
    MoveSelection(m_list, delta);
    StartTooltipWindowTimer();
}

void wxCodeCompletionBox::OnTooltipWindowTimer(wxTimerEvent& event)
{
    wxUnusedVar(event);
    if (!IsShown()) {
        DoDestroyTipWindow();
        return;
    }

    // Display the tooltip
    if (m_list->GetItemCount() == 0) {
        DoDestroyTipWindow();
    } else {
        wxDataViewItem item = m_list->GetSelection();
        CHECK_ITEM_RET(item);

        size_t index = static_cast<size_t>(m_list->GetItemData(item));

        wxString docComment;
        if (index >= m_entries.size()) {
            clWARNING() << "wxCodeCompletionBox::DoDisplayTipWindow(): Requesting tip for index:" << index
                        << ". m_entries.size():" << m_entries.size() << ". m_allEntries.size():" << m_allEntries.size()
                        << endl;
            DoDestroyTipWindow();
            return;

        } else {
            docComment = m_entries[index]->GetComment();
            if (!m_entries[index]->GetResolveJson().empty()) {
                // Ask once. The tip is shown again when the reply arrives
                m_resolvingEntry = m_entries[index];
                LSP::Manager::GetInstance().ResolveCompletion(
                    clGetManager()->GetActiveEditor(), m_resolvingEntry->GetResolveJson());
                m_resolvingEntry->SetResolveJson(wxEmptyString);
            }
        }
        docComment.Trim().Trim(false);

        if (docComment.empty()) {
            // No tip to display
            DoDestroyTipWindow();

        } else if (!docComment.IsEmpty() && docComment != m_displayedTip) {
            // destroy old tip window
            DoDestroyTipWindow();

            // Don't allow too large tooltips
            if (docComment.size() > MAX_TOOLTIP_SIZE) {
                docComment = docComment.Mid(0, MAX_TOOLTIP_SIZE);
                docComment << "** ...truncated**";
            }

            // keep the old tip
            m_displayedTip = docComment;

            // Construct a new tip window and display the tip
            m_tipWindow = new CCBoxTipWindow(EventNotifier::Get()->TopFrame(), docComment, strip_html_tags);
            m_tipWindow->PositionRelativeTo(
                this, m_stc->PointFromPosition(m_stc->GetCurrentPos()), m_stc->GetCurrentPos());

            // restore focus to the editor
            wxCodeCompletionBoxManager::RestoreFocus(m_stc);
        }
    }
}

void wxCodeCompletionBox::StartTooltipWindowTimer()
{
    if (m_tooltipTimer->IsRunning()) {
        m_tooltipTimer->Stop();
    }
    m_tooltipTimer->StartOnce(250);
}

void wxCodeCompletionBox::StcCharAdded(wxStyledTextEvent& event)
{
    event.Skip();
    if (m_flags & kAlwaysShow) {
        return;
    }

    int keychar = m_stc->GetCharAt(m_stc->PositionBefore(m_stc->GetCurrentPos()));
    if (((keychar >= 65) && (keychar <= 90)) ||  // A-Z
        ((keychar >= 97) && (keychar <= 122)) || // a-z
        ((keychar >= 48) && (keychar <= 57)) ||  // 0-9
        (keychar == 95) ||                       // _
        (keychar == 33))                         // !
    {
        // Ask for more before the update, it may destroy this box
        if (m_isLSP && (m_flags & kIncomplete)) {
            DoRequestEntries();
        }
        DoUpdateList();
    } else {
        DoDestroy();
    }
}

void wxCodeCompletionBox::StcModified(wxStyledTextEvent& event)
{
    event.Skip();
    const int type = event.GetModificationType();
    if (type & wxSTC_MOD_INSERTTEXT) {
        // A typed character is handled by StcCharAdded()
        if (event.GetLength() > 1) {
            DoUpdateList();
        }
    } else if (type & wxSTC_MOD_DELETETEXT) {
        if (m_stc->GetSelections() > 1) {
            // Scintilla deletes caret by caret: look when it is done with all of them
            CallAfter(&wxCodeCompletionBox::DoUpdateList);
            return;
        }
        if (m_stc->GetCurrentPos() < m_startPos) {
            CallAfter(&wxCodeCompletionBox::DoDestroy);
            return;
        }
        DoUpdateList();
        if (m_isLSP && GetFilter().length() < m_shownFilterLength) {
            // The entries were for a longer text, there are more now
            CallAfter(&wxCodeCompletionBox::DoRequestEntries);
        }
    }
}

void wxCodeCompletionBox::FilterResults()
{
    const std::string filter = GetFilter().ToStdString(wxConvUTF8);
    std::vector<std::pair<int, wxCodeCompletionBoxEntry::Ptr_t>> matches;
    matches.reserve(m_allEntries.size());
    for (const auto& entry : m_allEntries) {
        wxString text = entry->GetFilterText();
        text.Trim().Trim(false);
        const auto score = CompletionMatcher::Match(filter, text.ToStdString(wxConvUTF8));
        if (score.has_value()) {
            matches.push_back({*score, entry});
        }
    }

    // Entries with the same score keep their order
    std::ranges::stable_sort(matches, std::greater<>{}, [](const auto& p) { return p.first; });
    m_entries.clear();
    for (const auto& [_, entry] : matches) {
        m_entries.push_back(entry);
    }
}

bool wxCodeCompletionBox::IsSingleExactMatch()
{
    return m_entries.size() == 1 && m_entries[0]->GetText().CmpNoCase(GetFilter()) == 0 &&
           m_entries[0]->GetAdditionalEdits().empty();
}

bool wxCodeCompletionBox::IsSelectionAlreadyTyped()
{
    wxDataViewItem item = m_list->GetSelection();
    const size_t index = item.IsOk() ? static_cast<size_t>(m_list->GetItemData(item)) : m_entries.size();
    if (index >= m_entries.size()) {
        return false;
    }
    const auto& entry = m_entries[index];
    return !entry->IsSnippet() && !entry->IsLSPSnippet() && entry->GetAdditionalEdits().empty() &&
           entry->GetInsertText() == GetFilter();
}

bool wxCodeCompletionBox::IsFieldComplete()
{
    if (m_selectionMoved) {
        return false;
    }
    wxDataViewItem item = m_list->GetSelection();
    const size_t index = item.IsOk() ? static_cast<size_t>(m_list->GetItemData(item)) : m_entries.size();
    // A new name, for example of a class, must not be replaced with an entry that only has the same letters
    return index >= m_entries.size() || IsSelectionAlreadyTyped() ||
           !m_entries[index]->GetFilterText().Lower().StartsWith(GetFilter().Lower());
}

void wxCodeCompletionBox::InsertSelection(wxCodeCompletionBoxEntry::Ptr_t entry)
{
    if (m_stc) {
        wxCodeCompletionBoxEntry::Ptr_t match = entry;
        if (match == nullptr) {
            wxDataViewItem item = m_list->GetSelection();
            CHECK_PTR_RET(item);
            size_t index = static_cast<size_t>(m_list->GetItemData(item));
            match = m_entries[index];
        }

        // The text of the editor is about to change, and the list must not follow it
        Hide();

        // Let the owner override the default behaviour
        clCodeCompletionEvent e(wxEVT_CCBOX_SELECTION_MADE);
        e.SetWord(match->GetInsertText());
        e.SetEventObject(m_eventObject);
        e.SetEntry(match);
        if (!EventNotifier::Get()->ProcessEvent(e)) {
            // execute the default behaviour
            if (match->m_tag && match->m_tag->IsTemplateFunction()) {
                CxxTemplateFunction tf(match->m_tag);
                if (!tf.CanTemplateArgsDeduced()) {
                    // Insert a template function
                    wxCodeCompletionBoxManager::Get().InsertSelectionTemplateFunction(match->GetText());
                    return;
                }
            }
            wxCodeCompletionBoxManager::Get().InsertSelection(match, true);
        }
    }
}

wxCodeCompletionBoxEntry::Vec_t wxCodeCompletionBox::TagsToEntries(const TagEntryPtrVector_t& tags)
{
    wxCodeCompletionBoxEntry::Vec_t entries;
    for (size_t i = 0; i < tags.size(); ++i) {
        TagEntryPtr tag = tags[i];
        wxCodeCompletionBoxEntry::Ptr_t entry = TagToEntry(tag);
        entries.push_back(entry);
    }
    return entries;
}

int wxCodeCompletionBox::GetImageId(TagEntryPtr entry)
{
    wxString kind = entry->GetKind();
    wxString access = entry->GetAccess();
    if (kind == wxT("class"))
        return 0;
    if (kind == wxT("struct"))
        return 1;
    if (kind == wxT("namespace"))
        return 2;
    if (kind == wxT("variable"))
        return 3;
    if (kind == wxT("typedef"))
        return 4;
    if (kind == wxT("member") && access.Contains(wxT("private")))
        return 5;
    if (kind == wxT("member") && access.Contains(wxT("public")))
        return 6;
    if (kind == wxT("member") && access.Contains(wxT("protected")))
        return 7;
    // member with no access? (maybe part of namespace??)
    if (kind == wxT("member"))
        return 6;
    if ((kind == wxT("function") || kind == wxT("prototype")) && access.Contains(wxT("private")))
        return 8;
    if ((kind == wxT("function") || kind == wxT("prototype")) && (access.Contains(wxT("public")) || access.IsEmpty()))
        return 9;
    if ((kind == wxT("function") || kind == wxT("prototype")) && access.Contains(wxT("protected")))
        return 10;
    if (kind == wxT("macro"))
        return 11;
    if (kind == wxT("enum"))
        return 12;
    if (kind == wxT("enumerator"))
        return 13;
    if (kind == wxT("cpp_keyword"))
        return 17;
    if (kind == "cenum")
        return 18;
    return wxNOT_FOUND;
}

void wxCodeCompletionBox::ShowCompletionBox(wxStyledTextCtrl* ctrl,
                                            const TagEntryPtrVector_t& tags,
                                            const wxSize& control_size)
{
    ShowCompletionBox(ctrl, TagsToEntries(tags), control_size);
}

void wxCodeCompletionBox::DoUpdateList()
{
    m_selectionMoved = false;
    FilterResults();

    // If there a single entry exact match hide the cc box
    if (IsSingleExactMatch()) {
        CallAfter(&wxCodeCompletionBox::DoDestroy);
        return;
    }

    if (!GetFilter().empty() && (m_entries.empty() && !m_allEntries.empty())) {
        if (m_isLSP) {
            // Nothing matches. If the server has more entries, they were requested already
            DoDestroy();
            return;
        }
        // the CC might not reported all possible matches
        // (we have a limit to the number of matches we display)
        // trigger another CC action
        wxCommandEvent event(wxEVT_MENU, XRCID("complete_word"));
        wxTheApp->GetTopWindow()->GetEventHandler()->AddPendingEvent(event);
        DoDestroy();
    } else {
        StartTooltipWindowTimer();
        DoPopulateList();
    }
}

wxCodeCompletionBoxEntry::Ptr_t wxCodeCompletionBox::TagToEntry(TagEntryPtr tag)
{
    wxString text = tag->GetDisplayName().Trim().Trim(false);
    int imgIndex = GetImageId(tag);
    wxCodeCompletionBoxEntry::Ptr_t entry = wxCodeCompletionBoxEntry::New(text, imgIndex);
    entry->m_tag = tag;
    entry->SetKindName(GetTagKindName(tag->GetKind()));
    entry->SetInsertText(text.BeforeFirst('('));
    entry->SetIsFunction(tag->IsMethod());
    entry->SetIsTemplateFunction(tag->IsTemplateFunction());

    wxString sig = tag->GetSignature();
    sig = sig.AfterFirst('(').BeforeLast(')');
    entry->SetSignature(sig);
    return entry;
}

#ifdef __WXGTK__
bool wxCodeCompletionBox::Show(bool show)
{
    if (!show) {
        DoDestroyTipWindow();
    }
    return wxCodeCompletionBoxBase::Show(show);
}
#endif

void wxCodeCompletionBox::DoDestroy() { wxCodeCompletionBoxManager::Get().DestroyCCBox(); }

void wxCodeCompletionBox::DoDestroyTipWindow()
{
    if (m_tipWindow) {
        m_tipWindow->Hide();
        m_tipWindow->Destroy();
        m_tipWindow = nullptr;
        m_displayedTip.Clear();
    }
}

void wxCodeCompletionBox::StcLeftDown(wxMouseEvent& event)
{
    event.Skip();
    DoDestroy();
}

void wxCodeCompletionBox::StcKeyDown(wxKeyEvent& event)
{
    switch (event.GetKeyCode()) {
    case WXK_UP:
        DoMoveSelection(-1);
        break;
    case WXK_DOWN:
        DoMoveSelection(1);
        break;
    case WXK_PAGEDOWN: {
        DoMoveSelection(RowsPerPage(m_list));
        break;
    }
    case WXK_PAGEUP: {
        DoMoveSelection(-RowsPerPage(m_list));
        break;
    }
    case WXK_ESCAPE:
    case WXK_LEFT:
    case WXK_RIGHT:
    case WXK_HOME:
    case WXK_END:
    case WXK_DELETE:
    case WXK_NUMPAD_DELETE:
    case WXK_ALT:
    case WXK_WINDOWS_LEFT:
    case WXK_WINDOWS_RIGHT:
        DoDestroy();
        event.Skip();
        break;
    case WXK_TAB:
    case WXK_RETURN:
    case WXK_NUMPAD_ENTER:
        if (event.GetKeyCode() != WXK_TAB && IsSelectionAlreadyTyped()) {
            // The word is complete: ENTER adds a new line
            DoDestroy();
            event.Skip();
            break;
        }
        if (event.GetKeyCode() == WXK_TAB && IsFieldComplete() && clSnippetManager::Get().MoveToField(m_stc, true)) {
            // TAB goes to the next field of the snippet
            DoDestroy();
            break;
        }
        // Insert the selection
        InsertSelection();
        DoDestroy();
        break;
    default: {
        int modifier_key = event.GetModifiers();
        wxChar ch = event.GetUnicodeKey();
        int delta = 0;
        if (modifier_key == wxMOD_CONTROL && ch == 'U') {
            delta = -RowsPerPage(m_list);
        } else if (modifier_key == wxMOD_CONTROL && ch == 'D') {
            delta = RowsPerPage(m_list);
        } else if (modifier_key == wxMOD_CONTROL && (ch == 'J' || ch == 'N')) {
            delta = 1;
        } else if (modifier_key == wxMOD_CONTROL && (ch == 'K' || ch == 'P')) {
            delta = -1;
        }
        if (delta != 0) {
            DoMoveSelection(delta);
        } else {
            event.Skip();
        }
        break;
    }
    }
}

void wxCodeCompletionBox::DoShowCompletionBox(const wxSize& control_size)
{
    CHECK_PTR_RET(m_stc);
    DoPopulateList();
    if (control_size.GetWidth() != wxNOT_FOUND || control_size.GetHeight() != wxNOT_FOUND) {
        SetSizeHints(control_size);
    }
    int lineHeight = m_stc->TextHeight(m_stc->GetCurrentLine());
    wxRect rect = GetRect();

    // determine the box x position
    int wordStart = m_startPos;
    wxPoint pt = m_stc->PointFromPosition(wordStart);
    pt = m_stc->ClientToScreen(pt);
    pt.y += lineHeight;

    wxRect screenSize = clGetDisplaySize();
    int displayIndex = wxDisplay::GetFromPoint(pt);
    if (displayIndex != wxNOT_FOUND) {
        screenSize = wxDisplay(displayIndex).GetGeometry();
    }

    // Check Y axis
    if ((pt.y + rect.GetHeight()) > screenSize.GetHeight()) {
        // the completion box goes out of the Y axis, move it up
        pt.y -= lineHeight;
        pt.y -= rect.GetHeight();
    }

    // Check X axis
    if ((pt.x + rect.GetWidth()) > (screenSize.GetX() + screenSize.GetWidth())) {
        // the completion box goes out of the X axis. Move it to the left
        pt.x = (screenSize.GetX() + screenSize.GetWidth()) - rect.GetWidth();
    }
    Move(pt);
    Show();
}

void wxCodeCompletionBox::RemoveDuplicateEntries()
{
    wxStringSet_t matches;
    wxCodeCompletionBoxEntry::Vec_t uniqueList;
    for (size_t i = 0; i < m_allEntries.size(); ++i) {
        wxCodeCompletionBoxEntry::Ptr_t entry = m_allEntries.at(i);
        // The same name from two modules: each one adds another import line
        wxString key = entry->GetText();
        for (const auto& edit : entry->GetAdditionalEdits()) {
            key << edit.GetNewText();
        }
        if (matches.count(key) == 0) {
            // new entry
            matches.insert(key);
            uniqueList.push_back(entry);
        }
    }
    m_allEntries.swap(uniqueList);
}

wxBitmap wxCodeCompletionBox::GetBitmap(TagEntryPtr tag)
{
    InitializeDefaultBitmaps();
    int imgId = GetImageId(tag);
    if ((imgId < 0) || (imgId >= (int)m_defaultBitmaps.size()))
        return wxNullBitmap;
    return m_defaultBitmaps.at(imgId);
}

void wxCodeCompletionBox::InitializeDefaultBitmaps()
{
    if (m_defaultBitmaps.empty()) {
        BitmapLoader* bmpLoader = clGetManager()->GetStdIcons();
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/class"));              // 0
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/struct"));             // 1
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/namespace"));          // 2
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/member_public"));      // 3
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/typedef"));            // 4
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/member_private"));     // 5
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/member_public"));      // 6
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/member_protected"));   // 7
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/function_private"));   // 8
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/function_public"));    // 9
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/function_protected")); // 10
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/typedef"));            // 11
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/enum"));               // 12
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/enumerator"));         // 13
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("mime/16/cpp"));              // 14
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("mime/16/h"));                // 15
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("mime/16/text"));             // 16
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/cpp_keyword"));        // 17
        m_defaultBitmaps.push_back(bmpLoader->LoadBitmap("cc/16/enum"));               // 18
    }
}

wxString wxCodeCompletionBox::GetFilter()
{
    if (!m_stc)
        return "";
    if (m_stc->GetSelections() > 1) {
        // Typing at a caret above moves the word of the main caret
        m_startPos = m_stc->WordStartPosition(m_stc->GetCurrentPos(), true);
    }
    int start = m_startPos;
    int end = m_stc->GetCurrentPos();

    return m_stc->GetTextRange(start, end);
}

void wxCodeCompletionBox::ShowCompletionBox(wxStyledTextCtrl* ctrl,
                                            const LSP::CompletionItem::Vec_t& completions,
                                            const wxSize& control_size)
{
    m_isLSP = true;
    ShowCompletionBox(ctrl, LSPCompletionsToEntries(completions), control_size);
}

wxString wxCodeCompletionBox::GetCommentFromLSP(const LSP::CompletionItem& completion)
{
    wxString comment;
    if (!completion.GetDetail().IsEmpty()) {
        wxString detail = completion.GetDetail();
        StringUtils::DisableMarkdownStyling(detail);
        comment << detail;
    }
    wxString documentation = completion.GetDocumentation().GetValue();
    if (!documentation.IsEmpty()) {
        if (!comment.IsEmpty()) {
            comment << "\n---\n";
        }
        comment << documentation;
    }
    return comment;
}

void wxCodeCompletionBox::OnCompletionResolved(LSPEvent& event)
{
    event.Skip();
    if (!m_resolvingEntry || event.GetCompletions().empty() ||
        event.GetCompletions()[0]->GetLabel() != m_resolvingEntry->GetText()) {
        return; // the reply is for another entry
    }
    LSP::CompletionItem item = *event.GetCompletions()[0];
    if (m_resolvingEntry->HasLazyEdits() && !item.GetAdditionalText().empty()) {
        std::vector<LSP::TextEdit> edits;
        for (const auto& edit : item.GetAdditionalText()) {
            edits.push_back(*edit);
        }
        m_resolvingEntry->SetAdditionalEdits(edits);
        m_resolvingEntry->SetHasLazyEdits(false);
    }
    LSP::MarkupContent documentation = item.GetDocumentation();
    if (documentation.GetKind() == "plaintext") {
        // `*` and `**` are parameters in Python, not a style
        wxString text = documentation.GetValue();
        StringUtils::DisableMarkdownStyling(text);
        documentation.SetValue(text);
        item.SetDocumentation(documentation);
    }
    m_resolvingEntry->SetComment(GetCommentFromLSP(item));
    m_resolvingEntry.reset();
    if (IsShown()) {
        StartTooltipWindowTimer();
    }
}

wxCodeCompletionBoxEntry::Vec_t
wxCodeCompletionBox::LSPCompletionsToEntries(const LSP::CompletionItem::Vec_t& completions)
{
    // The order of the server is in the "sort text", not in the order of the reply
    LSP::CompletionItem::Vec_t sorted_completions = completions;
    std::ranges::stable_sort(sorted_completions, [](const auto& a, const auto& b) {
        // Like other editors: do not put all the names with a capital letter first
        return a->GetSortText().CmpNoCase(b->GetSortText()) < 0;
    });

    IEditor* editor = clGetManager()->GetActiveEditor();
    const bool is_cxx = editor && FileExtManager::IsCxxFile(editor->GetFileName());

    wxCodeCompletionBoxEntry::Vec_t entries;
    for (const auto& completion : sorted_completions) {
        wxString text = completion->GetLabel();
        int imgIndex = GetImageId(completion);
        wxCodeCompletionBoxEntry::Ptr_t entry = wxCodeCompletionBoxEntry::New(text, imgIndex);
        wxString kind_name = GetLSPKindName(completion->GetKind(), is_cxx);
        if (!completion->GetModule().empty()) {
            kind_name << (kind_name.empty() ? "" : ", ") << completion->GetModule();
        }
        entry->SetKindName(kind_name);

        const wxString comment = GetCommentFromLSP(*completion);
        entry->SetResolveJson(completion->GetResolveJson());
        entry->SetHasLazyEdits(completion->HasLazyEdits());

        // if 'insertText' is provided, use it instead of the label
        wxString insertText;
        insertText = completion->GetInsertText().IsEmpty() ? completion->GetLabel() : completion->GetInsertText();
        if (completion->HasTextEdit()) {
            // According to the spec: if textEdit exists, we ignore 'insertText'
            insertText = completion->GetTextEdit()->GetNewText();
            entry->SetInsertRange(completion->GetTextEdit()->GetRange());
        }
        entry->SetFilterText(completion->GetFilterText());

        std::vector<LSP::TextEdit> additional_edits;
        for (const auto& edit : completion->GetAdditionalText()) {
            additional_edits.push_back(*edit);
        }
        entry->SetAdditionalEdits(additional_edits);

        static wxRegEx reTemplateFunction("([$_a-zA-Z0-9\\:]+)[ \t]*<.*?>\\(", wxRE_ADVANCED);
        entry->SetInsertText(insertText);
        // Handle special cases
        if (completion->IsSnippet()) {
            // clangd does not indent the body of a block
            insertText.Replace("{\n$0\n}", "{\n\t$0\n}");
            entry->SetInsertText(insertText);
            entry->SetIsLSPSnippet(true);
        } else if (reTemplateFunction.IsValid() && reTemplateFunction.Matches(text)) {
            entry->SetInsertText(reTemplateFunction.GetMatch(text, 1) + "<|>");
            entry->SetIsSnippet(true);
        } else if (text.StartsWith("include <")) {
            // include statement
            entry->SetInsertText("include <|");
            entry->SetIsSnippet(true);
        } else if (text.StartsWith("include \"")) {
            entry->SetInsertText("include \"|");
            entry->SetIsSnippet(true);
        }

        entry->SetImgIndex(imgIndex);
        entry->SetComment(comment);
        entry->SetIsFunction(completion->GetKind() == LSP::CompletionItem::kKindConstructor ||
                             completion->GetKind() == LSP::CompletionItem::kKindFunction ||
                             completion->GetKind() == LSP::CompletionItem::kKindMethod);
        entry->SetIsTemplateFunction(completion->GetLabel().Contains("<") && completion->GetLabel().Contains(">"));
        if (entry->IsFunction()) {
            // extract the function signature from the label
            wxString label = completion->GetLabel();
            wxString signature = label.AfterFirst('(');
            signature = signature.BeforeLast(')');
            signature.Trim().Trim(false);
            entry->SetSignature(signature);
        }
        entries.push_back(entry);
        if (is_cxx && completion->GetKind() == LSP::CompletionItem::kKindKeyword && !completion->IsSnippet()) {
            AddCxxBlock(entries, insertText);
        }
    }
    return entries;
}

int wxCodeCompletionBox::GetImageId(LSP::CompletionItem::Ptr_t entry) const
{
    if (m_lspCompletionItemImageIndexMap.count(entry->GetKind())) {
        return m_lspCompletionItemImageIndexMap.find(entry->GetKind())->second;
    }
    return m_lspCompletionItemImageIndexMap.find(LSP::CompletionItem::kKindText)->second;
}

void wxCodeCompletionBox::UpdateKindColumnWidth()
{
    // Measure every word once, there are only a few
    wxStringSet_t names;
    for (const auto& entry : m_entries) {
        names.insert(entry->GetKindName());
    }

    int width = 0;
    for (const auto& name : names) {
        width = std::max(width, m_list->GetTextExtent(name).GetWidth());
    }
    // The space between the columns
    m_kindColumnWidth = width == 0 ? 0 : width + FromDIP(16);
}

void wxCodeCompletionBox::DoPopulateList()
{
    // Fill the control with the entries
    m_list->DeleteAllItems();

    {
        wxWindowUpdateLocker locker{m_list};
        wxVector<wxVariant> cols;
        for (size_t i = 0; i < m_entries.size(); ++i) {
            wxCodeCompletionBoxEntry::Ptr_t cc_item = m_entries[i];

            // The icon of the entry: its index in the list of the bitmaps
            const int img_index = cc_item->GetImgIndex();
            wxBitmapBundle icon;
            if (img_index >= 0 && static_cast<size_t>(img_index) < m_bitmaps.size()) {
                icon = wxBitmapBundle(m_bitmaps[img_index]);
            }

            wxVariant value;
            value << wxDataViewIconText(cc_item->GetText(), icon);
            cols.clear();
            cols.push_back(value);
            cols.push_back(wxVariant(cc_item->GetKindName()));
            m_list->AppendItem(cols, (wxUIntPtr)i);
        }
    }
    UpdateKindColumnWidth();
    FitColumnsToView(m_list, m_kindColumnWidth);

    // Select the first item
    if (m_list->GetItemCount()) {
        m_list->Select(m_list->RowToItem(0));
    }
}

void wxCodeCompletionBox::OnSelectionActivated(wxDataViewEvent& event)
{
    event.Skip();
    InsertSelection();
    CallAfter(&wxCodeCompletionBox::DoDestroy);
}

void wxCodeCompletionBox::OnSelectionChanged(wxDataViewEvent& event)
{
    event.Skip();
    StartTooltipWindowTimer();
}

void wxCodeCompletionBox::SetStripHtmlTags(bool strip) { strip_html_tags = strip; }
