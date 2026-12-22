// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "pictures.h"

#include <memory>

namespace xd::ui {

// Begin a host gesture once per point touched, with one Undo step for the stroke.
class Stroke {
  public:
    explicit Stroke(Context& ctx) : ctx_(ctx) {}

    void write(std::size_t i, float value) {
        auto& m = ctx_.model;
        const auto id = kPoints[i];
        if (!held_[i])
            ctx_.settle(static_cast<int>(id));
        value = m.throughRoutes(id, std::clamp(value, -1.f, 1.f));
        if (m.get(id) == value)
            return;
        if (!held_[i]) {
            m.begin(id);
            held_[i] = true;
        }
        m.set(id, value);
    }

    void pen(visage::Point unit) {
        const int next = std::clamp(static_cast<int>(std::lround(unit.x * 16)), 0, 16);
        const float y = unit.y * 2 - 1;
        const int from = last_ < 0 ? next : last_;
        const int step = next < from ? -1 : 1;
        for (int j = from;; j += step) {
            if (j != 8) {
                const float t = next == from ? 1.f : static_cast<float>(j - from) / static_cast<float>(next - from);
                write(static_cast<std::size_t>(j < 8 ? j : j - 1), std::lerp(lastY_, y, t));
            }
            if (j == next)
                break;
        }
        last_ = next;
        lastY_ = y;
    }

    void finish() {
        for (std::size_t i = 0; i < held_.size(); ++i)
            if (held_[i]) {
                ctx_.model.end(kPoints[i]);
                held_[i] = false;
            }
        last_ = -1;
    }

  private:
    Context& ctx_;
    std::array<bool, kPoints.size()> held_{};
    int last_ = -1;
    float lastY_ = 0.f;
};

enum class Tool { trace, linear, reflectPositive, reflectNegative, soften, flip };

inline void reshape(Context& ctx, Tool tool) {
    auto& m = ctx.model;
    const auto p = m.restParams();
    const auto shape = Circuit(p).shape;
    Stroke stroke(ctx);
    if (tool == Tool::trace)
        m.begin(ParamId::shape);
    for (std::size_t i = 0; i < kPoints.size(); ++i) {
        const auto x = pointX(i);
        switch (tool) {
        case Tool::trace:
            stroke.write(i, static_cast<float>(shape(x)));
            break;
        case Tool::linear:
            stroke.write(i, x);
            break;
        case Tool::reflectPositive:
            if (x < 0)
                stroke.write(i, -p[kPoints[15 - i]]);
            break;
        case Tool::reflectNegative:
            if (x > 0)
                stroke.write(i, -p[kPoints[15 - i]]);
            break;
        case Tool::soften: {
            const auto at = [&](double dx) { return shape(std::clamp(x + dx, -1., 1.)); };
            stroke.write(i, static_cast<float>(.25 * (at(-.125) + 2 * at(0) + at(.125))));
            break;
        }
        case Tool::flip:
            stroke.write(i, -p[kPoints[i]]);
            break;
        }
    }
    if (tool == Tool::trace) {
        m.set(ParamId::shape, static_cast<float>(Shape::draw));
        m.end(ParamId::shape);
    }
    stroke.finish();
}

struct PenMode {
    bool pencil = true;
};

inline void drawEditor(Context& ctx, Graph& g, const std::shared_ptr<PenMode>& mode) {
    g.setInsets(20, 26, 20, 24);
    for (std::size_t i = 0; i < kPoints.size(); ++i) {
        const auto id = kPoints[i];
        auto h = hba::kit::handleY(ctx.model, std::string(spec(id).name), id);
        h.shown = [mode] { return !mode->pencil; };
        h.grabOnly = true;
        h.place = [&ctx, i, id](bool live) {
            const float y = live ? ctx.model.played(static_cast<int>(id)) : ctx.model.restParams()[id];
            return visage::Point{.5f + .5f * pointX(i), .5f + .5f * y};
        };
        h.pick = [&ctx, id](visage::Point u) { ctx.model.set(id, ctx.model.throughRoutes(id, 2. * u.y - 1.)); };
        g.addHandle(std::move(h));
    }
    const auto stroke = std::make_shared<Stroke>(ctx);
    g.setParts({.at = [mode](visage::Point) { return mode->pencil ? 0 : -1; },
                .press = [stroke](int, visage::Point u) { stroke->pen(u); },
                .drag = [stroke](visage::Point u) { stroke->pen(u); },
                .release = [stroke] { stroke->finish(); }});
    g.watch = [&ctx] { return pictureKey(ctx); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, mode, trace = std::make_shared<hba::kit::Trace>()](visage::Canvas& c, Graph& graph) {
        const auto& t = ctx.theme;
        const auto p = ctx.model.playedParams();
        const auto shape = Circuit(p).shape;
        hba::kit::drawGrid(c, graph, {-1, 1}, {{-1, "-1"}, {-.5f, ""}, {0, "0", true}, {.5f, ""}, {1, "+1"}}, {-1, 1},
                           {{-1, "-1"}, {-.5f, ""}, {0, "", true}, {.5f, ""}, {1, "+1"}});
        hba::kit::drawCaption(c, graph, "DRAW   /   AFTER DRIVE");
        caps(c, ctx, "FIXED ZERO", graph.toX(1) - ctx.px(82), ctx.px(2), ctx.px(12), .55f, 9, visage::Font::kRight,
             ctx.px(82));
        for (int i = 1; i < 16; ++i)
            if (i % 4)
                vline(c, graph.toX(static_cast<float>(i) / 16), graph.plotY(), graph.plotH(), 1, t.inkA(.06f));
        c.setColor(t.inkA(.19f));
        c.segment(graph.toX(0), graph.toY(0), graph.toX(1), graph.toY(1), 1, true);
        std::array<float, 257> values{};
        for (std::size_t i = 0; i < values.size(); ++i)
            values[i] = static_cast<float>(shape(static_cast<double>(i) / 128 - 1));
        trace->set(values, -1.f, 1.f);
        trace->draw(c, graph, hba::kit::Trace::Look::light, .5f);
        for (int i = 0; i <= 16; ++i) {
            if (i != 8 && !mode->pencil)
                continue;
            const float x = graph.toX(static_cast<float>(i) / 16);
            const float y = graph.toY(.5f + .5f * values[static_cast<std::size_t>(i) * 16]);
            const float r = ctx.px(i == 8 ? 4.2f : 3.4f);
            c.setColor(i == 8 ? t.ink : t.accent);
            c.circle(x - r, y - r, 2 * r);
            c.setColor(t.bg);
            c.circle(x - r * .56f, y - r * .56f, r * 1.12f);
        }
    };
}
} // namespace xd::ui
