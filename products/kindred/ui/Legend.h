// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
// The family filter after a click on a family's chip. A plain click shows that family alone, or every family again
// when it already stood alone; a click with Command, Control or Shift adds or removes it. Nothing left means all.
std::uint32_t legendClick(std::uint32_t current, Family family, bool add);

// The strip along the map's foot: a chip for every family the map holds, with its colour, name and count, and the
// starred filter. Each chip is a button a keyboard and a screen reader reach.
class Legend final : public juce::Component {
  public:
    explicit Legend(Browser& browser);
    void refresh();
    void paint(Canvas& g) override;
    void resized() override;
    static constexpr float height = 40;

  private:
    Browser& browser;
    std::array<Action, kFamilies> chips;
    Action starred;
    std::array<bool, kFamilies> present{};
    const Library* seen = nullptr;
    bool counts = true;
    void layout();
};
} // namespace kd::ui
