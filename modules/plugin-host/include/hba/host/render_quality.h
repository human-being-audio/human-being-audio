// SPDX-License-Identifier: GPL-3.0-or-later
// The on-render Quality (hba/core/render_quality.h) a processor keeps. It is a property of the state tree every
// product saves whole, not a host parameter: it takes no automation slot and adds nothing to the parameter list.
// Presets and A/B set parameters and leave it where it is. A session saved without it renders as live.
//
// A product whose Quality sets its buffers or its latency reads played() where it prepares its engine, so the switch
// allocates only where its live Quality already does and the latency it reports is the step it plays at. That follows
// a host which says it will render before it prepares: VST3's setupProcessing before activation, the Audio Unit's
// setNonRealtime before prepareToPlay. A host that only marks blocks offline as it plays them (VST3's process mode in
// each block) gets the live step until it next prepares. A product that changes its oversampling block by block at
// one latency reads played() in each block and follows either. For the first kind, a choice changed in the middle of
// a render applies from the next one: the engine is not torn down under a bounce.
#pragma once

#include <hba/core/render_quality.h>
#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <atomic>
#include <functional>

namespace hba::host {

inline const juce::Identifier kRenderQualityProperty{"renderQuality"};

class RenderQuality final : private juce::ValueTree::Listener {
  public:
    // `tree`: the processor's state tree (hba::host::sessionTree), which a loaded session replaces in place;
    // `steps`: how many steps the product's Quality has.
    RenderQuality(juce::ValueTree& tree, int steps) : tree_(tree), steps_(std::max(1, steps)) {
        tree_.addListener(this);
        sync();
    }
    ~RenderQuality() override { tree_.removeListener(this); }
    RenderQuality(const RenderQuality&) = delete;
    RenderQuality& operator=(const RenderQuality&) = delete;

    // The chosen step, or hba::core::kRenderAsLive. Any thread.
    int step() const noexcept { return step_.load(std::memory_order_acquire); }

    // The step the engine prepares at with the live Quality at `live`. Any thread.
    int played(int live, bool offline) const noexcept {
        return std::clamp(hba::core::renderedQuality(live, step(), offline), 0, steps_ - 1);
    }

    // Synths that can change their live step but need matching host compensation latch
    // the render floor at preparation. A block flag alone cannot change the reported delay.
    void prepare(bool offline) noexcept {
        floor_.store(offline ? step() : hba::core::kRenderAsLive, std::memory_order_relaxed);
    }
    int prepared(int live) const noexcept {
        return std::clamp(hba::core::renderedQuality(live, floor_.load(std::memory_order_relaxed), true), 0,
                          steps_ - 1);
    }

    // Message thread: keeps `step` in the session (kRenderAsLive removes it).
    void set(int step) {
        if (step < 0 || step >= steps_)
            tree_.removeProperty(kRenderQualityProperty, nullptr);
        else
            tree_.setProperty(kRenderQualityProperty, step, nullptr);
    }

    // Called when the chosen step becomes another one, on the thread that changed it (the message thread for set(),
    // the host's for a session it loads). What a product keeps that was rendered at the old step, such as an export
    // ready to drag, is dropped here.
    std::function<void()> onChange;

  private:
    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& property) override {
        if (tree == tree_ && property == kRenderQualityProperty)
            sync();
    }
    void valueTreeRedirected(juce::ValueTree&) override { sync(); }

    // A session read back from XML holds the step as text.
    static int read(const juce::var& kept) {
        if (kept.isInt() || kept.isInt64())
            return static_cast<int>(kept);
        const auto text = kept.toString().trim();
        return text.isNotEmpty() && text.length() < 4 && text.containsOnly("0123456789") ? text.getIntValue() : -1;
    }

    void sync() {
        const int kept = read(tree_.getProperty(kRenderQualityProperty));
        const int next = kept >= 0 && kept < steps_ ? kept : hba::core::kRenderAsLive;
        if (step_.exchange(next, std::memory_order_acq_rel) != next && onChange)
            onChange();
    }

    juce::ValueTree& tree_;
    const int steps_;
    std::atomic<int> step_{hba::core::kRenderAsLive};
    std::atomic<int> floor_{hba::core::kRenderAsLive};
};

} // namespace hba::host
