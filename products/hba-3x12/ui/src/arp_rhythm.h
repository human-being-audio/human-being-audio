// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/hotspot.h>
#include <hba/kit/page.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace hx::ui::rhythm {

constexpr int accent = static_cast<int>(choices::arpVelocity.size()) - 1;

class Brush {
  public:
    explicit Brush(Model& model) : m(model) {}

    void paint(int i, int value) {
        const auto id = arpStep(i);
        if (m.get(id) == static_cast<float>(value))
            return;
        auto& open = held[static_cast<std::size_t>(i)];
        if (!open) {
            m.begin(id);
            open = true;
        }
        m.set(id, static_cast<float>(value));
    }

    void draw(int next, float velocity) {
        const int first = last < 0 ? next : last;
        for (int i = first;; i += next < first ? -1 : 1) {
            const float t = first == next ? 1.f : static_cast<float>(i - first) / static_cast<float>(next - first);
            paint(i, static_cast<int>(std::lround(std::lerp(lastValue, velocity, t))));
            if (i == next)
                break;
        }
        last = next;
        lastValue = velocity;
    }

    void finish() {
        for (int i = 0; i < kArpSteps; ++i)
            if (held[static_cast<std::size_t>(i)])
                m.end(arpStep(i));
        held.fill(false);
        last = -1;
    }

    int last = -1;

  private:
    Model& m;
    std::array<bool, kArpSteps> held{};
    float lastValue = 0.f;
};

enum class Action { tresillo, skip, rotate, reverse, reset };

inline void change(Model& m, Action action) {
    const auto p = m.restParams();
    const auto length = p.choice(ParamId::arpLength) + 1;
    const bool reset = action == Action::reset;
    Brush brush(m);
    for (int i = 0; i < (reset ? kArpSteps : length); ++i) {
        switch (action) {
        case Action::tresillo:
            brush.paint(i, i % 8 == 0 ? accent : i % 8 == 3 || i % 8 == 6 ? kArpUnity : 0);
            break;
        case Action::skip:
            brush.paint(i, std::array{accent, 0, 3, 2, 0, 4, 2, 0}[static_cast<std::size_t>(i % 8)]);
            break;
        case Action::rotate:
            brush.paint(i, p.choice(arpStep((i + length - 1) % length)));
            break;
        case Action::reverse:
            brush.paint(i, p.choice(arpStep(length - 1 - i)));
            break;
        case Action::reset:
            brush.paint(i, kArpUnity);
            break;
        }
    }
    if (reset && length != kArpSteps) {
        m.begin(ParamId::arpLength);
        m.set(ParamId::arpLength, kArpSteps - 1);
        m.end(ParamId::arpLength);
    }
    brush.finish();
}

// The sixteen steps' velocities, painted. Under fingers they wrap onto as many rows as give each step a finger's
// square, and a stroke keeps to the row it began in: up is louder, not the row above.
class Lane final : public hba::kit::Panel {
  public:
    static constexpr float kLabel = 22.f, kCells = 56.f;

    explicit Lane(Context& ctx) : Panel(ctx), ctx_(ctx), brush_(ctx.model) {
        for (int i = 0; i < kArpSteps; ++i) {
            auto& spot = spots_.emplace_back(std::make_unique<hba::kit::BarHotspot>(
                ctx,
                [&ctx, i] {
                    const auto& p = ctx.model.restParams();
                    const auto id = arpStep(i);
                    return std::string(spec(id).name) + ", " + ctx.model.format(id, p[id]) +
                           (i > p.choice(ParamId::arpLength) ? ", outside loop" : "") + ", press to cycle";
                },
                [&ctx, i] {
                    Brush b(ctx.model);
                    b.paint(i, (ctx.model.restParams().choice(arpStep(i)) + 1) % (accent + 1));
                    b.finish();
                }));
            spot->setRow(&spotRow_);
            spotRow_.push_back(spot.get());
            addChild(spot.get()); // its press is the lane's, which paints
        }
    }

    void resized() override {
        columns_ = columnsIn(width());
        const float w = cellW(), h = cellH();
        for (int i = 0; i < kArpSteps; ++i)
            spots_[static_cast<std::size_t>(i)]->setBounds(static_cast<float>(i % columns_) * w,
                                                           top() + static_cast<float>(i / columns_) * h, w, h);
    }

    ~Lane() override { brush_.finish(); }

    void tick() override {
        if (isDrawing() && key() != drawnKey_)
            redraw();
    }
    void draw(visage::Canvas& canvas) override {
        drawnKey_ = key();
        drawSteps(canvas);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int step = stepAt(e.position);
        if (held_ >= 0 || step < 0 || e.shouldTriggerPopup())
            return;
        held_ = hover_ = step;
        button_ = e.button_id;
        paint(e.position);
        setCursorStyle(visage::MouseCursor::Dragging);
        redraw();
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (held_ < 0)
            return;
        paint(e.position);
        redraw();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (held_ < 0 || (e.button_id != button_ && !e.isCancelled()))
            return;
        held_ = -1;
        hover_ = stepAt(e.position);
        brush_.finish();
        redraw();
    }
    void mouseMove(const visage::MouseEvent& e) override {
        if (const int step = stepAt(e.position); held_ < 0 && step != hover_) {
            hover_ = step;
            setCursorStyle(step >= 0 ? visage::MouseCursor::Dragging : visage::MouseCursor::Arrow);
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (held_ < 0)
            hover_ = -1;
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }

    hba::kit::Span narrowHeight(float width) const override {
        const float rows = static_cast<float>(kArpSteps / columnsIn(px(width)));
        const float finger = (hba::ui::TouchRouter::kSquare + 1.f) / ctx_.scale;
        return {kLabel + rows * finger, kLabel + rows * std::max(finger, 1.5f * kCells)};
    }

  private:
    int columnsIn(float width) const {
        for (const int columns : {kArpSteps, kArpSteps / 2})
            if (!ctx_.touch || width >= static_cast<float>(columns) * (hba::ui::TouchRouter::kTarget + .5f))
                return columns;
        return kArpSteps / 4;
    }
    int rows() const { return kArpSteps / columns_; }
    float top() const { return px(kLabel); }
    float cellW() const { return width() / static_cast<float>(columns_); }
    float cellH() const { return std::max(1.f, height() - px(kLabel)) / static_cast<float>(rows()); }
    float between() const { return rows() > 1 ? px(6.f) : 0.f; } // clear over each row's bars
    int columnAt(float x) const { return std::clamp(static_cast<int>(x / cellW()), 0, columns_ - 1); }
    int stepAt(visage::Point at) const { // -1 on the caption
        if (at.y < top() || at.y > height() || at.x < 0.f || at.x > width())
            return -1;
        return std::min(static_cast<int>((at.y - top()) / cellH()), rows() - 1) * columns_ + columnAt(at.x);
    }
    void paint(visage::Point at) {
        const int row = held_ / columns_;
        const float foot = top() + static_cast<float>(row + 1) * cellH();
        const float level = std::clamp((foot - at.y) / (cellH() - between()), 0.f, 1.f);
        brush_.draw(row * columns_ + columnAt(at.x), level * accent);
    }

    std::uint64_t key() const {
        Key key;
        const auto& p = ctx_.model.restParams();
        key.add(p[ParamId::arpLength]);
        key.add(p[ParamId::arpMode]);
        for (int i = 0; i < kArpSteps; ++i)
            key.add(p[arpStep(i)]);
        const auto& a = ctx_.model.visuals().arp;
        key.add(static_cast<float>(a.length ? a.beat : -1));
        return key.value();
    }

    void drawSteps(visage::Canvas& c) {
        using hba::ui::colour::withAlpha;
        const auto& p = ctx_.model.restParams();
        const auto& a = ctx_.model.visuals().arp;
        const int now = p.choice(ParamId::arpMode) && a.length ? a.beat : -1;
        const int active = held_ >= 0 ? brush_.last : hover_;
        const int length = 1 + p.choice(ParamId::arpLength);
        const float dx = cellW();
        caps(c, ctx_, "VELOCITY   /   " + std::to_string(length) + (length == 1 ? " STEP" : " STEPS"), 0, 0, px(14));
        const std::string caption = active < 0 ? "Rest   –   125%"
                                               : std::to_string(active + 1) + "    " +
                                                     ctx_.model.format(arpStep(active), p[arpStep(active)]) +
                                                     (active >= length ? "    outside loop" : "");
        text(c, ctx_, caption, 0, 0, width(), px(15), 11.f, .90f, Weight::medium, visage::Font::kRight,
             active < 0 ? ctx_.theme.ink : ember());
        for (int i = 0; i < kArpSteps; ++i) {
            spots_[static_cast<std::size_t>(i)]->sync();
            const int v = p.choice(arpStep(i));
            const float alpha = i == active || i == now ? 1.f : i >= length ? .16f : .76f;
            const float x = static_cast<float>(i % columns_) * dx;
            const float pad = px(i % 4 == 0 ? 3.f : 1.5f);
            const float w = dx - pad - px(1.5f);
            const float cell = top() + static_cast<float>(i / columns_) * cellH() + between();
            const float h = cellH() - between();
            const float y = cell + (1.0f - static_cast<float>(v) / accent) * h;
            const auto colour = v > kArpUnity ? ember() : ice();
            c.setColor(ctx_.theme.inkA(alpha * (i == now || i == active ? .19f : .065f)));
            c.roundedRectangle(x + pad, cell, w, h, px(2.f));
            if (v) {
                c.setColor(withAlpha(colour, alpha * (i == now ? .67f : .32f)));
                c.roundedRectangle(x + pad, y, w, cell + h - y, px(2.f));
            }
            hline(c, x + pad, y - (v ? 0.f : px(2)), w, px(2),
                  i == now ? ctx_.theme.ink : withAlpha(v ? colour : ctx_.theme.ink, alpha * (v ? 1.f : .45f)));
            if (rows() > 1) // which comes after which
                tabular(c, ctx_, std::to_string(i + 1), x + pad, cell + h - px(14), px(11), 9.f, alpha * .7f,
                        Weight::regular, visage::Font::kCenter, w);
        }
        if (length < kArpSteps) { // at the end of its last step
            const int last = length - 1;
            vline(c, dx * static_cast<float>(last % columns_ + 1),
                  top() + static_cast<float>(last / columns_) * cellH() + between(), cellH() - between(), px(1.f),
                  ember());
        }
    }

    Context& ctx_;
    Brush brush_;
    std::vector<std::unique_ptr<hba::kit::BarHotspot>> spots_;
    std::vector<hba::kit::Hotspot*> spotRow_;
    int columns_ = kArpSteps, held_ = -1, hover_ = -1;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    std::uint64_t drawnKey_ = 0;
};

struct Rhythm {
    Lane* lane = nullptr;
    std::array<hba::kit::TextButton*, 5> buttons{};
};

inline Rhythm add(hba::kit::PageOf<Context>& page, Context& ctx) {
    constexpr float left = hba::kit::kCentreX + 21.f, width = hba::kit::kCentreW - 39.f;
    Rhythm out;
    out.lane = &page.own<Lane>(ctx);
    page.place(*out.lane, left, 160.f, width, Lane::kLabel + Lane::kCells);
    page.group("Edit");
    const auto button = [&](std::size_t i, const char* name, Action action) {
        auto& b = page.own<hba::kit::TextButton>(ctx, name, [&ctx, action] { change(ctx.model, action); });
        page.place(b, left + width * static_cast<float>(i) / 5.f, 244.f, width / 5.f, 26.f);
        out.buttons[i] = &b;
    };
    button(0, "3 + 3 + 2", Action::tresillo);
    button(1, "Skip", Action::skip);
    button(2, "Rotate", Action::rotate);
    button(3, "Reverse", Action::reverse);
    button(4, "Reset", Action::reset);
    return out;
}
} // namespace hx::ui::rhythm
