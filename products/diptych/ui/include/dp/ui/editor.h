// SPDX-License-Identifier: AGPL-3.0-or-later
// Diptych's editor on the studio kit: the top bar, the stage (the two filters' responses and the circuit's, drawn
// from the formulas the engine plays, with a handle on each filter; the circuit's wiring; the stations), the deck's
// pages and the macro bar, in the kit's 1280 x 800 frame.
#pragma once

#include "dp/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace dp::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 600;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: a station (0 Filter 1, 1 Filter 2, 2 Circuit, 3 Follow, 4 Output), Motion
    // (5, with tab 0..3 the modulators, 4 the matrix, 5 the responses) or the library (6).
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dp::ui
