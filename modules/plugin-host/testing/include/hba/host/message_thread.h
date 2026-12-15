// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: the message thread's turn, as a host gives it between blocks or after loading a session. The products
// build with JUCE_MODAL_LOOPS_PERMITTED=0, so JUCE's runDispatchLoopUntil is not there: on macOS the run loop runs,
// elsewhere JUCE's own dispatch step (juce_Messaging_linux.cpp, juce_Messaging_windows.cpp) is called until it is
// over.
#pragma once

#include <juce_events/juce_events.h>

#if JUCE_MAC
#include <CoreFoundation/CoreFoundation.h>
#else
namespace juce::detail {
bool dispatchNextMessageOnSystemQueue(bool returnIfNoPendingMessages);
}
#endif

namespace hba::host {

inline void runMessageThread(double seconds = 0.25) {
#if JUCE_MAC
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false);
#else
    const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    while (juce::Time::getMillisecondCounterHiRes() < end)
        juce::detail::dispatchNextMessageOnSystemQueue(true);
#endif
}

// Runs the message thread until `done()` holds or `seconds` pass, and returns done(): for what arrives on a timer's
// tick (hba/host/realtime_updater.h) rather than as a message already queued.
template <typename Done> bool runMessageThreadUntil(Done&& done, double seconds = 2.0) {
    const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    while (!done() && juce::Time::getMillisecondCounterHiRes() < end)
        runMessageThread(0.01);
    return done();
}

} // namespace hba::host
