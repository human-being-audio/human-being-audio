// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sistrum's 1280x800 editor built on hba::kit::Shell: TopBar, 3D Lathed Bronze Cymbal & Nodal Chladni Stage,
// Foot-Clutch & PhISEM Particle Chamber, 48-Band High-End Spectrum, 4-Lane Micro-Groove Ribbon,
// 6 Knob-Twister Deck stations, Motion/Matrix/Response overlays, Preset Library, and Macro Bar.
#pragma once

#include "ss/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace ss::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests:
    //   0 = 6-Osc Metallic Matrix & Stick
    //   1 = 24-Mode Bronze Plate & Foot-Clutch
    //   2 = PhISEM Granular Shaker & Envelopes
    //   3 = 4-Lane Polymetric Micro-Groove Sequencer
    //   4 = Console Drive, 12-Bit Crunch & Overhead Room
    //   5 = Envelopes, Kit Map & Output Voicing
    //   6 = Motion overlay (tab 0..3 Mod 1..4, 4 Matrix, 5 Responses)
    //   7 = Preset Library overlay
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ss::ui
