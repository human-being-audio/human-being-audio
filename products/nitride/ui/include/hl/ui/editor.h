// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Nitride's editor built on hba::kit::Shell: TopBar, Optical Prism Hero Stage, 6 live Deck pages,
// Motion/Matrix/Response overlays, Preset Library, and Macro Bar.
#pragma once

#include "hl/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace hl::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests:
    //   0 = Osc A (Wavetable & Unison)
    //   1 = Osc B & Strike (Thru-Zero FM & Exciter)
    //   2 = Filter 1 & Drive
    //   3 = Filter 2 & Dual Routing
    //   4 = Envelopes & Voicing
    //   5 = Space & Output
    //   6 = Motion overlay (tab 0..3 Mod 1..4, 4 Matrix, 5 Responses)
    //   7 = Preset Library overlay
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hl::ui
