// SPDX-License-Identifier: AGPL-3.0-or-later
#include "top_bar.h"

#include <visage/widgets.h>

#include <hba/ui/top_bar.h>

#include <cstdio>
#include <initializer_list>

namespace vl::ui {

TopBar::TopBar(Context& ctx, std::function<void()> showAbout)
    : context_(ctx), wordmark_(ctx, "valence", std::move(showAbout), 15.5f),
      prev_(
          ctx, "\xe2\x80\xb9", [this] { context_.model.stepPreset(-1); }, 19.0f),
      name_(
          ctx, "", [this] { context_.toggleLibrary(); }, 14.0f),
      next_(
          ctx, "\xe2\x80\xba", [this] { context_.model.stepPreset(1); }, 19.0f),
      slotA_(ctx, "A",
             [this] {
                 if (context_.model.isSlotB())
                     context_.model.toggleAB();
             }),
      slotB_(ctx, "B",
             [this] {
                 if (!context_.model.isSlotB())
                     context_.model.toggleAB();
             }),
      undo_(ctx, "Undo", [this] { context_.model.undo(); }), redo_(ctx, "Redo", [this] { context_.model.redo(); }) {
    wordmark_.setName("About Valence");
    wordmark_.setWeight(Weight::medium);
    wordmark_.setActive(true);
    wordmark_.setJustification(visage::Font::kLeft);
    prev_.setName("Previous preset");
    next_.setName("Next preset");
    name_.setName("Preset");
    name_.setActive(true);
    name_.setOnRightClick([this] { showPresetMenu(); });
    const auto copyMenu = [this] {
        hba::ui::showCopyABMenu(
            context_.model.isSlotB(), context_.model.isSlotB() ? &slotB_ : &slotA_, [this] { context_.model.copyAB(); },
            false);
    };
    slotA_.setOnRightClick(copyMenu);
    slotB_.setOnRightClick(copyMenu);
    for (visage::Frame* child :
         std::initializer_list<visage::Frame*>{&wordmark_, &prev_, &name_, &next_, &slotA_, &slotB_, &undo_, &redo_})
        addChild(child);
    context_.live.push_back(this);
    tick();
}

TopBar::~TopBar() { std::erase(context_.live, static_cast<Live*>(this)); }

void TopBar::showPresetMenu() { hba::ui::showStudioPresetMenu(context_.model, &name_); }

void TopBar::tick() {
    auto current = context_.model.presetName();
    if (current != shownPreset_) {
        shownPreset_ = std::move(current);
        name_.setLabel(shownPreset_.empty() ? "Init" : shownPreset_);
        category_.clear();
        number_.clear();
        const auto list = context_.model.presets();
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].name == shownPreset_) {
                category_ = list[i].category;
                char buf[8];
                std::snprintf(buf, sizeof buf, "%03d", static_cast<int>(i) + 1);
                number_ = buf;
                break;
            }
        }
        resized();
        redraw();
    }
    slotA_.setActive(!context_.model.isSlotB());
    slotB_.setActive(context_.model.isSlotB());
    undo_.setEnabled(context_.model.canUndo());
    redo_.setEnabled(context_.model.canRedo());

    libraryOpen_.target = context_.focus == Focus::library ? 1.0f : 0.0f;
    if (libraryOpen_.step(context_.dt, 0.05f))
        redraw();

    const auto& tel = context_.model.visuals();
    peakL_ = std::max(tel.peakDbLeft, peakL_ - 36.0f * context_.dt);
    peakR_ = std::max(tel.peakDbRight, peakR_ - 36.0f * context_.dt);
    const float key = peakL_ + peakR_ * 1.7f + tel.gainReductionDb * 3.0f;
    if (key != drawnKey_) {
        drawnKey_ = key;
        redraw();
    }
}

void TopBar::resized() {
    const auto px = [this](float v) { return context_.px(v); };
    const float h = height();
    wordmark_.setBounds(px(58.0f), 0.0f, px(80.0f), h);

    const float nameW =
        textWidth(context_, shownPreset_.empty() ? "Init" : shownPreset_, 14.0f, Weight::medium) + px(16.0f);
    const float cx = width() * 0.5f;
    name_.setBounds(cx - nameW * 0.5f, 0.0f, nameW, h);
    prev_.setBounds(cx - nameW * 0.5f - px(74.0f), 0.0f, px(28.0f), h - px(3.0f));
    const float catW = textWidth(context_, category_, 11.0f);
    next_.setBounds(cx + nameW * 0.5f + catW + px(22.0f), 0.0f, px(28.0f), h - px(3.0f));

    float x = px(1000.0f);
    for (auto* b : {&slotA_, &slotB_}) {
        b->setBounds(x, 0.0f, px(22.0f), h);
        x += px(24.0f);
    }
    x += px(6.0f);
    undo_.setBounds(x, 0.0f, px(38.0f), h);
    redo_.setBounds(x + px(44.0f), 0.0f, px(38.0f), h);
}

void TopBar::draw(visage::Canvas& canvas) {
    const auto px = [this](float v) { return context_.px(v); };
    canvas.setColor(colour::bg);
    canvas.rectangle(0.0f, 0.0f, width(), height());

    // Mark: the dual-orbital emblem in ink.
    const float cx = px(40.0f), cy = height() * 0.5f, r = px(9.0f);
    canvas.setColor(colour::ink);
    canvas.ring(cx - r, cy - r, 2.0f * r, px(1.6f));
    visage::Path lower, upper;
    lower.moveTo(cx - px(7.0f), cy - px(3.5f));
    lower.bezierTo(cx - px(3.0f), cy + px(6.0f), cx + px(3.0f), cy + px(6.0f), cx + px(7.0f), cy - px(3.5f));
    upper.moveTo(cx - px(7.0f), cy + px(3.5f));
    upper.bezierTo(cx - px(3.0f), cy - px(6.0f), cx + px(3.0f), cy - px(6.0f), cx + px(7.0f), cy + px(3.5f));
    canvas.stroke(lower, 0.0f, 0.0f, width(), height(), px(1.9f));
    canvas.setColor(colour::inkA(0.55f));
    canvas.stroke(upper, 0.0f, 0.0f, width(), height(), px(1.9f));

    // Preset number and category flank the name.
    const float nameX = name_.x(), nameW = name_.width();
    text(canvas, context_, number_, nameX - px(46.0f), 0.0f, px(40.0f), height(), 11.0f, 0.4f, Weight::regular,
         visage::Font::kRight);
    text(canvas, context_, category_, nameX + nameW + px(6.0f), 0.0f, px(160.0f), height(), 11.0f, 0.4f);

    // The name is the door to the library: a rule under it draws out from the centre while it is open.
    if (libraryOpen_.value > 0.01f) {
        const float half = (nameW * 0.5f - px(8.0f)) * libraryOpen_.value;
        canvas.setColor(colour::accentA(libraryOpen_.value));
        canvas.rectangle(nameX + nameW * 0.5f - half, cy + px(13.0f), 2.0f * half, std::max(1.0f, px(1.4f)));
    }

    // Output: two hairlines and the peak.
    const auto& tel = context_.model.visuals();
    const float mx = px(1150.0f), mw = px(64.0f);
    const float line = std::max(1.0f, px(1.4f));
    const float levels[2] = {peakL_, peakR_};
    for (int ch = 0; ch < 2; ++ch) {
        const float y = cy - px(2.5f) + static_cast<float>(ch) * px(5.0f);
        const float level = std::clamp((levels[ch] + 60.0f) / 60.0f, 0.0f, 1.0f);
        canvas.setColor(colour::inkA(0.16f));
        canvas.rectangle(mx, y, mw, line);
        canvas.setColor(levels[ch] > -0.3f || tel.gainReductionDb > 0.1f ? colour::alert : colour::ink);
        canvas.rectangle(mx, y, mw * level, line);
    }
    const float peak = std::max(peakL_, peakR_);
    char buf[16];
    if (peak < -90.0f)
        std::snprintf(buf, sizeof buf, "-inf");
    else
        std::snprintf(buf, sizeof buf, "%.1f", static_cast<double>(peak));
    text(canvas, context_, buf, width() - px(36.0f) - px(60.0f), 0.0f, px(60.0f), height(), 11.0f, 0.9f,
         Weight::regular, visage::Font::kRight);
    hline(canvas, 0.0f, height() - 0.5f, width(), 1.0f, colour::inkA(0.07f));
}

} // namespace vl::ui
