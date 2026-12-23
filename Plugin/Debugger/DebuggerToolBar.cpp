#include "DebuggerToolBar.h"

#include "bitmap_loader.h"
#include "clToolBar.h"
#include "cl_config.h"
#include "drawingutils.h"
#include "editor_config.h"
#include "event_notifier.h"
#include "globals.h"
#include "imanager.h"
#include "windowattrmanager.h"

#include <algorithm>
#include <wx/dcbuffer.h>
#include <wx/frame.h>
#include <wx/xrc/xmlres.h>

namespace
{
const wxString kConfigFloatX = "DebuggerToolBar/float-x";
const wxString kConfigFloatY = "DebuggerToolBar/float-y";
constexpr int kSnapDistanceDIP = 12;
constexpr int kDefaultTopDIP = 34;
} // namespace

DebuggerToolBar::DebuggerToolBar(wxWindow* parent)
{
    if (!wxPanel::Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)) {
        return;
    }
    Hide();
    SetSizer(new wxBoxSizer(wxVERTICAL));
    wxPanel* mainPanel = new wxPanel(this);
    mainPanel->SetSizer(new wxBoxSizer(wxHORIZONTAL));
    m_gripper = new Gripper(mainPanel);
    mainPanel->GetSizer()->Add(m_gripper, 0, wxEXPAND);
    GetSizer()->Add(mainPanel, 1, wxEXPAND);

    // Create the toolbar itself
    //===-----------------------------------------------------------------------------
    // Debugger floating toolbar
    // The rest of the debugger buttons will go to a separate floating toolbar
    //===-----------------------------------------------------------------------------
    m_tb = new clToolBarGeneric(mainPanel);
    m_tb->SetMiniToolBar(true);

    clBitmapList* images = new clBitmapList;
    m_tb->AddTool(XRCID("start_debugger"), _("Continue"), images->Add("debugger_start"), _("Continue"));
    m_tb->AddTool(XRCID("stop_debugger"), _("Stop debugger"), images->Add("debugger_stop"), _("Stop debugger"));
    m_tb->AddTool(XRCID("pause_debugger"), _("Pause debugger"), images->Add("interrupt"), _("Pause debugger"));
    m_tb->AddTool(
        XRCID("restart_debugger"), _("Restart debugger"), images->Add("debugger_restart"), _("Restart debugger"));
    m_tb->AddTool(
        XRCID("show_cursor"), _("Show Current Line"), images->Add("show_current_line"), _("Show Current Line"));
    m_tb->AddTool(XRCID("dbg_stepin"), _("Step Into"), images->Add("step_in"), _("Step In"));
    m_tb->AddTool(XRCID("dbg_next"), _("Next"), images->Add("step_over"), _("Next"));
    m_tb->AddTool(XRCID("dbg_stepout"), _("Step Out"), images->Add("step_out"), _("Step Out"));
    m_tb->AddSeparator();
    m_tb->AddTool(XRCID("dbg_enable_reverse_debug"),
                  _("Toggle Rewind Commands"),
                  images->Add("rewind"),
                  _("Toggle Rewind Commands"),
                  wxITEM_CHECK);
    m_tb->AddTool(XRCID("dbg_start_recording"),
                  _("Start Reverse Debug Recording"),
                  images->Add("record"),
                  _("Start Reverse Debug Recording"),
                  wxITEM_CHECK);
    m_tb->AddSeparator();
    m_tb->AssignBitmaps(images);
    m_tb->Realize();
    // Let the top level window (i.e. the main frame) process this
    m_tb->Bind(wxEVT_TOOL, [&](wxCommandEvent& event) {
        wxFrame* topLevel = EventNotifier::Get()->TopFrame();
        topLevel->GetEventHandler()->AddPendingEvent(event);
    });
    mainPanel->GetSizer()->Add(m_tb, 0, wxEXPAND);
    GetSizer()->Fit(this);
    parent->Bind(wxEVT_SIZE, &DebuggerToolBar::OnParentSize, this);
}

DebuggerToolBar::~DebuggerToolBar()
{
    if (GetParent()) {
        GetParent()->Unbind(wxEVT_SIZE, &DebuggerToolBar::OnParentSize, this);
    }
}

void DebuggerToolBar::MoveInsideParent(wxPoint pt)
{
    const wxSize parent_size = GetParent()->GetClientSize();
    const wxSize size = GetSize();
    const int max_x = std::max(0, parent_size.x - size.x);
    const int max_y = std::max(0, parent_size.y - size.y);
    const int snap = FromDIP(kSnapDistanceDIP);

    pt.x = pt.x < snap ? 0 : (pt.x > max_x - snap ? max_x : pt.x);
    pt.y = pt.y < snap ? 0 : (pt.y > max_y - snap ? max_y : pt.y);
    if (pt != GetPosition()) {
        Move(pt);
    }
}

void DebuggerToolBar::RestorePosition()
{
    const int x = clConfig::Get().Read(kConfigFloatX, wxNOT_FOUND);
    const int y = clConfig::Get().Read(kConfigFloatY, wxNOT_FOUND);
    if (x == wxNOT_FOUND || y == wxNOT_FOUND) {
        // Below the tabs
        MoveInsideParent(wxPoint((GetParent()->GetClientSize().x - GetSize().x) / 2, FromDIP(kDefaultTopDIP)));
    } else {
        MoveInsideParent(FromDIP(wxPoint(x, y)));
    }
}

void DebuggerToolBar::SavePosition()
{
    const wxPoint pos = ToDIP(GetPosition());
    clConfig::Get().Write(kConfigFloatX, pos.x);
    clConfig::Get().Write(kConfigFloatY, pos.y);
}

void DebuggerToolBar::ResetPosition()
{
    clConfig::Get().Write(kConfigFloatX, wxNOT_FOUND);
    clConfig::Get().Write(kConfigFloatY, wxNOT_FOUND);
    RestorePosition();
}

void DebuggerToolBar::OnParentSize(wxSizeEvent& event)
{
    event.Skip();
    if (IsShown()) {
        CallAfter(&DebuggerToolBar::RestorePosition);
    }
}

bool DebuggerToolBar::Show(bool show)
{
    const bool res = wxPanel::Show(show);
    if (show) {
        RestorePosition();
        // Above the editor
        Raise();
    }
    return res;
}

Gripper::Gripper(wxWindow* parent)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxNO_BORDER)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Bind(wxEVT_LEFT_DOWN, &Gripper::OnLeftDown, this);
    Bind(wxEVT_LEFT_UP, &Gripper::OnLeftUp, this);
    Bind(wxEVT_LEFT_DCLICK, &Gripper::OnLeftDClick, this);
    Bind(wxEVT_MOTION, &Gripper::OnMotion, this);
    Bind(wxEVT_PAINT, &Gripper::OnPaint, this);
    Bind(wxEVT_MOUSE_CAPTURE_LOST, &Gripper::OnCaptureLost, this);
    Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent&) {});
    SetSizeHints(FromDIP(16), wxNOT_FOUND);
    SetCursor(wxCursor(wxCURSOR_SIZING));
    SetToolTip(_("Drag to move the toolbar, double click to move it back"));
}

void Gripper::OnLeftDown(wxMouseEvent& event)
{
    wxUnusedVar(event);
    m_offset = ::wxGetMousePosition() - GetGrandParent()->GetScreenPosition();
    if (!HasCapture()) {
        CaptureMouse();
    }
}

void Gripper::OnLeftUp(wxMouseEvent& event)
{
    wxUnusedVar(event);
    if (HasCapture()) {
        ReleaseMouse();
        if (m_moved) {
            static_cast<DebuggerToolBar*>(GetGrandParent())->SavePosition();
        }
    }
    m_moved = false;
}

void Gripper::OnLeftDClick(wxMouseEvent& event)
{
    wxUnusedVar(event);
    static_cast<DebuggerToolBar*>(GetGrandParent())->ResetPosition();
}

void Gripper::OnMotion(wxMouseEvent& event)
{
    if (HasCapture() && !event.LeftIsDown()) {
        // The release of the button was lost
        OnLeftUp(event);
        return;
    }
    if (!HasCapture()) {
        return;
    }
    // Use the screen position: this window moves together with the mouse
    auto* toolbar = static_cast<DebuggerToolBar*>(GetGrandParent());
    const wxPoint old_pos = toolbar->GetPosition();
    toolbar->MoveInsideParent(toolbar->GetParent()->ScreenToClient(::wxGetMousePosition() - m_offset));
    m_moved = m_moved || toolbar->GetPosition() != old_pos;
}

void Gripper::OnCaptureLost(wxMouseCaptureLostEvent& event)
{
    wxUnusedVar(event);
    m_moved = false;
}

void Gripper::OnPaint(wxPaintEvent& event)
{
    wxUnusedVar(event);
    wxAutoBufferedPaintDC dc(this);
    const wxRect rect = GetClientRect();
    dc.SetPen(DrawingUtils::GetPanelBgColour());
    dc.SetBrush(DrawingUtils::GetPanelBgColour());
    dc.DrawRectangle(rect);

    // Two columns of dots
    const int dot = FromDIP(2);
    const int step = dot * 2;
    const wxColour colour = wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT);
    dc.SetPen(colour);
    dc.SetBrush(colour);
    const int x = (rect.GetWidth() - dot - step) / 2;
    const int y = (rect.GetHeight() - dot - 3 * step) / 2;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 2; ++col) {
            dc.DrawRectangle(x + col * step, y + row * step, dot, dot);
        }
    }
}
