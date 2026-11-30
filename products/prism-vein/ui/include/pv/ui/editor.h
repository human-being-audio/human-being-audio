// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "pv/ui/model.h"

#include <hba/ui/studio_editor.h>

#include <functional>
#include <memory>

namespace pv::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 762;
inline constexpr int kMinWidth = 960;
inline constexpr int kMinHeight = 572;

class Editor final : public hba::ui::StudioEditor {
  public:
    enum class View { color, lattice };

    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    void setView(View view);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pv::ui
