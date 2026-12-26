// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The Strata's prints as a row of tiles, in the order the sound runs through them, the live sound last. One tile is
// lit: the sound the controls show. Pressing a print opens it; pressing it again, or the live sound, closes it.
#pragma once

#include "panels.h"

#include <hba/kit/hotspot.h>
#include <hba/kit/wheel.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace ln::ui {

class PrintRow final : public Panel {
  public:
    explicit PrintRow(Context& context);
    ~PrintRow() override;

    void resized() override { arrange(); }
    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseMove(const visage::MouseEvent& e) override { hover(placeAt(e.position.x)); }
    void mouseExit(const visage::MouseEvent&) override { hover(-1); }
    void mouseDown(const visage::MouseEvent& e) override;
    bool mouseWheel(const visage::MouseEvent& e) override;

    // The keyboard goes to the live sound's tile: where it was is gone once a print closes.
    void focusLive() { spots_[live]->requestKeyboardFocus(); }

  private:
    // As many tiles as fit a finger; a longer chain shows kWindow of them between a step to either end.
    static constexpr int kTiles = 5, kWindow = 4;
    enum Place { earlier = 0, firstTile = 1, later = firstTile + kTiles, live, placeCount };
    struct Span {
        float x = 0.0f, w = 0.0f;
        bool shown() const { return w > 0.0f; }
    };

    int count() const { return static_cast<int>(context_.model.prints().size()); }
    bool windowed() const { return count() > kTiles; }
    const PrintTile* tileAt(int place) const;
    int placeAt(float x) const;
    std::string nameOf(int place) const;
    std::string tipOf(int place) const;
    void press(int place);
    void show(int first);
    void arrange();
    void hover(int place);
    void drawTile(visage::Canvas& canvas, const Span& span, const PrintTile& tile, bool open, bool hovered) const;

    std::array<hba::kit::Hotspot*, placeCount> spots_{};
    std::vector<hba::kit::Hotspot*> row_;
    std::array<Span, placeCount> spans_{};
    int first_ = 0;
    hba::kit::WheelSteps wheelSteps_{*this};
    int hovered_ = -1;
    int count_ = -1;
    int open_ = 0;
    std::optional<std::uint64_t> revision_;
};

} // namespace ln::ui
