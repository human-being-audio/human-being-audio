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

    // Selects what the deck shows by the number of a Focus (the stations, then Motion, then the library); a Motion
    // `tab` is a modulator, then the matrix and the responses.
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pv::ui
