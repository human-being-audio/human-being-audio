// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sk/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace sk::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // Focus: 0 Field, 1 Phase, 2 Warp, 3 Space, 4 Output, 5 Motion (tabs 0..3 mods, 4 Matrix, 5 Responses), 6 Library.
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sk::ui
