// SPDX-License-Identifier: GPL-3.0-or-later
// The top bar every kit editor shares: the product's mark and name (the door to About), the preset
// with its number and category between arrows (the door to the library), the processor's CPU use, Mutate and its
// amount where the product marks parameters to vary, A/B, undo and redo, the output meter, and the editor's size
// (the door to the size menu) where a plug-in hosts the editor.
#pragma once

#include "controls.h"

#include <array>
#include <functional>
#include <string>

namespace hba::kit {

struct TopBarConfig {
    std::string wordmark;                                                           // "valence"
    std::function<void(visage::Canvas&, float cx, float cy, float scale)> drawMark; // in the theme's ink
    std::function<void()> showAbout;
    std::function<void()> toggleLibrary;
    std::function<bool()> libraryOpen;
    std::function<void(visage::Frame& anchor)> presetMenu; // right-click on the name
    struct Meter {
        float peakDbLeft = -96.0f, peakDbRight = -96.0f, gainReductionDb = 0.0f;
    };
    std::function<Meter()> meter;
};

// The CPU figure as the top bar shows it ("CPU 2.4%", "CPU 12%"), from a share of each block's time (1 = all of it).
std::string cpuLoadText(float load);

class TopBar final : public visage::Frame, public Live {
  public:
    TopBar(Context& ctx, TopBarConfig config);
    ~TopBar() override;

    void tick() override;
    void resized() override;
    void draw(visage::Canvas& canvas) override;

  private:
    // What the meter shows, in whole pixels and the read-out's text: what it draws, and what it redraws on a change of.
    struct MeterLook {
        std::array<long, 2> bar{};
        std::array<bool, 2> over{};
        long reduction = -1; // the gain-reduction mark's width, -1 when there is none
        std::array<char, 16> readout{};
        bool operator==(const MeterLook&) const = default;
    };
    MeterLook meterLook() const;
    // The amounts Mutate offers, the one set marked; a click on the amount steps to the next, round again.
    void showMutateAmounts(visage::Frame& anchor);
    void stepMutateAmount();

    Context& context_;
    TopBarConfig config_;
    TextButton wordmark_, prev_, name_, next_, mutate_, mutateAmount_, slotA_, slotB_, undo_, redo_, size_;
    std::string shownPreset_, category_, number_;
    int shownAmount_ = -1; // the Mutate amount the label shows, in whole percent
    int filesSeen_ = 0;    // Model::presetFilesChanged when the number was read: a rename or an import renumbers
    float peakL_ = -96.0f, peakR_ = -96.0f, gainReduction_ = 0.0f;
    MeterLook drawnMeter_;
    int shownPercent_ = -1;
    // The processor's CPU use (Model::cpuLoad) as drawn, read again twice a second so the figure can be read.
    std::string cpuText_;
    float cpuRight_ = 0.0f; // where the figure ends, set in resized()
    double cpuReadAt_ = -1.0;
    Smooth libraryOpen_;
};

} // namespace hba::kit
