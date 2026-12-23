#pragma once

#include "clSashGrabber.h"
#include "cl_command_event.h"
#include "codelite_exports.h"

#include <wx/splitter.h>

/// A splitter with a border that is easy to grab. Double click the border to restore its original position.
class WXDLLIMPEXP_SDK clThemedSplitterWindow : public wxSplitterWindow, public clSashOwner
{
public:
    clThemedSplitterWindow() = default;
    clThemedSplitterWindow(wxWindow* parent,
                           wxWindowID id = wxID_ANY,
                           const wxPoint& pos = wxDefaultPosition,
                           const wxSize& size = wxDefaultSize,
                           long style = wxSP_3D,
                           const wxString& name = "splitterWindow");
    ~clThemedSplitterWindow() override;
    bool Create(wxWindow* parent,
                wxWindowID id = wxID_ANY,
                const wxPoint& pos = wxDefaultPosition,
                const wxSize& size = wxDefaultSize,
                long style = wxSP_3D,
                const wxString& name = "splitterWindow");

    /// Place the border at `ratio` (0.0 - 1.0) of the window size, and keep the proportion when the window is resized.
    /// If `config_name` is not empty, the position chosen by the user is remembered, and used instead of `ratio` the
    /// next time.
    void SetSashRatio(double ratio, const wxString& config_name = wxEmptyString);

    /// Is the mouse on (or near) the border, or is the border being dragged?
    bool IsSashHot() const { return m_isSashHot; }

    // clSashOwner
    wxWindow* GetSashWindow() const override { return const_cast<clThemedSplitterWindow*>(this); }
    int GetSashAt(const wxPoint& pt) const override;
    bool CancelSashDrag() override;

protected:
    bool SashHitTest(int x, int y) override;
    int OnSashPositionChanging(int newSashPosition) override;
    void OnDoubleClickSash(int x, int y) override;
    void OnEnterSash() override;
    void OnLeaveSash() override;

    void OnSizeRatio(wxSizeEvent& event);
    void OnDragStart(wxMouseEvent& event);
    void OnDragEnd(wxMouseEvent& event);
    void OnDragMotion(wxMouseEvent& event);
    void ApplyRatio(double ratio);
    double GetRatio() const;
    void SaveRatio();
    void SetSashHot(bool hot);

private:
    wxString m_configName;
    double m_defaultRatio = 0;
    double m_pendingRatio = 0;
    bool m_isSashHot = false;
};
