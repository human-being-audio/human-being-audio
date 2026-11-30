// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "theme.h"

#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace dt::ui {

using ParamFrame = hba::ui::ParamFrameBase<Context, ParamId, ParamSpec, ParamKind>;
using Knob = hba::ui::StandardKnob<ParamFrame>;
using Row = hba::ui::StandardRow<ParamFrame, ParamKind>;
using Chip = hba::ui::StandardChip<ParamFrame>;

// The shared studio pill (its default style is Datum's: ink colour::onColour on an active pill).
using PillButton = hba::ui::PillButton<Context>;
static_assert(hba::ui::PillStyle{}.activeInk == colour::onColour);

// Large sculptural luminous dial for the 6 hero macros in SCULPT (the shared default HeroKnobStyle is Datum's).
using HeroKnob = hba::ui::HeroKnob<ParamFrame>;

// Direct-drag H2..H6 harmonic bar editor for ANATOMY 01 CORE.
class HarmonicBars final : public visage::Frame, public Live {
  public:
    HarmonicBars(Context& ctx, unsigned accent) : context_(ctx), accent_(accent) {
        context_.live.push_back(this);
        syncCache();
    }

    ~HarmonicBars() override { std::erase(context_.live, static_cast<Live*>(this)); }

    void tick() override {
        bool changed = false;
        for (int i = 0; i < 5; ++i) {
            const float v = context_.model.get(paramAt(i));
            if (std::abs(v - cached_[static_cast<std::size_t>(i)]) > 1e-4f)
                changed = true;
        }
        if (changed) {
            syncCache();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        syncCache();
        const float sc = context_.scale;
        const float w = width();
        const float h = height();
        hba::ui::drawPanel(canvas, sc, 0.0f, 0.0f, w, h, colour::window, metric::radiusSmall);

        const float padX = 8.0f * sc;
        const float padTop = 6.0f * sc;
        const float labelH = 14.0f * sc;
        const float plotH = std::max(10.0f * sc, h - padTop - labelH - 4.0f * sc);
        const float slotW = (w - 2.0f * padX) / 5.0f;
        const float barW = std::max(8.0f * sc, slotW - 10.0f * sc);
        const char* labels[5] = {"H2", "H3", "H4", "H5", "H6"};

        for (int i = 0; i < 5; ++i) {
            const float v = std::clamp(cached_[static_cast<std::size_t>(i)], 0.0f, 1.0f);
            const float bx = padX + static_cast<float>(i) * slotW + (slotW - barW) * 0.5f;
            const bool hot = (i == hovered_ || i == dragging_);

            canvas.setColor(colour::track);
            canvas.roundedRectangle(bx, padTop, barW, plotH, 3.0f * sc);

            const float fh = std::max(2.0f * sc, plotH * v);
            if (v > 0.002f) {
                canvas.setColor(colour::withAlpha(accent_, hot ? 0.96f : 0.78f));
                canvas.roundedRectangle(bx, padTop + plotH - fh, barW, fh, 3.0f * sc);
            }

            hba::ui::drawLabel(canvas, sc, labels[i], padX + static_cast<float>(i) * slotW, h - labelH - 1.0f * sc,
                               slotW, labelH, hot ? colour::text : colour::textDim, visage::Font::kCenter, 9.2f,
                               Weight::semibold);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int idx = hitIndex(e.position.x);
        if (idx != hovered_) {
            hovered_ = idx;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = -1;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int idx = hitIndex(e.position.x);
        if (idx < 0)
            return;
        const ParamId id = paramAt(idx);
        if (e.repeatClickCount() >= 2) {
            context_.model.begin(id);
            context_.model.set(id, spec(id).def);
            context_.model.end(id);
            syncCache();
            redraw();
            return;
        }
        dragging_ = idx;
        context_.model.begin(id);
        applyY(idx, e.position.y);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_ < 0)
            return;
        applyY(dragging_, e.position.y);
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (dragging_ < 0)
            return;
        context_.model.end(paramAt(dragging_));
        dragging_ = -1;
        redraw();
    }

  private:
    static constexpr ParamId paramAt(int idx) noexcept {
        constexpr std::array<ParamId, 5> ids{ParamId::harm2, ParamId::harm3, ParamId::harm4, ParamId::harm5,
                                             ParamId::harm6};
        return ids[static_cast<std::size_t>(std::clamp(idx, 0, 4))];
    }

    int hitIndex(float x) const {
        const float padX = context_.px(8.0f);
        const float inner = std::max(1.0f, width() - 2.0f * padX);
        const float norm = (x - padX) / inner;
        if (norm < 0.0f || norm > 1.0f)
            return -1;
        return std::clamp(static_cast<int>(norm * 5.0f), 0, 4);
    }

    void applyY(int idx, float y) {
        const float padTop = context_.px(6.0f);
        const float labelH = context_.px(18.0f);
        const float plotH = std::max(10.0f, height() - padTop - labelH);
        const float v = std::clamp(1.0f - (y - padTop) / plotH, 0.0f, 1.0f);
        context_.model.set(paramAt(idx), v);
        cached_[static_cast<std::size_t>(idx)] = v;
        redraw();
    }

    void syncCache() {
        for (int i = 0; i < 5; ++i)
            cached_[static_cast<std::size_t>(i)] = context_.model.get(paramAt(i));
    }

    Context& context_;
    unsigned accent_;
    std::array<float, 5> cached_{};
    int hovered_ = -1;
    int dragging_ = -1;
};

} // namespace dt::ui
