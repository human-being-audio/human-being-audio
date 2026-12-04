// SPDX-License-Identifier: AGPL-3.0-or-later
// The whole interface behind one small, Visage-free header. The plugin shell attaches it to a native view; the
// off-screen harness and the tests drive it with no window at all.
#pragma once

#include "pv/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>
#include <string>

namespace pv::ui {

// The studio canvas: every kit editor is designed at 1280 x 800 and scales from there.
inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 600;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // Selects what the deck shows: a station (0 Colour, 1 Chords, 2 Space, 3 Vowel, 4 Shield, 5 Sub, 6 Tame,
    // 7 Output), 8 Motion (tab: the modulators, then the matrix and the responses) or 9 the library.
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pv::ui
