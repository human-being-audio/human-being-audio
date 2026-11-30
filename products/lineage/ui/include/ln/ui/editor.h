// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ln/ui/model.h"

#include <hba/ui/studio_editor.h>

#include <functional>
#include <memory>

namespace ln::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 802;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 602;

class Editor final : public hba::ui::StudioEditor {
  public:
    enum class View { play, studio };

    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    void setView(View view);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ln::ui
