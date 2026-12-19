// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Tessera's editor built on hba::kit::Shell: TopBar, 2D Voronoi Timbre-Terrain Stage, 5 live Deck pages,
// Motion/Matrix/Response overlays, Preset Library, and Macro Bar.
#pragma once

#include "ts/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace ts::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests:
    //   0 = Stage (hero 2D Voronoi terrain)
    //   1 = Terrain page
    //   2 = Grain page
    //   3 = Filter & Sub page
    //   4 = Envelopes & Voicing page
    //   5 = Halo & Output page
    //   6 = Motion overlay (tab 0..3 Mod 1..4, 4 Matrix, 5 Responses)
    //   7 = Preset Library overlay
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ts::ui
