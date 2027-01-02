// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Apside editor built on hba::kit::DeckEditor: TopBar, 4D Limit-Cycle & Curved Jawari Hero Stage,
// 5 live Deck pages, Motion/Matrix/Response overlays, Preset Library, and Macro Bar.
#pragma once

#include "aps/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace aps::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests:
    //   0 = Orbit (4D Limit-Cycle Oscillator)
    //   1 = Bridge (Neural Jawari Curved-Bridge Contact Filter)
    //   2 = Tone (Tone Filter & Sub Anchor)
    //   3 = Envelopes & Voicing
    //   4 = Space & Output
    //   5 = Motion overlay (tab 0..3 Mod 1..4, 4 Matrix, 5 Responses)
    //   6 = Preset Library overlay
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace aps::ui
