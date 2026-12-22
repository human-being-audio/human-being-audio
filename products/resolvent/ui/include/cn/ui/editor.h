// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Resolvent's editor on the studio kit: top bar, the Field (every partial on its way to the harmony, over the
// spectrum in and out), four stations, the deck's pages and the macro bar.
#pragma once

#include "cn/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>

namespace cn::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: a station (0 Glide, 1 Target, 2 Echo, 3 Output), Motion (4, with tab 0..3
    // the modulators, 4 the matrix, 5 the responses) or the library (5).
    void setFocus(int focus, int tab = 0);
    int currentFocus() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cn::ui
