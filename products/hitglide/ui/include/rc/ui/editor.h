// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "rc/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace rc::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: a station (0 Trajectory, 1 Capture, 2 Fusion, 3 Filter, 4 Space, 5 Output),
    // Motion (6, with tab 0..3 the modulators, 4 the matrix, 5 the responses) or the library (7).
    void setFocus(int focus, int tab = 0);
    int currentFocus() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rc::ui
