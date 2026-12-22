// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "bn/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>
#include <string>

namespace bn::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bn::ui
