// SPDX-License-Identifier: GPL-3.0-or-later
#include "top_bar.h"

#include "pad_art.h"

#include <hba/ui/top_bar.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>

namespace lc::ui {

namespace {
constexpr float kMeterWidth = 114.0f;
// The limiter is the identity up to 0.88 (-1.1 dBFS); above it the meter shows the shoulder.
constexpr float kLimiterKneeDb = -1.1f;
} // namespace

TopBar::TopBar(Context& context, std::function<void()> showAbout)
    : context_(context), previous_(context, "\u2039", [this] { context_.model.stepPreset(-1); }),
      presetName_(context, "", [this] { showPresetMenu(); }),
      next_(context, "\u203a", [this] { context_.model.stepPreset(1); }),
      save_(context, "Save", [this] { context_.model.savePreset(); }),
      undo_(context, "Undo", [this] { context_.model.undo(); }),
      redo_(context, "Redo", [this] { context_.model.redo(); }),
      ab_(context, "A", [this] { context_.model.toggleAB(); }),
      surface_(context, "surface", "Surface", {"Pad", "Classic"}, colour::accent),
      subAnchor_(context, "subAnchor", "Sub", colour::cyan, true), limiter_(context, "limiter", "LIM", colour::amber) {
    previous_.setName("Previous preset");
    next_.setName("Next preset");
    presetName_.setAccessibilityPrefix("Preset");
    ab_.setAccessibilityPrefix("Compare slot");
    addChild(&wordmark_);
    hba::ui::setupWordmarkButton(wordmark_, std::move(showAbout), [this](visage::Canvas& canvas) {
        drawWordmark(canvas, 0.0f, 0.0f, wordmark_.width(), wordmark_.height(), context_.scale,
                     wordmark_.hasKeyboardFocus());
    });

    for (visage::Frame* child : std::initializer_list<visage::Frame*>{&previous_, &presetName_, &next_, &save_, &undo_,
                                                                      &redo_, &ab_, &surface_, &subAnchor_, &limiter_})
        addChild(child);

    save_.setAccent(colour::textDim);
    ab_.setAlternateAction([this] { context_.model.copyAB(); });
    ab_.setOnRightClick(
        [this] { hba::ui::showCopyABMenu(context_.model.isSlotB(), &ab_, [this] { context_.model.copyAB(); }); });

    context_.live.push_back(this);
    tick();
}

TopBar::~TopBar() { std::erase(context_.live, static_cast<Live*>(this)); }

void TopBar::showPresetMenu() { hba::ui::showStudioPresetMenu(context_.model, &presetName_); }

void TopBar::tick() {
    auto current = context_.model.presetName();
    if (current != shownPreset_) {
        shownPreset_ = std::move(current);
        presetName_.setLabel(shownPreset_);
    }
    hba::ui::syncHistoryButtons(undo_, redo_, ab_, context_.model.canUndo(), context_.model.canRedo(),
                                context_.model.isSlotB(), colour::accent, colour::rose);

    // Sync active surface accent colour
    const bool onPad = context_.model.getNormalised("surface") < 0.5f;
    const unsigned activeCol = onPad ? colour::programArgb(context_.model.visuals().padActiveProgram) : colour::accent;
    surface_.setAccent(activeCol);

    const auto& v = context_.model.visuals();
    const float peakDbL = meter_.peakDbLeft(), peakDbR = meter_.peakDbRight(), grDb = meter_.reductionDb();
    meter_.update(v.outputPeakL, v.outputPeakR, v.limiterGrDb);
    if (std::abs(meter_.peakDbLeft() - peakDbL) > 0.05f || std::abs(meter_.peakDbRight() - peakDbR) > 0.05f ||
        std::abs(meter_.reductionDb() - grDb) > 0.02f)
        redraw();
}

void TopBar::draw(visage::Canvas& canvas) {
    drawPanel(canvas, context_, 0.0f, 0.0f, width(), height(), colour::panel, metric::radius);

    // Stereo output peak meter, with the limiter's gain reduction, on the right edge.
    const float sc = context_.scale;
    const float meterW = kMeterWidth * sc;
    const float meterH = hba::ui::meter::kTotalDesignHeight * sc + 4.0f * sc;
    canvas.saveState();
    canvas.setPosition(width() - meterW - 8.0f * sc, (height() - meterH) * 0.5f);
    hba::ui::drawStereoOutputMeter(canvas, sc, 2.0f * sc, meterW, meter_.peakDbLeft(), meter_.peakDbRight(),
                                   meter_.reductionDb(), kLimiterKneeDb, colour::rose);
    canvas.restoreState();
}

void TopBar::resized() {
    const auto px = [this](float v) { return context_.px(v); };
    const float bh = px(28.0f);
    const float y = (height() - bh) * 0.5f;
    const float arrow = px(26.0f);
    const float gap = px(4.0f);

    wordmark_.setBounds(px(10.0f), px(4.0f), px(136.0f), height() - px(8.0f));

    float x = px(158.0f);
    previous_.setBounds(x, y, arrow, bh);
    x += arrow + gap;
    presetName_.setBounds(x, y, px(216.0f), bh);
    x += px(216.0f) + gap;
    next_.setBounds(x, y, arrow, bh);
    x += arrow + px(8.0f);
    save_.setBounds(x, y, px(50.0f), bh);
    x += px(50.0f) + px(14.0f);

    undo_.setBounds(x, y, px(44.0f), bh);
    x += px(44.0f) + gap;
    redo_.setBounds(x, y, px(44.0f), bh);
    x += px(44.0f) + px(8.0f);
    ab_.setBounds(x, y, px(34.0f), bh);

    // Right side: [Pad | Classic] [Sub Anchor] [LIM] [Peak Meter]
    float rx = width() - px(kMeterWidth + 20.0f); // the meter and its margins
    const float limW = px(58.0f);
    rx -= limW;
    limiter_.setBounds(rx, y, limW, bh);

    rx -= px(8.0f);
    const float subW = px(124.0f);
    rx -= subW;
    subAnchor_.setBounds(rx, y, subW, bh);

    rx -= px(12.0f);
    const float surfW = px(150.0f);
    rx -= surfW;
    surface_.setBounds(rx, y, surfW, bh);
}

} // namespace lc::ui
