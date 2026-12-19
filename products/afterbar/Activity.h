// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Roll.h"
#include "Services.h"

namespace afterbar {
class Activity final : public juce::Component {
  public:
    void follow(std::shared_ptr<Work> request) {
        current = std::move(request);
        tick();
    }
    void cancel() {
        if (current) {
            current->stop.request_stop();
            tick();
        }
    }
    bool cancelled() const { return current && current->stop.stop_requested(); }
    void tick() {
        if (!current)
            return;
        auto stage = cancelled() ? Stage::cancelling : current->stage.load();
        switch (stage) {
        case Stage::preparing:
            detail = "Preparing musical context";
            break;
        case Stage::waiting:
            detail = "Waiting for OpenAI";
            break;
        case Stage::checking:
            detail = "Checking the response";
            break;
        case Stage::reviewing:
            detail = "OpenAI review   /   second call";
            break;
        case Stage::rechecking:
            detail = "Checking the revised take";
            break;
        case Stage::cancelling:
            detail = "Cancelling   /   charges may apply";
            break;
        }
        const int seconds = int((juce::Time::getMillisecondCounterHiRes() - current->started) / 1000.);
        elapsed = juce::String(seconds / 60) + ":" + juce::String(seconds % 60).paddedLeft('0', 2);
        setDescription(current->title + ". " + detail + ". " + elapsed);
        repaint();
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        auto tint = cancelled() ? muted : accent;
        g.fillAll(ground);
        g.setColour(tint.withAlpha(.09f));
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 5);
        getLookAndFeel().drawSpinningWaitAnimation(g, tint, 10, (getHeight() - 29) / 2, 29, 29);
        int split = getWidth() / 2;
        label(g, current->title, {51, 0, split - 63, getHeight()}, 17, ink, true);
        label(g, detail, {split, 0, getWidth() - split - 96, getHeight()}, 15, tint);
        label(g, elapsed, {getWidth() - 90, 0, 72, getHeight()}, 17, ink, true, Justification::centredRight);
    }

  private:
    std::shared_ptr<Work> current;
    juce::String detail, elapsed;
};
} // namespace afterbar
