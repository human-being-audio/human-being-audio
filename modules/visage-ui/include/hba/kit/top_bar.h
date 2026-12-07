// SPDX-License-Identifier: GPL-3.0-or-later
// The top bar every kit editor shares: the product's mark and name (the door to About), the preset
// with its number and category between arrows (the door to the library), A/B, undo and redo, the
// output meter, and the editor's size (the door to the size menu) where a plug-in hosts the editor.
#pragma once

#include "controls.h"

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

class TopBar final : public visage::Frame, public Live {
  public:
    TopBar(Context& ctx, TopBarConfig config);
    ~TopBar() override;

    void tick() override;
    void resized() override;
    void draw(visage::Canvas& canvas) override;

  private:
    Context& context_;
    TopBarConfig config_;
    TextButton wordmark_, prev_, name_, next_, slotA_, slotB_, undo_, redo_, size_;
    std::string shownPreset_, category_, number_;
    int filesSeen_ = 0; // Model::presetFilesChanged when the number was read: a rename or an import renumbers
    float peakL_ = -96.0f, peakR_ = -96.0f, gainReduction_ = 0.0f;
    float drawnKey_ = 0.0f;
    int shownPercent_ = -1;
    Smooth libraryOpen_;
};

} // namespace hba::kit
