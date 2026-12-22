// SPDX-License-Identifier: GPL-3.0-or-later
// For tests that open JUCE windows on the desktop, in place of juce::ScopedJuceInitialiser_GUI. On X11, JUCE walks up
// the window tree whenever any window moves or the focus does, and a window on the way, another test's or the window
// manager's, may have just closed. JUCE's app ignores that error and so does Visage while an editor is on screen; a
// test has neither, and Xlib's own handler would end it.
#pragma once

#include <juce_events/juce_events.h>

namespace hba::host {

#if JUCE_LINUX
// Lets pass the one error a window closed meanwhile gives that walk. Any other goes to the handler there before, which
// is Xlib's: it names the request and ends the test.
class IgnoreClosedWindows {
  public:
    IgnoreClosedWindows();
    ~IgnoreClosedWindows();
    IgnoreClosedWindows(const IgnoreClosedWindows&) = delete;
    IgnoreClosedWindows& operator=(const IgnoreClosedWindows&) = delete;
};
#endif

struct DesktopTest {
#if JUCE_LINUX
    const IgnoreClosedWindows ignoring; // until JUCE has closed its connection, which any late error comes before
#endif
    const juce::ScopedJuceInitialiser_GUI gui;
};

} // namespace hba::host
