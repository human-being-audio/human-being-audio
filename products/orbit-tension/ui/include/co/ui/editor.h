// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Orbit Tension's editor on the studio kit: top bar, Orbital Morph Arena hero stage with 4 interactive FX nodes,
// live cross-feedback filaments, and tactile Spring/Latch Morph Orb, followed by the deck pages and macro bar.
#pragma once

#include "co/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace co::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: stations 0..3 (Nodes A..D), 4 (Routing), 5 (Tone), 6 (Output),
    // 7 (Motion, with tab 0..3 modulators, 4 matrix, 5 responses), or 8 (Library).
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace co::ui
