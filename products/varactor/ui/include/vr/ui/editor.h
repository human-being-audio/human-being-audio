// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor's 1280x800 editor built on hba::kit::Shell: TopBar, 3D Wavefolder Pleat Manifold & CdS Vactrol Stage,
// 6 Knob-Twister Deck stations, Motion/Matrix/Response overlays, Preset Library, and Macro Bar.
#pragma once

#include "vr/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace vr::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests:
    //   0 = Complex Osc & Sub
    //   1 = Wavefolder & CdS Vactrol LPG
    //   2 = Diode-Acid Filter
    //   3 = 32-Step Polymetric Sequencer & Arp
    //   4 = Envelopes & Voicing
    //   5 = Space & Drive
    //   6 = Motion overlay (tab 0..3 Mod 1..4, 4 Matrix, 5 Responses)
    //   7 = Preset Library overlay
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vr::ui
