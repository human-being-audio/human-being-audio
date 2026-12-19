// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Pole Field's editor on the studio kit: the top bar, the stage (the morph cube, the response and the z-plane, and the
// stations), the deck's pages and the macro bar, in the kit's 1280 x 800 frame.
#pragma once

#include "pf/ui/model.h"

#include <hba/kit/editor.h>

#include <functional>
#include <memory>
#include <string>

namespace pf::ui {

inline constexpr int kDefaultWidth = 1280;
inline constexpr int kDefaultHeight = 800;
// setFocus's number for the Imprint page, which a dropped file shows.
inline constexpr int kImprintPage = 5;

class Editor : public hba::kit::EditorBase {
  public:
    explicit Editor(Model& model, std::function<void()> showAbout = {});
    ~Editor();

    // For screenshots and scripted tests: a station (0 Morph, 1 Filter, 2 Drive, 3 Sub, 4 Follow, 5 Imprint,
    // 6 Output), Motion (7, with tab 0..3 the modulators, 4 the matrix, 5 the responses) or the library (8).
    void setFocus(int focus, int tab = 0);
    // The Imprint corner (0..3) under a point in design pixels (1280 x 800), while the Imprint page shows; else -1.
    int imprintSlotAt(float designX, float designY) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pf::ui
