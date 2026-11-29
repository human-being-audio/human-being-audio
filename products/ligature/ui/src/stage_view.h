// SPDX-License-Identifier: AGPL-3.0-or-later
// Hardware-inspired live performance deck ("Stage Mode"): glowing Section Launch Pads, animated Chromatic Bridge
// Portals with press-and-hold Escalating Build, interactive Mood x Energy XY Harmonic Orb, 4-Part Performance Mixer,
// and a giant tactile New Idea command deck.
#pragma once

#include "control.h"

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace lg::ui {

class StageView final : public Panel {
  public:
    explicit StageView(Context& context);
    ~StageView() override;

    void draw(visage::Canvas& canvas) override;

    class OrbPad;

  private:
    void sync() override;
    void layoutChildren() override;
    void live() override;

    void paintSectionPad(const Paint& p, const Control& c, int section) const;
    void paintBridgePad(const Paint& p, const Control& c, int bridge) const;

    // Top deck: Section Launch Pads & Chromatic Bridge Portal Pads
    ControlPool sectionPads_;
    ControlPool bridgePads_;

    // Bottom-left: Interactive Mood x Energy XY Harmonic Orb
    std::unique_ptr<OrbPad> orb_;

    // Bottom-center: 4-Part Performance Mixer & Live Counterpoint/Kick toggles
    struct Strip {
        std::unique_ptr<Control> prevStyle;
        std::unique_ptr<Control> nextStyle;
        std::unique_ptr<Control> mute;
        std::unique_ptr<Control> solo;
        std::unique_ptr<Control> lock;
        std::unique_ptr<Control> mutate;
        std::unique_ptr<Control> dragMidi;
    };
    std::array<Strip, 4> strips_;
    Control hocket_;
    Control contrary_;
    Control kickMode_;
    Control syncKick_;

    // Bottom-right: Idea Machine Command Deck
    Control newIdea_;
    Control rollShapes_;
    Control unlockAll_;
    Segmented depth_;
    Control dropBreath_;
    Control recRiff_;

    // Bridge hold gesture tracking
    int pressedBridge_ = -1;
    bool held_ = false;
    bool wasHeld_ = false;
    std::chrono::steady_clock::time_point pressTime_{};

    // Animation & live metering
    float animPhase_ = 0.0f;
    std::array<float, 4> roleHeat_{};
    float orbPulse_ = 0.0f;
    bool riffRecShown_ = false;
    bool sidechainShown_ = false;
};

} // namespace lg::ui
