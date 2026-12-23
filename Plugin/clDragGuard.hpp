#pragma once

#include <wx/utils.h>

/// Finds out that the release of the left button was lost during a drag (a dialog, a screen lock...). Ask it from a
/// timer.
///
/// The state of the button can be newer than the events that wait in the queue: a button that is up only once can still
/// be followed by a normal "left up" event. So it must be up several times in a row.
class clDragGuard
{
public:
    void Reset() { m_ups = 0; }

    bool IsReleaseLost()
    {
        m_ups = ::wxGetMouseState().LeftIsDown() ? 0 : m_ups + 1;
        return m_ups >= kMaxUps;
    }

private:
    static constexpr int kMaxUps = 4;
    int m_ups = 0;
};
