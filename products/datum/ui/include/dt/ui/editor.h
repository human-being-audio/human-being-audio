// SPDX-License-Identifier: AGPL-3.0-or-later
// The whole interface behind one small, Visage-free header. The plugin shell attaches it to a native view;
// the off-screen harness and the tests drive it with no window at all.
#pragma once

#include "dt/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>
#include <string>

namespace dt::ui {

// The studio canvas: every kit editor is designed at 1280 x 800 and scales from there.
inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 600;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // Selects what the deck shows: a station (0 Play, 1 Core, 2 Impact, 3 Shape, 4 Master, 5 Compose) and its
    // tab, 6 motion (tab 0 Env 1, 1 Env 2, 2 LFO, 3 the matrix, 4 the responses) or 7 the library.
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dt::ui
