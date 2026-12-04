// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ln/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>
#include <string>

namespace ln::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 600;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: focuses a station (0..7), motion (8 + tab 0..7), or library (9).
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ln::ui
