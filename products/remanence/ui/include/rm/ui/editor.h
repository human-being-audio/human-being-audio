// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Remanence's editor on the studio kit: top bar, split hero stage (live Jiles-Atherton ferromagnetic B-H
// hysteresis loop + interactive 4-head tape transport timeline + five live stations), deck pages, and macro bar.
#pragma once

#include "rm/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace rm::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: a station (0 Tape, 1 Heads, 2 Dub Loop, 3 Tone, 4 Output),
    // Motion (5, with tab 0..3 the modulators, 4 the matrix, 5 the responses) or the library (6).
    void setFocus(int focus, int tab = 0);
    int currentFocus() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rm::ui
