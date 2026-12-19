// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/hotspot.h>
#include <hba/kit/page.h>

#include <array>
#include <cmath>
#include <memory>

namespace sn::ui::rhythm {

constexpr int accent = static_cast<int>(choices::arpVelocity.size()) - 1;

inline int column(float x) { return std::clamp(static_cast<int>(x * kArpSteps), 0, kArpSteps - 1); }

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

    void draw(visage::Point u) {
        const int next = column(u.x);
        const float velocity = u.y * accent;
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

inline void add(hba::kit::PageOf<Context>& page, Context& ctx) {
    using hba::kit::Graph;
    using hba::kit::Hotspot;
    using hba::ui::colour::withAlpha;
    constexpr float left = hba::kit::kCentreX + 21.f, width = hba::kit::kCentreW - 39.f;
    constexpr float top = 160.f, label = 22.f, height = 56.f;
    auto& g = page.display(left, top, width, label + height);
    g.setInsets(0, label, 0, 0);
    auto brush = std::make_shared<Brush>(ctx.model);
    g.setParts({.at = [](visage::Point u) { return column(u.x); },
                .press = [brush](int, visage::Point u) { brush->draw(u); },
                .drag = [brush](visage::Point u) { brush->draw(u); },
                .release = [brush] { brush->finish(); }});

    auto row = std::make_shared<std::vector<Hotspot*>>();
    for (int i = 0; i < kArpSteps; ++i) {
        auto& key = page.own<Hotspot>(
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
            });
        key.setRow(row.get());
        row->push_back(&key);
        page.place(key, left + static_cast<float>(i) * width / kArpSteps, top + label, width / kArpSteps, height);
    }
    g.watch = [&ctx] {
        Key key;
        const auto& p = ctx.model.restParams();
        key.add(p[ParamId::arpLength]);
        key.add(p[ParamId::arpMode]);
        for (int i = 0; i < kArpSteps; ++i)
            key.add(p[arpStep(i)]);
        const auto& a = ctx.model.visuals().arp;
        key.add(static_cast<float>(a.length ? a.beat : -1));
        return key.asFloat();
    };
    g.animate = {};
    g.onPaint = [&ctx, row, brush](visage::Canvas& c, Graph& graph) {
        const auto& p = ctx.model.restParams();
        const auto& a = ctx.model.visuals().arp;
        const int now = p.choice(ParamId::arpMode) && a.length ? a.beat : -1;
        const int active = graph.held() ? brush->last : graph.hoveredPart();
        const int length = 1 + p.choice(ParamId::arpLength);
        const float dx = graph.plotW() / kArpSteps;
        caps(c, ctx, "VELOCITY   /   " + std::to_string(length) + (length == 1 ? " STEP" : " STEPS"), 0, 0, ctx.px(14));
        const std::string caption = active < 0 ? "Rest   –   125%"
                                               : std::to_string(active + 1) + "    " +
                                                     ctx.model.format(arpStep(active), p[arpStep(active)]) +
                                                     (active >= length ? "    outside loop" : "");
        text(c, ctx, caption, 0, 0, graph.plotW(), ctx.px(15), 11.f, .90f, Weight::medium, visage::Font::kRight,
             active < 0 ? ctx.theme.ink : ember());
        for (int i = 0; i < kArpSteps; ++i) {
            (*row)[static_cast<std::size_t>(i)]->sync();
            const int v = p.choice(arpStep(i));
            const float alpha = i == active || i == now ? 1.f : i >= length ? .16f : .76f;
            const float x = static_cast<float>(i) * dx;
            const float pad = ctx.px(i % 4 == 0 ? 3.f : 1.5f);
            const float w = dx - pad - ctx.px(1.5f);
            const float y = graph.toY(static_cast<float>(v) / accent);
            const auto colour = v > kArpUnity ? ember() : ice();
            c.setColor(ctx.theme.inkA(alpha * (i == now || i == active ? .19f : .065f)));
            c.roundedRectangle(x + pad, graph.plotY(), w, graph.plotH(), ctx.px(2.f));
            if (v) {
                c.setColor(withAlpha(colour, alpha * (i == now ? .67f : .32f)));
                c.roundedRectangle(x + pad, y, w, graph.toY(0) - y, ctx.px(2.f));
            }
            hline(c, x + pad, y - (v ? 0.f : ctx.px(2)), w, ctx.px(2),
                  i == now ? ctx.theme.ink : withAlpha(v ? colour : ctx.theme.ink, alpha * (v ? 1.f : .45f)));
        }
        if (length < kArpSteps)
            vline(c, dx * static_cast<float>(length), graph.plotY(), graph.plotH(), ctx.px(1.f), ember());
    };
    const auto button = [&](int i, const char* name, Action action) {
        auto& b = page.own<hba::kit::TextButton>(ctx, name, [&ctx, action] { change(ctx.model, action); });
        page.place(b, left + width * static_cast<float>(i) / 5.f, 244.f, width / 5.f, 26.f);
    };
    button(0, "3 + 3 + 2", Action::tresillo);
    button(1, "Skip", Action::skip);
    button(2, "Rotate", Action::rotate);
    button(3, "Reverse", Action::reverse);
    button(4, "Reset", Action::reset);
}
} // namespace sn::ui::rhythm
