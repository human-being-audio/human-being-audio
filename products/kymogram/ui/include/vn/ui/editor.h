// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kymogram's editor on hba::kit::Shell: the top bar, the caliper stage, six deck stations, Motion, the matrix and
// responses, the preset library and the macro bar.
#pragma once

#include "vn/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace vn::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: 0 Source, 1 Converter, 2 Filter, 3 Envelopes, 4 Space, 5 Voicing,
    // 6 Motion (tab 0..5 LFO 1..4 and Func 1..2, 6 Matrix, 7 Responses), 7 the preset library.
    void setFocus(int focus, int tab = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vn::ui
