#include "AgentDialogs.hpp"

#include "../../AgentGuard/Rules.hpp"
#include "AgentManager.hpp"
#include "ColoursAndFontsManager.h"
#include "Theme/clTheme.hpp"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"

#include <algorithm>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/dirdlg.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/radiobut.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>
#include <wx/textdlg.h>
#include <wx/uri.h>
#include <wx/utils.h>

namespace
{
constexpr int kTextWidth = 560;

wxWindow* GetFrame() { return EventNotifier::Get()->TopFrame(); }

wxString MakeVisible(const wxString& text, bool keep_new_lines = true)
{
    return wxString::FromUTF8(AgentRules::MakeVisible(text.ToStdString(wxConvUTF8), keep_new_lines));
}

wxStaticText* NewText(wxWindow* parent, const wxString& text, int width = kTextWidth)
{
    wxString label = text;
    label.Replace("&", "&&");
    auto* control = new wxStaticText(parent, wxID_ANY, label);
    control->Wrap(clTheme::Scale(width));
    return control;
}

/// Shows a command, an address or a difference exactly as it is. Read only
wxStyledTextCtrl* NewCode(wxWindow* parent, const wxString& text, const wxString& language)
{
    auto* code = new wxStyledTextCtrl(parent, wxID_ANY);
    if (auto lexer = ColoursAndFontsManager::Get().GetLexer(language)) {
        lexer->Apply(code);
    }
    code->SetWrapMode(wxSTC_WRAP_CHAR);
    code->SetMarginWidth(1, 0);
    code->SetMarginWidth(2, 0);
    code->SetText(text);
    code->SetReadOnly(true);
    code->SetCaretStyle(wxSTC_CARETSTYLE_INVISIBLE);
    return code;
}

wxSizerFlags Row() { return wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxTOP, 10); }

/// Cancel and OK at the end of a dialog. clDialogStyle puts them in order
void AddButtons(wxDialog* dialog, const wxString& ok, const wxString& cancel)
{
    auto* sizer = new wxBoxSizer(wxHORIZONTAL);
    sizer->Add(new wxButton(dialog, wxID_CANCEL, cancel));
    sizer->Add(new wxButton(dialog, wxID_OK, ok));
    dialog->GetSizer()->Add(sizer, wxSizerFlags().Expand().Border(wxALL, 10));
}
} // namespace

// ---------------------------------------------------------------------------
// A question
// ---------------------------------------------------------------------------

bool AskAgentQuestion(const AgentQuestion& question)
{
    wxDialog dialog(GetFrame(),
                    wxID_ANY,
                    question.title,
                    wxDefaultPosition,
                    wxDefaultSize,
                    wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER,
                    "AgentQuestion");
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    dialog.SetSizer(sizer);
    sizer->Add(NewText(&dialog, question.text), Row());
    if (!question.reason.empty()) {
        sizer->Add(NewText(&dialog, _("The AI says: ") + MakeVisible(question.reason, false)), Row());
    }
    auto* code = NewCode(&dialog, MakeVisible(question.code), "text");
    code->SetMinSize(wxSize(clTheme::Scale(kTextWidth), clTheme::Scale(140)));
    sizer->Add(code, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxTOP, 10));

    auto* stop = new wxButton(&dialog, wxID_ANY, _("Force Stop"));
    auto* no = new wxButton(&dialog, wxID_CANCEL, _("No"));
    auto* yes = new wxButton(&dialog, wxID_OK, question.yes);
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->Add(stop);
    buttons->AddStretchSpacer();
    buttons->Add(no);
    buttons->Add(yes);
    sizer->Add(buttons, wxSizerFlags().Expand().Border(wxALL, 10));

    // Somebody who is typing must not say yes by accident: No has the keyboard, and Yes works after a moment
    no->SetDefault();
    no->SetFocus();
    yes->Enable(false);
    wxTimer timer(&dialog);
    dialog.Bind(wxEVT_TIMER, [yes](wxTimerEvent&) { yes->Enable(true); });
    timer.StartOnce(700);
    bool stopped = false;
    stop->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
        stopped = true;
        dialog.EndModal(wxID_CANCEL);
    });
    dialog.Fit();
    dialog.CentreOnParent();
    const bool answer = dialog.ShowModal() == wxID_OK;
    if (stopped) {
        AgentManager::Get()->CallAfter(&AgentManager::StopAll);
    }
    return answer && !stopped;
}

bool AskEndAgents(wxWindow* parent)
{
    return !AgentManager::Get()->IsAgentRunning() ||
           wxMessageBox(_("An AI agent is running. End it, and switch AI off?"),
                        "CodeLite",
                        wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION,
                        parent) == wxYES;
}

AgentProject::StartMode AskHowToStart(const AgentProject& project)
{
    wxDialog dialog(GetFrame(), wxID_ANY, _("Run a program that the AI may have changed"));
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    dialog.SetSizer(sizer);
    sizer->Add(NewText(&dialog,
                       _("You started an AI agent in this project, so it may have changed the program. How do you "
                         "want to start it? CodeLite remembers your choice for this project.")),
               Row());
    auto* normal =
        new wxRadioButton(&dialog, wxID_ANY, _("Run normally"), wxDefaultPosition, wxDefaultSize, wxRB_GROUP);
    sizer->Add(normal, Row());
    sizer->Add(NewText(&dialog,
                       _("With all your rights, as always. Needed for programs with a window, and for programs that "
                         "use files outside of the project.")),
               Row());
    auto* in_lock = new wxRadioButton(&dialog, wxID_ANY, _("Run in the lock"));
    sizer->Add(in_lock, Row());
    wxString text = _("The program sees only the project and the internet, not your other files. Good for console "
                      "programs. Debugging always runs normally.");
    if (!project.secrets.empty()) {
        text << " " << _("It gets the secrets of this project.");
    }
    sizer->Add(NewText(&dialog, text), Row());
    normal->SetValue(true);
    AddButtons(&dialog, _("Run"), _("Cancel"));
    dialog.Fit();
    dialog.CentreOnParent();
    if (dialog.ShowModal() != wxID_OK) {
        return AgentProject::StartMode::kAsk;
    }
    return in_lock->GetValue() ? AgentProject::StartMode::kInLock : AgentProject::StartMode::kNormal;
}

namespace
{
struct AskedLink {
    wxString address;
    bool open = false;
    wxLongLong time = 0;
};
AskedLink& GetAskedLink()
{
    static AskedLink link;
    return link;
}
} // namespace

bool WasAgentLinkAsked(const wxString& address)
{
    constexpr int kMaxAge = 5000;
    const AskedLink& link = GetAskedLink();
    return link.address == address && (link.open || wxGetUTCTimeMillis() - link.time < kMaxAge);
}

bool AskAgentRisk()
{
    wxDialog dialog(GetFrame(),
                    wxID_ANY,
                    _("Use the AI at your own risk"),
                    wxDefaultPosition,
                    wxDefaultSize,
                    wxDEFAULT_DIALOG_STYLE,
                    "AgentRisk");
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    dialog.SetSizer(sizer);

    // Black on yellow, in every colour scheme: nobody should overlook it
    auto* banner = new wxPanel(&dialog);
    banner->SetBackgroundColour(wxColour("#FFD54A"));
    auto* bannerSizer = new wxBoxSizer(wxVERTICAL);
    banner->SetSizer(bannerSizer);
    auto* title = NewText(banner, _("Use the AI at your own risk"));
    title->SetFont(title->GetFont().Bold().Larger());
    auto* text = NewText(banner,
                         _("CodeLite's protection is only as good as this fork could make it, and things can still go "
                           "wrong."));
    for (auto* label : {title, text}) {
        label->SetForegroundColour(*wxBLACK);
        label->SetBackgroundColour(banner->GetBackgroundColour());
        bannerSizer->Add(label, wxSizerFlags().Expand().Border(wxALL, 8));
    }
    sizer->Add(banner, wxSizerFlags().Expand().Border(wxALL, 10));

    sizer->Add(NewText(&dialog, _("For example:")), Row());
    for (const wxString& example :
         {_("A program that the AI wrote can do harm when you run it."),
          _("The files of your project, including any passwords in them, go to the AI company."),
          _("A download that you allow could send your files to somebody else."),
          _("The AI can delete or break files in the project. Keep a copy of what is important."),
#ifdef __WXMSW__
          _("A flaw in the lock or in Windows could let the AI out.")}) {
#else
          _("A flaw in the lock or in Linux could let the AI out.")}) {
#endif
        sizer->Add(NewText(&dialog, wxString::FromUTF8("\xE2\x80\xA2  ") + example), Row());
    }
    auto* end = NewText(&dialog, _("By continuing, you accept all risk."));
    end->SetFont(end->GetFont().Bold());
    sizer->Add(end, Row());
    AddButtons(&dialog, _("I Accept the Risk"), _("Cancel"));
    auto* cancel = dialog.FindWindow(wxID_CANCEL);
    static_cast<wxButton*>(cancel)->SetDefault();
    cancel->SetFocus();
    dialog.Fit();
    dialog.CentreOnParent();
    return dialog.ShowModal() == wxID_OK;
}

bool MakeLinkQuestion(const wxString& address, AgentQuestion& question)
{
    const wxURI uri(address);
    const wxString scheme = uri.GetScheme().Lower();
    if ((scheme != "http" && scheme != "https") || uri.GetServer().empty()) {
        return false;
    }
    question.title = _("You are leaving CodeLite");
    question.text = wxString::Format(
        _("Open this page in your browser? It is on %s. Read the whole address: a link can also carry data out."),
        MakeVisible(uri.GetServer(), false));
    question.code = address;
    question.yes = _("Open");
    return true;
}

void OpenBrowser(const wxString& address)
{
    if (!::wxLaunchDefaultBrowser(address)) {
        ::CopyToClipboard(address);
        wxMessageBox(_("Your browser could not be started. The address is in the clipboard now: open the browser and "
                       "paste it there."),
                     "CodeLite",
                     wxOK | wxICON_WARNING,
                     GetFrame());
    }
}

void OpenAgentLink(const wxString& address)
{
    AgentQuestion question;
    if (!MakeLinkQuestion(address, question)) {
        wxMessageBox(_("Only normal web addresses (http and https) can be opened from here."),
                     "CodeLite",
                     wxOK | wxICON_INFORMATION,
                     GetFrame());
        return;
    }
    GetAskedLink() = {address, true, 0};
    const bool yes = AskAgentQuestion(question);
    GetAskedLink() = {address, false, wxGetUTCTimeMillis()};
    if (yes) {
        OpenBrowser(address);
    }
}

// ---------------------------------------------------------------------------
// The changes
// ---------------------------------------------------------------------------

namespace
{
class ChangesDialog : public wxDialog
{
public:
    explicit ChangesDialog(bool must_check)
        : wxDialog(GetFrame(),
                   wxID_ANY,
                   _("Changes Since a Safe Point"),
                   wxDefaultPosition,
                   wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX,
                   "AgentChanges")
        , m_project(AgentManager::Get()->GetProject())
        , m_points(AgentPoints::List(m_project.folders))
    {
        auto* sizer = new wxBoxSizer(wxVERTICAL);
        SetSizer(sizer);
        if (must_check) {
            sizer->Add(
                NewText(this,
                        _("You stopped the AI, and it may have changed files. Look at the changes before something "
                          "of this project starts again. Some of them can be your own, or come from a build. A build "
                          "file or a script "
                          "could do something that you do not want."),
                        800),
                Row());
        }
        m_choice = new wxChoice(this, wxID_ANY);
        for (const auto& point : m_points) {
            m_choice->Append(point.time.Format("%d %b %H:%M:%S") + "  " + MakeVisible(point.label, false));
        }
        auto* top = new wxBoxSizer(wxHORIZONTAL);
        top->Add(new wxStaticText(this, wxID_ANY, _("Compare with the safe point:")),
                 wxSizerFlags().CenterVertical().Border(wxRIGHT, 10));
        top->Add(m_choice, wxSizerFlags(1));
        sizer->Add(top, Row());

        auto* splitter = new wxSplitterWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxSP_LIVE_UPDATE);
        m_files = new wxListBox(splitter, wxID_ANY);
        m_diff = NewCode(splitter, {}, "diff");
        splitter->SetMinimumPaneSize(clTheme::Scale(120));
        splitter->SplitVertically(m_files, m_diff, clTheme::Scale(280));
        splitter->SetMinSize(wxSize(clTheme::Scale(900), clTheme::Scale(440)));
        sizer->Add(splitter, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxTOP, 10));

        m_undo = new wxButton(this, wxID_ANY, _("Undo Changes..."));
        auto* close = new wxButton(this, wxID_CANCEL, must_check ? _("Decide Later") : _("Close"));
        auto* buttons = new wxBoxSizer(wxHORIZONTAL);
        buttons->Add(m_undo);
        buttons->AddStretchSpacer();
        buttons->Add(close);
        if (must_check) {
            buttons->Add(new wxButton(this, wxID_OK, _("The Changes Are Fine")));
        }
        sizer->Add(buttons, wxSizerFlags().Expand().Border(wxALL, 10));

        m_choice->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { ShowPoint(); });
        m_files->Bind(wxEVT_LISTBOX, [this](wxCommandEvent&) { ShowFile(); });
        m_undo->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Undo(); });

        const auto last = std::ranges::find(m_points, m_project.last_point, &AgentPoints::Point::id);
        if (!m_points.empty()) {
            m_choice->SetSelection(last == m_points.end() ? 0 : static_cast<int>(last - m_points.begin()));
        }
        ShowPoint();
        Fit();
        CentreOnParent();
    }

private:
    wxString GetId() const
    {
        const int selection = m_choice->GetSelection();
        return selection == wxNOT_FOUND ? wxString() : m_points[selection].id;
    }

    void ShowPoint()
    {
        const wxBusyCursor busy;
        const auto changes = AgentPoints::GetChanges(m_project.folders, GetId());
        m_changes = changes.value_or(std::vector<AgentPoints::FileChange>());
        wxArrayString names;
        for (const auto& change : m_changes) {
            const wxString kind = change.state == "A" ? _("new") : change.state == "D" ? _("deleted") : _("changed");
            names.Add(MakeVisible(change.file, false) + "  (" + kind + ")");
        }
        m_files->Set(names);
        m_undo->Enable(!m_changes.empty());
        if (m_changes.empty()) {
            SetDiff(m_points.empty() ? _("There is no safe point yet.")
                    : !changes
                        ? _("The changes could not be read. Look at the files yourself, for example with git diff.")
                        : _("Nothing changed since this safe point."));
        } else {
            m_files->SetSelection(0);
            ShowFile();
        }
    }

    void ShowFile()
    {
        const int selection = m_files->GetSelection();
        if (selection != wxNOT_FOUND) {
            SetDiff(MakeVisible(AgentPoints::GetDiff(m_project.folders, m_changes[selection], GetId())));
        }
    }

    void SetDiff(const wxString& text)
    {
        m_diff->SetReadOnly(false);
        m_diff->SetText(text);
        m_diff->SetReadOnly(true);
    }

    void Undo()
    {
        wxString question = wxString::Format(
            _("Bring %zu files back to the state of this safe point?\n\nThis also undoes your own changes since then. "
              "The state of now is kept as a safe point, so you can come back."),
            m_changes.size());
        if (wxMessageBox(question, _("Undo Changes"), wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this) != wxYES) {
            return;
        }
        // A running agent would go on with files that it does not know
        const bool ended = AgentLocks::Get().StopAll();
        clCommandEvent stopped{wxEVT_AGENT_STOPPED};
        stopped.SetInt(ended ? 1 : 0);
        EventNotifier::Get()->ProcessEvent(stopped);
        if (!ended) {
            wxMessageBox(_("Nothing was undone: a program of the AI did not end."), "CodeLite", wxICON_ERROR, this);
            return;
        }
        const wxArrayString failed = AgentPoints::Restore(m_project.folders, GetId());
        if (!failed.empty()) {
            wxMessageBox(_("This did not work for: ") + wxJoin(failed, '\n', 0), "CodeLite", wxICON_ERROR, this);
            return;
        }
        EventNotifier::Get()->PostReloadExternallyModifiedEvent(false);
        EndModal(wxID_OK);
    }

    AgentProject m_project;
    std::vector<AgentPoints::Point> m_points;
    std::vector<AgentPoints::FileChange> m_changes;
    wxChoice* m_choice = nullptr;
    wxListBox* m_files = nullptr;
    wxStyledTextCtrl* m_diff = nullptr;
    wxButton* m_undo = nullptr;
};
} // namespace

bool ShowAgentChanges(bool must_check)
{
    if (must_check) {
        // No window for nothing
        const wxBusyCursor busy;
        const AgentProject& project = AgentManager::Get()->GetProject();
        const auto changes = AgentPoints::GetChanges(project.folders, project.last_point);
        if (changes && changes->empty()) {
            AgentManager::Get()->SetChecked();
            clGetManager()->SetStatusMessage(_("No files were changed"), 5);
            return true;
        }
    }
    ChangesDialog dialog(must_check || AgentManager::Get()->GetProject().unchecked);
    if (dialog.ShowModal() != wxID_OK) {
        return false;
    }
    AgentManager::Get()->SetChecked();
    return true;
}

// ---------------------------------------------------------------------------
// The project
// ---------------------------------------------------------------------------

namespace
{
/// A list of folders with Add and Remove
class FolderList : public wxPanel
{
public:
    FolderList(wxWindow* parent, const wxArrayString& folders, AgentRules::Share share)
        : wxPanel(parent)
        , m_share(share)
    {
        auto* sizer = new wxBoxSizer(wxHORIZONTAL);
        SetSizer(sizer);
        m_list = new wxListBox(this, wxID_ANY);
        m_list->Set(folders);
        m_list->SetMinSize(wxSize(clTheme::Scale(430), clTheme::Scale(66)));
        sizer->Add(m_list, wxSizerFlags(1).Expand());
        auto* buttons = new wxBoxSizer(wxVERTICAL);
        auto* add = new wxButton(this, wxID_ANY, _("Add..."));
        auto* remove = new wxButton(this, wxID_ANY, _("Remove"));
        buttons->Add(add, wxSizerFlags().Expand());
        buttons->Add(remove, wxSizerFlags().Expand().Border(wxTOP, 5));
        sizer->Add(buttons, wxSizerFlags().Border(wxLEFT, 10));
        add->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAdd(); });
        remove->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            if (m_list->GetSelection() != wxNOT_FOUND) {
                m_list->Delete(m_list->GetSelection());
            }
        });
    }

    wxArrayString GetFolders() const { return m_list->GetStrings(); }

private:
    void OnAdd()
    {
        wxDirDialog dialog(wxGetTopLevelParent(this),
                           _("Choose a folder"),
                           m_list->IsEmpty() ? wxGetHomeDir() : m_list->GetString(0),
                           wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
        if (dialog.ShowModal() != wxID_OK) {
            return;
        }
        std::string why;
        const auto real = AgentRules::CheckFolder(
            dialog.GetPath().ToStdString(wxConvUTF8), wxGetHomeDir().ToStdString(wxConvUTF8), m_share, why);
        if (!real) {
            wxMessageBox(dialog.GetPath() + "\n\n" + wxString(why) + ".", "CodeLite", wxICON_WARNING | wxOK, this);
            return;
        }
        const wxString path = wxString::FromUTF8(real->string());
        if (m_list->FindString(path, true) == wxNOT_FOUND) {
            m_list->Append(path);
        }
    }

    AgentRules::Share m_share;
    wxListBox* m_list = nullptr;
};

class ProjectDialog : public wxDialog
{
public:
    ProjectDialog(const AgentProject& project, bool first_time)
        : wxDialog(GetFrame(),
                   wxID_ANY,
                   first_time ? _("Use AI agents in this project") : _("Project AI Settings"),
                   wxDefaultPosition,
                   wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER,
                   first_time ? "AgentProjectStart" : "AgentProject")
        , m_project(project)
    {
        SetSizer(new wxBoxSizer(wxVERTICAL));
        m_page = new wxScrolledWindow(this, wxID_ANY);
        m_page->SetScrollRate(0, clTheme::Scale(10));
        auto* sizer = new wxBoxSizer(wxVERTICAL);
        m_page->SetSizer(sizer);

        if (first_time) {
            sizer->Add(NewText(m_page,
                               _("The AI agent runs in a lock. It can read and change only the folders below, and "
                                 "it can reach only its own AI company. Downloads ask you each time.")),
                       Row());
        } else {
            m_enabled = new wxCheckBox(m_page, wxID_ANY, _("AI is on for this project"));
            m_enabled->SetValue(project.enabled);
            sizer->Add(m_enabled, Row());
        }

        AddTitle(_("Permitted folders"),
                 _("The AI can read, change and delete everything in them. Do not keep passwords there."));
        m_folders = new FolderList(m_page, project.folders, AgentRules::Share::kWritable);
        sizer->Add(m_folders, Row());

        AddTitle(_("Shared read-only"),
                 first_time && !project.shared.empty()
                     ? _("This project seems to use these folders outside. The AI can read them, but not change them.")
                     : _("Libraries and tools outside of the project. The AI can read them, but not change them. "
                         "The folders of the system are always visible."));
        m_shared = new FolderList(m_page, project.shared, AgentRules::Share::kReadOnly);
        sizer->Add(m_shared, Row());

        if (!first_time) {
            AddRunPart();
            AddSecretsPart();
            AddStartPart();
        }
        sizer->AddSpacer(10);

        GetSizer()->Add(m_page, wxSizerFlags(1).Expand());
        AddButtons(this, first_time ? _("Start the Agent") : _("Save"), _("Cancel"));
        const int height = wxGetClientDisplayRect().height * 2 / 3;
        const wxSize best = sizer->CalcMin();
        m_page->SetMinSize(wxSize(best.x + clTheme::Scale(20), std::min(best.y, height)));
        Fit();
        CentreOnParent();
        Bind(wxEVT_BUTTON, &ProjectDialog::OnOk, this, wxID_OK);
    }

    const AgentProject& GetProject() const { return m_project; }

private:
    void AddTitle(const wxString& title, const wxString& text)
    {
        auto* label = new wxStaticText(m_page, wxID_ANY, title);
        label->SetFont(label->GetFont().Bold());
        m_page->GetSizer()->Add(label, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxTOP, 10));
        m_page->GetSizer()->Add(NewText(m_page, text), wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT, 10));
    }

    void AddRunPart()
    {
        AddTitle(
            _("Let the AI run this project"),
            _("The AI writes the code and also starts it. A wrong or tricked AI could do harm with that: change "
              "files in this project, and send them out if you allow internet. Force Stop switches this off again."));
        m_run = new wxCheckBox(m_page, wxID_ANY, _("Allow run"));
        m_run->SetValue(m_project.run_allowed);
        m_internet = new wxCheckBox(m_page, wxID_ANY, _("With internet (also for the builds of the AI)"));
        m_internet->SetValue(m_project.run_internet);
        m_page->GetSizer()->Add(m_run, Row());
        m_page->GetSizer()->Add(m_internet, wxSizerFlags().Border(wxLEFT, 25));
        m_internet->Enable(m_project.run_allowed);
        m_run->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { m_internet->Enable(m_run->GetValue()); });
    }

    void AddSecretsPart()
    {
        AddTitle(_("Secrets"),
                 _("Tokens and passwords for the program, as environment variables. The AI knows only the names. "
                   "Tick a secret to give it to the program also when the AI runs it: the AI writes the program, so "
                   "use a token with few rights."));
        m_secrets = new wxCheckListBox(m_page, wxID_ANY);
        m_secrets->SetMinSize(wxSize(clTheme::Scale(430), clTheme::Scale(66)));
        for (const wxString& name : m_project.secrets) {
            m_secrets->Check(m_secrets->Append(name), m_project.run_secrets.Index(name) != wxNOT_FOUND);
        }
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(m_secrets, wxSizerFlags(1).Expand());
        auto* buttons = new wxBoxSizer(wxVERTICAL);
        auto* add = new wxButton(m_page, wxID_ANY, _("Add..."));
        auto* remove = new wxButton(m_page, wxID_ANY, _("Remove"));
        buttons->Add(add, wxSizerFlags().Expand());
        buttons->Add(remove, wxSizerFlags().Expand().Border(wxTOP, 5));
        row->Add(buttons, wxSizerFlags().Border(wxLEFT, 10));
        m_page->GetSizer()->Add(row, Row());
        add->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { AddSecret(); });
        remove->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            const int selection = m_secrets->GetSelection();
            if (selection != wxNOT_FOUND) {
                AgentSecrets::Forget(AgentProject::GetKey(m_project.folder), m_secrets->GetString(selection));
                m_secrets->Delete(selection);
            }
        });
    }

    void AddSecret()
    {
        const wxString name = wxGetTextFromUser(
            _("The name of the environment variable, for example WEATHER_TOKEN:"), _("New Secret"), {}, this);
        if (name.empty()) {
            return;
        }
        if (!AgentSecrets::IsValidName(name) || name.Contains("-")) {
            wxMessageBox(_("Use only letters, digits and _."), "CodeLite", wxICON_WARNING | wxOK, this);
            return;
        }
        const wxString value = wxGetPasswordFromUser(_("The value of ") + name + ":", _("New Secret"), {}, this);
        if (value.empty()) {
            return;
        }
        if (!AgentSecrets::Store(AgentProject::GetKey(m_project.folder), name, value)) {
            wxMessageBox(_("The password store of the desktop is not available. CodeLite remembers this secret only "
                           "until you close it."),
                         "CodeLite",
                         wxICON_INFORMATION | wxOK,
                         this);
        }
        if (m_secrets->FindString(name, true) == wxNOT_FOUND) {
            m_secrets->Append(name);
        }
    }

    void AddStartPart()
    {
        AddTitle(_("Your own builds and programs"), _("They read files that the AI can change."));
        m_buildInLock = new wxCheckBox(m_page, wxID_ANY, _("Build in the lock (it sees only the folders above)"));
        m_buildInLock->SetValue(m_project.build_in_lock);
        m_page->GetSizer()->Add(m_buildInLock, Row());
        m_start = new wxChoice(m_page, wxID_ANY);
        m_start->Append(_("Ask me the first time"));
        m_start->Append(_("Run normally"));
        m_start->Append(_("Run in the lock"));
        m_start->SetSelection(static_cast<int>(m_project.start_mode));
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(new wxStaticText(m_page, wxID_ANY, _("When I run the program:")),
                 wxSizerFlags().CenterVertical().Border(wxRIGHT, 10));
        row->Add(m_start);
        m_page->GetSizer()->Add(row, Row());
    }

    void OnOk(wxCommandEvent& event)
    {
        const bool enabled = m_enabled == nullptr || m_enabled->GetValue();
        m_project.enabled = enabled;
        m_project.folders = m_folders->GetFolders();
        m_project.shared = m_shared->GetFolders();
        if (enabled && m_project.folders.empty()) {
            wxMessageBox(_("Add the folder of the project first."), "CodeLite", wxICON_WARNING | wxOK, this);
            return;
        }
        if (!enabled && !AskEndAgents(this)) {
            return;
        }
        if (m_run != nullptr) {
            m_project.run_allowed = m_run->GetValue();
            m_project.run_internet = m_run->GetValue() && m_internet->GetValue();
            m_project.build_in_lock = m_buildInLock->GetValue();
            m_project.start_mode = static_cast<AgentProject::StartMode>(m_start->GetSelection());
            m_project.secrets = m_secrets->GetStrings();
            m_project.run_secrets.clear();
            for (unsigned int i = 0; i < m_secrets->GetCount(); ++i) {
                if (m_secrets->IsChecked(i)) {
                    m_project.run_secrets.Add(m_secrets->GetString(i));
                }
            }
        }
        event.Skip();
    }

    AgentProject m_project;
    wxScrolledWindow* m_page = nullptr;
    wxCheckBox* m_enabled = nullptr;
    FolderList* m_folders = nullptr;
    FolderList* m_shared = nullptr;
    wxCheckBox* m_run = nullptr;
    wxCheckBox* m_internet = nullptr;
    wxCheckListBox* m_secrets = nullptr;
    wxCheckBox* m_buildInLock = nullptr;
    wxChoice* m_start = nullptr;
};
} // namespace

bool ShowAgentProject(bool first_time, bool switch_on)
{
    auto* manager = AgentManager::Get();
    AgentProject project = manager->GetProject();
    project.enabled = project.enabled || switch_on;
    if (project.folders.empty()) {
        // A suggestion. The user can change it
        std::string why;
        const wxString home = wxGetHomeDir();
        if (const auto real = AgentRules::CheckFolder(project.folder.ToStdString(wxConvUTF8),
                                                      home.ToStdString(wxConvUTF8),
                                                      AgentRules::Share::kWritable,
                                                      why)) {
            project.folders.Add(wxString::FromUTF8(real->string()));
        }
        project.shared = AgentProject::FindSharedFolders(project.folder);
    }
    ProjectDialog dialog(project, first_time);
    if (dialog.ShowModal() != wxID_OK) {
        return false;
    }
    // Something can have changed while the window was open, for example Force Stop
    AgentProject result = dialog.GetProject();
    result.unchecked = manager->GetProject().unchecked;
    result.worked = manager->GetProject().worked;
    result.agents = manager->GetProject().agents;
    result.last_point = manager->GetProject().last_point;
    manager->SetProject(result);
    return true;
}
