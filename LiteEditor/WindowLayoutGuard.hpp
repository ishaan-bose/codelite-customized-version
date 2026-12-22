#pragma once

#include <utility>
#include <wx/gdicmn.h>

class wxWindow;

/// Linux only: make sure that every visible part of a window gets its place on the screen.
///
/// GTK marks a control when it needs a new layout, and passes the request on to the parents until it finds one that is
/// marked already. Sometimes, for example after the window is maximised, a parent keeps an old mark. From then on every
/// request stops there: a pane or a page that is shown later stays empty, although wxWidgets knows the right size,
/// until the user changes the size of the window. This class finds such a control and removes the old marks.
class WindowLayoutGuard
{
public:
    /// Check all the visible children of `root`. Call it in idle time.
    /// Returns true when a window will be shown later in this idle time, so another check is needed.
    bool Check(wxWindow* root);

private:
    bool CheckChildren(wxWindow* parent);

    // The last repaired control and its size. The same one is not repaired twice in a row, so this can never loop
    std::pair<void*, wxSize> m_last_repaired{nullptr, wxDefaultSize};
    bool m_found_missing = false;
    int m_repeat_count = 0;
};
