// SPDX-License-Identifier: GPL-3.0-or-later
// juce::AsyncUpdater for a processor whose update the audio thread asks for: a parameter listener hears automation
// there, and a session can load there, and JUCE's triggerAsyncUpdate posts to the system queue, which "may block
// (and in general will do on most OSes)" (juce_AsyncUpdater.h). Here a request only sets an atomic; a timer on the
// message thread runs handleAsyncUpdate within a tick of it, as Backplane's Quality change does.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <juce_events/juce_events.h>

#include <atomic>

namespace hba::host {

class RealtimeAsyncUpdater : private juce::Timer {
  public:
    static constexpr int kTicksPerSecond = 30;

    // Without a message thread there is none to run the update: a processor made that way calls handleAsyncUpdate
    // itself, as each product's listener does when no MessageManager exists.
    RealtimeAsyncUpdater() {
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            startTimerHz(kTicksPerSecond);
    }
    ~RealtimeAsyncUpdater() override = default;
    RealtimeAsyncUpdater(const RealtimeAsyncUpdater&) = delete;
    RealtimeAsyncUpdater& operator=(const RealtimeAsyncUpdater&) = delete;

    // Any thread, the audio thread included.
    void triggerAsyncUpdate() noexcept HBA_NONBLOCKING { pending_.store(true, std::memory_order_release); }
    void cancelPendingUpdate() noexcept { pending_.store(false, std::memory_order_release); }
    // First in the processor's destructor: the timer belongs to this base, which outlives the processor's own
    // members, so a tick during their destruction would update what is already gone.
    void stopUpdates() noexcept {
        stopTimer();
        cancelPendingUpdate();
    }
    bool isUpdatePending() const noexcept { return pending_.load(std::memory_order_acquire); }
    // The message thread: a pending update, now.
    void handleUpdateNowIfNeeded() {
        if (pending_.exchange(false, std::memory_order_acq_rel))
            handleAsyncUpdate();
    }

    virtual void handleAsyncUpdate() = 0;

  private:
    void timerCallback() final { handleUpdateNowIfNeeded(); }

    std::atomic<bool> pending_{false};
};

} // namespace hba::host
