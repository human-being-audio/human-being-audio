// SPDX-License-Identifier: AGPL-3.0-or-later
// The bottom row: a five-octave keyboard lighting what sounds, by part, and the theory lens card.
#pragma once

#include "control.h"

#include <array>
#include <cstdint>

namespace lg::ui {

class KeyboardPanel final : public Panel {
  public:
    explicit KeyboardPanel(Context& context) : Panel(context) {}
    void draw(visage::Canvas& canvas) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;

  private:
    void live() override;
    int keyAt(visage::Point position) const;
    std::array<std::array<std::uint64_t, 2>, kRoleCount> shown_{};
    int hoverKey_ = -1;
};

class LensCard final : public Panel {
  public:
    explicit LensCard(Context& context) : Panel(context) {}
    void draw(visage::Canvas& canvas) override;

  private:
    void sync() override;
    void live() override;

    struct Shown {
        bool playing = false;
        ItemRef item;
        int span = -1;
        bool operator==(const Shown&) const = default;
    };
    Shown current() const;
    Shown shown_;
};

} // namespace lg::ui
