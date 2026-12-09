// SPDX-License-Identifier: GPL-3.0-or-later
// The whole interface behind one small, Visage-free header.
#pragma once

#include "lc/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>
#include <string>

namespace lc::ui {

// The studio canvas: every kit editor is designed at 1280 x 800 and scales from there.
inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // Selects what the deck shows: a station (0 Cut, 1 Slice, 2 Impact, 3 Glitch, 4 Resonance, 5 Output) with its tab
    // (Cut: the procedure 0..7, -1 the one that plays; Impact, Glitch, Resonance: their tabs), 6 Motion (tab: Mod 1,
    // Mod 2, the matrix, the responses) or 7 the library.
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lc::ui
