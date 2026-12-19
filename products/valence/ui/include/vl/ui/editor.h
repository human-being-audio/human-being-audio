// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vl/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>
#include <string>

namespace vl::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    Editor(Model& model, std::function<void()> showAbout);
    ~Editor();

    // Selects what the lower deck shows (see Focus in the UI theme); `tab` picks the source or motion tab.
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vl::ui
