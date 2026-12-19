// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kindred's editor on the studio kit: the top bar, the stage (the map of sounds beside the nine pads, the modulation
// sources over them), the deck's pages (Browse, a pad's Sample and Envelope, the Pattern, Motion, the kits) and the
// macro bar, in the kit's frame.
#pragma once

#include "kd/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace kd::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: 0 Browse; 1 a pad, with `tab` the pad (0..8) plus 9 for each of its tabs
    // after Sample (9..17 its Envelope);
    // 2 the Pattern; 3 Motion (tab 0..3 the modulators, 4 the matrix, 5 the responses); 4 the kits.
    void setFocus(int focus, int tab = 0);
    int currentFocus() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace kd::ui
