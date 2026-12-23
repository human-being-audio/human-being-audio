// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "st/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace st::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: a station (0 Knobs, 1 Sound, 2 Track), Motion (3, with tab 0..3 the
    // modulators, 4 the matrix, 5 the responses) or the library (4).
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace st::ui
