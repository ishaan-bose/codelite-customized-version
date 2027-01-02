// Temporary trial: the same small wxWidgets window built with wxMSW and with wxGTK, on Windows
#include <wx/wx.h>
#include <wx/ffile.h>
#include <wx/aui/auibook.h>
#include <wx/splitter.h>
#include <wx/treectrl.h>
#include <wx/stc/stc.h>
#include <wx/filedlg.h>
#include <wx/stopwatch.h>
#include <wx/display.h>

class Frame : public wxFrame
{
public:
    Frame()
        : wxFrame(nullptr, wxID_ANY, "Tiny trial window", wxDefaultPosition, wxSize(900, 620))
    {
        auto bar = new wxMenuBar;
        for (auto name : { "&File", "&Edit", "&View", "&Search", "&Build", "&Debug", "&Help" }) {
            auto m = new wxMenu;
            m->Append(wxID_ANY, "Open...\tCtrl+O");
            m->Append(wxID_ANY, "Save\tCtrl+S");
            bar->Append(m, name);
        }
        SetMenuBar(bar);
        auto panel = new wxPanel(this);
        auto v = new wxBoxSizer(wxVERTICAL);
        auto h = new wxBoxSizer(wxHORIZONTAL);
        wxArrayString cfg;
        cfg.Add("Debug (a long configuration name)");
        cfg.Add("Release");
        auto choice = new wxChoice(panel, wxID_ANY, wxDefaultPosition, wxDefaultSize, cfg);
        choice->SetSelection(0);
        h->Add(new wxButton(panel, wxID_ANY, "Build"), 0, wxRIGHT, 5);
        h->Add(new wxButton(panel, wxID_ANY, "Run"), 0, wxRIGHT, 5);
        h->Add(choice, 0, wxRIGHT, 5);
        h->Add(new wxCheckBox(panel, wxID_ANY, "Check box"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 5);
        h->Add(new wxTextCtrl(panel, wxID_ANY, "text field"), 1);
        v->Add(h, 0, wxEXPAND | wxALL, 5);
        auto split = new wxSplitterWindow(panel);
        auto tree = new wxTreeCtrl(split);
        auto root = tree->AddRoot("workspace");
        for (int i = 0; i < 12; ++i)
            tree->AppendItem(root, wxString::Format("source_file_%d.cpp", i));
        tree->Expand(root);
        auto book = new wxAuiNotebook(split);
        stc = new wxStyledTextCtrl(book);
        wxFont font(wxFontInfo(11).Family(wxFONTFAMILY_TELETYPE));
        stc->StyleSetFont(wxSTC_STYLE_DEFAULT, font);
        stc->StyleClearAll();
        stc->SetMarginType(0, wxSTC_MARGIN_NUMBER);
        stc->SetMarginWidth(0, stc->TextWidth(wxSTC_STYLE_LINENUMBER, "99999"));
        wxString code;
        for (int i = 0; i < 400; ++i)
            code << "    int value_" << i << " = compute(alpha, beta) + 12345; // Il1| O0 ffi -> != <=\n";
        stc->SetText(code);
        book->AddPage(stc, "main.cpp");
        book->AddPage(new wxPanel(book), "helper.hpp");
        split->SplitVertically(tree, book, 220);
        v->Add(split, 1, wxEXPAND);
        panel->SetSizer(v);
        CreateStatusBar(2);
        SetStatusText("Ready");
        SetStatusText("Ln 1, Col 1", 1);
        Centre();
        timer.SetOwner(this);
        Bind(wxEVT_TIMER, &Frame::OnTimer, this);
        timer.StartOnce(1500);
    }
    void OnTimer(wxTimerEvent&)
    {
        // time 200 scroll-and-repaint steps of the editor
        wxStopWatch sw;
        for (int i = 0; i < 200; ++i) {
            stc->LineScroll(0, 1);
            stc->Refresh();
            stc->Update();
            wxYield();
        }
        wxString info;
        info << "toolkit=" << wxPlatformInfo::Get().GetPortIdName() << " repaint200_ms=" << sw.Time()
             << " contentScale=" << GetContentScaleFactor() << " dpi=" << GetDPI().x << " charH=" << GetCharHeight();
        stc->GotoLine(0);
        wxFFile f("tiny-info.txt", "a");
        f.Write(info + "\n");
        if (wxTheApp->argc > 1 && wxTheApp->argv[1] == "dialog") {
            CallAfter([this] {
                wxFileDialog dlg(this, "Open a file", "C:\\Windows", "", "C++ files|*.cpp|All|*.*");
                dlg.ShowModal();
            });
        }
    }
    wxStyledTextCtrl* stc;
    wxTimer timer;
};

class App : public wxApp
{
    bool OnInit() override
    {
        (new Frame)->Show();
        return true;
    }
};
wxIMPLEMENT_APP(App);
