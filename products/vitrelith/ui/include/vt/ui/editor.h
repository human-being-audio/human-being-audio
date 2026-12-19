// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Vitrelith's editor built on hba::kit::Shell: TopBar, 3D Acoustic Resonance Chamber Hero Stage,
// 6 precision Deck pages, Motion/Matrix/Response overlays, Preset Library, and Macro Bar.
#pragma once

#include "vt/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace vt::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests:
    //   0 = Exciter (Hybrid Impulse + VPM + Sub)
    //   1 = Resonator (Dispersive Waveguide & Coupling)
    //   2 = Body & Formant (16-Mode Modal Body, Formant Skirt & Sculpt Filter)
    //   3 = Space (Acoustic Chamber & Output)
    //   4 = Voicing (Envelopes & Standard Studio Voicing)
    //   5 = Morph & Gestures (1-Gesture Morph & 4-Lane Free EG Looper)
    //   6 = Motion overlay (tab 0..3 Mod 1..4, 4 Matrix, 5 Responses)
    //   7 = Preset Library overlay
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vt::ui
