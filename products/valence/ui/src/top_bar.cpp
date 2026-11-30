// SPDX-License-Identifier: AGPL-3.0-or-later
#include "top_bar.h"

#include <embedded/vl_brand.h>
#include <hba/ui/top_bar.h>

#include <algorithm>
#include <cstdio>
#include <initializer_list>

namespace vl::ui {

TopBar::TopBar(Context& ctx, std::function<void()> showAbout)
    : context_(ctx), prevPreset_(ctx, "\xe2\x80\xb9", [this] { context_.model.stepPreset(-1); }),
      presetName_(ctx, "HyperSaw Cathedral", [this] { showPresetMenu(); }),
      nextPreset_(ctx, "\xe2\x80\xba", [this] { context_.model.stepPreset(1); }),
      undo_(ctx, "Undo", [this] { context_.model.undo(); }), redo_(ctx, "Redo", [this] { context_.model.redo(); }),
      ab_(ctx, "A", [this] { context_.model.toggleAB(); }) {
    prevPreset_.setName("Previous preset");
    nextPreset_.setName("Next preset");
    presetName_.setAccessibilityPrefix("Preset");
    ab_.setAccessibilityPrefix("Compare slot");

    addChild(&wordmark_);
    hba::ui::setupWordmarkButton(wordmark_, std::move(showAbout),
                                 [this](visage::Canvas& canvas) { drawWordmark(canvas); });

    prevPreset_.setAccent(colour::textDim);
    presetName_.setAccent(colour::text);
    nextPreset_.setAccent(colour::textDim);

    ab_.setAlternateAction([this] { context_.model.copyAB(); });
    ab_.setOnRightClick([this] {
        hba::ui::showCopyABMenu(context_.model.isSlotB(), &ab_, [this] { context_.model.copyAB(); }, false);
    });

    for (visage::Frame* child :
         std::initializer_list<visage::Frame*>{&prevPreset_, &presetName_, &nextPreset_, &undo_, &redo_, &ab_}) {
        addChild(child);
    }

    context_.live.push_back(this);
    tick();
}

TopBar::~TopBar() { std::erase(context_.live, static_cast<Live*>(this)); }

void TopBar::tick() {
    auto current = context_.model.presetName();
    if (current != shownPreset_) {
        shownPreset_ = std::move(current);
        presetName_.setLabel(shownPreset_.empty() ? "Init HyperSaw" : shownPreset_);
    }

    hba::ui::syncHistoryButtons(undo_, redo_, ab_, context_.model.canUndo(), context_.model.canRedo(),
                                context_.model.isSlotB(), colour::filt, colour::osc);
    redraw();
}

void TopBar::showPresetMenu() { hba::ui::showStudioPresetMenu(context_.model, &presetName_); }

void TopBar::drawWordmark(visage::Canvas& canvas) {
    hba::ui::drawBrandWordmark(canvas, wordmark_, brand::valence_logotype_on_dark_svg, 1520.0f / 334.0f, 24.0f, 8.0f,
                               context_.scale);
}

void TopBar::draw(visage::Canvas& canvas) {
    drawPanel(canvas, context_, 0.0f, 0.0f, width(), height(), colour::panel, metric::radius);

    const float sc = context_.scale;
    const auto& tel = context_.model.visuals();

    // Subtitle architecture badge in center-right gap
    const float tagW = 310.0f * sc;
    const float tagX = width() - 180.0f * sc - tagW;
    drawLabel(canvas, context_, "DUAL-FILTER HYPERSAW \xc2\xb7 WAVETABLE \xc2\xb7 ADAA2", tagX, 0.0f, tagW, height(),
              colour::textFaint, visage::Font::kRight, 9.2f, Weight::semibold);

    // Stereo output true-peak meter on right
    const float meterW = 152.0f * sc;
    const float meterH = 26.0f * sc;
    const float meterX = width() - meterW - 10.0f * sc;
    const float meterY = (height() - meterH) * 0.5f;
    canvas.saveState();
    canvas.setPosition(meterX, meterY);
    hba::ui::drawStereoOutputMeter(canvas, sc, 2.0f * sc, meterW, tel.peakDbLeft, tel.peakDbRight, tel.gainReductionDb,
                                   -0.3f, colour::alert);
    canvas.restoreState();
}

void TopBar::resized() {
    const auto px = [this](float v) { return context_.px(v); };
    const float h = height();
    const float bh = px(30.0f);
    const float y = (h - bh) * 0.5f;

    wordmark_.setBounds(px(4.0f), 0.0f, px(142.0f), h);

    float x = px(156.0f);
    const float arrW = px(26.0f);
    const float nameW = px(244.0f);
    prevPreset_.setBounds(x, y, arrW, bh);
    x += arrW + px(3.0f);
    presetName_.setBounds(x, y, nameW, bh);
    x += nameW + px(3.0f);
    nextPreset_.setBounds(x, y, arrW, bh);
    x += arrW + px(14.0f);

    undo_.setBounds(x, y, px(48.0f), bh);
    x += px(48.0f) + px(4.0f);
    redo_.setBounds(x, y, px(48.0f), bh);
    x += px(48.0f) + px(4.0f);
    ab_.setBounds(x, y, px(30.0f), bh);
}

} // namespace vl::ui
