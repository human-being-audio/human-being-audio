// SPDX-License-Identifier: GPL-3.0-or-later
// A narrow window's tabs for the stations of a product's stage (narrow.h: NarrowStage), each its name over what it is
// set to and the open one lit, drawn where the stage's Hotspots stand for a finger to press. Which stations there are,
// what each says and the colour it lights in are the product's.
#pragma once

#include "context.h"
#include "hotspot.h"

#include <visage/ui.h>

#include <cstddef>
#include <string>
#include <vector>

namespace hba::kit {

struct StationTab {
    std::string name;
    std::string brief; // what it is set to, in the few words a tab has room for
    unsigned light = 0;
    bool open = false;
};

// In design pixels: what stands clear between two tabs, and at each side of a tab's words, which keep one from its
// edges whatever this says.
struct StationTabGaps {
    float tabs = 0.0f, words = 0.0f;
};

class StationTabs {
  public:
    StationTabs(const Context& context, StationTabGaps gaps) : context_(context), gaps_(gaps) {}

    // How tall the row is, in the window's pixels: NarrowStage::stationsHeight.
    float height() const;
    // Shares the row out among the tabs. Its margins give way before a tab is narrower than a finger.
    void place(visage::Bounds row, const std::vector<Hotspot*>& tabs);
    // The tab at `index` of those placed.
    void draw(visage::Canvas& canvas, std::size_t index, const StationTab& tab) const;

  private:
    float centre(std::size_t index) const;
    float width() const;

    const Context& context_;
    StationTabGaps gaps_;
    // The row in design pixels. A middle tab's centre is on half a pixel, where a sum done in another order rounds its
    // words the other way: hence kept, not read back from the Hotspots.
    float left_ = 0.0f, across_ = 0.0f, top_ = 0.0f, foot_ = 0.0f, count_ = 1.0f;
};

} // namespace hba::kit
