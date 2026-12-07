// SPDX-License-Identifier: GPL-3.0-or-later
// Whether a processor plays MPE (MIDI Polyphonic Expression: each note on its own channel, with its own bend, pressure
// and slide; hba::host::MidiExpressionParser::setMpe). It says how the player's controller sends, not what the sound
// is, so it is a property of the state tree every product saves whole rather than a host parameter: it takes no
// automation slot, and presets and A/B leave it where it is. A session saved without it plays as before MPE, every
// channel moving every note.
#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include <atomic>

namespace hba::host {

inline const juce::Identifier kMpeProperty{"mpe"};

class MpeSwitch final : private juce::ValueTree::Listener {
  public:
    // `tree`: the processor's state tree (hba::host::sessionTree), which a loaded session replaces in place.
    explicit MpeSwitch(juce::ValueTree& tree) : tree_(tree) {
        tree_.addListener(this);
        sync();
    }
    ~MpeSwitch() override { tree_.removeListener(this); }
    MpeSwitch(const MpeSwitch&) = delete;
    MpeSwitch& operator=(const MpeSwitch&) = delete;

    // Any thread.
    bool on() const noexcept { return on_.load(std::memory_order_acquire); }

    // Message thread. Off leaves nothing in the session, so a set that never turned it on saves as it did before.
    void set(bool on) {
        if (on)
            tree_.setProperty(kMpeProperty, true, nullptr);
        else
            tree_.removeProperty(kMpeProperty, nullptr);
    }

  private:
    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& property) override {
        if (tree == tree_ && property == kMpeProperty)
            sync();
    }
    void valueTreeRedirected(juce::ValueTree&) override { sync(); }

    // A session read back from XML holds the flag as text ("1"), which reads as true.
    void sync() { on_.store(static_cast<bool>(tree_.getProperty(kMpeProperty, false)), std::memory_order_release); }

    juce::ValueTree& tree_;
    std::atomic<bool> on_{false};
};

} // namespace hba::host
