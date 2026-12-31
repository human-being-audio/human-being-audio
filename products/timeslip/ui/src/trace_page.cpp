// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"
#include "tile.h"
#include <cstdio>

#include <hba/kit/controls.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/ui/touch_router.h>

#include <array>
#include <vector>

namespace tl::ui {
namespace {
using Button = hba::kit::TextButton;
using Page = hba::kit::PageOf<Context>;
using hba::ui::colour::withAlpha;

struct View {
    int beats = 2;
    bool hold = false;
    TraceRoll held;
    const TraceRoll& roll(const Context& ctx) const { return hold ? held : ctx.model.visuals().engine.traces; }
};

std::string valueText(std::size_t lane, float v) {
    if (lane == 3)
        return std::to_string(static_cast<int>(std::round(24 * v))) + " st";
    if (lane == 4 && std::abs(v) < 0.005f)
        return "C";
    return std::to_string(static_cast<int>(std::round(std::abs(v) * 100))) + (lane == 4 ? (v < 0 ? " L" : " R") : "%");
}

class TraceTile final : public SourceTile {
  public:
    TraceTile(Context& ctx, std::size_t lane, const View& view)
        : SourceTile(
              ctx, [lane] { return static_cast<int>(kTraceFirst + lane); },
              [lane] { return std::string(kModSources[kTraceFirst + lane].name); },
              [&ctx, lane] { ctx.selectLink(static_cast<int>(kTraceFirst + lane)); }),
          lane_(lane), view_(view) {}
    void refreshTargets() {
        const auto next = ctx_.targets(static_cast<int>(kTraceFirst + lane_));
        if (next != targets_) {
            targets_ = next;
            redraw();
        }
    }
    void draw(visage::Canvas& canvas) override {
        const auto& roll = view_.roll(ctx_);
        const auto& info = kModSources[kTraceFirst + lane_];
        const bool selected = ctx_.traceLane == static_cast<int>(lane_);
        const auto px = [this](float v) { return ctx_.px(v); };
        const float w = width(), h = height(), pad = px(11), label = std::min(h * 0.35f, px(29)), base = h - px(10),
                    span = base - label;
        const unsigned ink = selected ? ctx_.theme.accent
                                      : (lane_ >= 4   ? bandColour(2)
                                         : lane_ >= 2 ? gateColour()
                                                      : bandColour(0));
        canvas.setColor(selected ? withAlpha(ink, 0.12f) : ctx_.theme.inkA(hover_ ? 0.09f : 0.038f));
        canvas.roundedRectangle(0, 0, w, h, px(6));
        if (selected ||
            (ctx_.hoverParam >= 0 && ctx_.model.sourceMoves(static_cast<int>(kTraceFirst + lane_), ctx_.hoverParam)))
            hline(canvas, pad, 0, w - 2 * pad, px(2), ink);
        text(canvas, ctx_, std::string(info.tag), pad, 0, w * 0.55f, label, 12, selected ? 1.0f : 0.86f,
             Weight::medium);
        const auto current = roll.past(lane_, 0);
        const auto value = (!roll.count || (lane_ == 3 && !roll.voiced && std::abs(current) < 0.02f))
                               ? std::string("–")
                               : valueText(lane_, current);
        text(canvas, ctx_, value, w * 0.5f, 0, w * 0.5f - pad, label, 11, 0.72f, Weight::medium, visage::Font::kRight);
        if (targets_.count) {
            const float x = pad + px(8) + hba::kit::textWidth(ctx_, info.tag, 12, Weight::medium);
            const float available = w - x - pad - px(7) - hba::kit::textWidth(ctx_, value, 11, Weight::medium);
            std::string to = ctx_.model.destName(targets_.dest);
            if (targets_.count > 1)
                to += "  +" + std::to_string(targets_.count - 1);
            if (hba::kit::textWidth(ctx_, to, 10.5f) > available - px(18))
                to = std::to_string(targets_.count) + (targets_.count == 1 ? " link" : " links");
            const float mid = label * 0.5f;
            canvas.setColor(ink);
            canvas.segment(x, mid, x + px(10), mid, 1, true);
            canvas.segment(x + px(7), mid - px(3), x + px(10), mid, 1, true);
            canvas.segment(x + px(7), mid + px(3), x + px(10), mid, 1, true);
            text(canvas, ctx_, to, x + px(15), 0, available - px(15), label, 10.5f, 0.94f, Weight::regular,
                 visage::Font::kLeft, ink);
        }
        const float centre = info.bipolar ? base - span * 0.5f : base;
        hline(canvas, pad, centre, w - pad * 2, 1, ctx_.theme.inkA(0.18f));
        for (int j = 1; j < view_.beats; ++j)
            vline(canvas, pad + (w - 2 * pad) * static_cast<float>(j) / static_cast<float>(view_.beats), label, span, 1,
                  ctx_.theme.inkA(0.13f));
        const int n = view_.beats * TraceRoll::resolution, cursor = roll.phase % n;
        const auto x = [&](int i) { return pad + (w - pad * 2) * static_cast<float>(i) / static_cast<float>(n - 1); };
        const auto y = [&](int i) { return centre - span * (info.bipolar ? 0.5f : 1.0f) * roll.at(lane_, n, i); };
        const auto plot = [&](int first, int last) {
            if (first >= last)
                return;
            visage::Path path;
            path.moveTo(x(first), y(first));
            for (int j = first + 1; j <= last; ++j)
                path.lineTo(x(j), y(j));
            canvas.setColor(withAlpha(ink, selected ? 1.0f : 0.84f));
            canvas.stroke(path, 0, 0, w, h, std::max(1.2f, px(1.65f)), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
            path.lineTo(x(last), centre);
            path.lineTo(x(first), centre);
            path.close();
            canvas.setColor(withAlpha(ink, 0.12f));
            canvas.fill(path, 0, 0, w, h);
        };
        if (roll.count > 0) {
            const int start = cursor + 1 - std::min(n, roll.count);
            plot(std::max(0, start), cursor);
            if (start < 0)
                plot(n + start, n - 1);
            vline(canvas, x(cursor), label, span, 1, withAlpha(ink, 0.48f));
            canvas.setColor(ink);
            canvas.circle(x(cursor) - px(2.5f), y(cursor) - px(2.5f), px(5));
        }
        Hotspot::draw(canvas);
    }

  private:
    Context::Targets targets_;
    std::size_t lane_;
    const View& view_;
};

struct Controls : View {
    std::array<TraceTile*, kTraceCount> tiles{};
    std::vector<hba::kit::Hotspot*> row;
    std::array<Button*, 3> lengths{};
    std::array<Button*, kModCount> lanes{};
    Button *route = nullptr, *freeze = nullptr;
    std::uint64_t serial = 0;
    int lastLane = -1, lastBeats = 0;
    int hover = -1;
    bool frozen = false, reading = false;
    std::array<Button*, 2> pads{};
    bool refresh(Context& ctx) {
        const auto& r = roll(ctx);
        for (auto* tile : tiles)
            tile->refreshTargets();
        if (r.serial == serial && lastLane == ctx.traceLane && lastBeats == beats && frozen == hold &&
            hover == ctx.hoverParam && reading == ctx.tracePads)
            return false;
        hover = ctx.hoverParam;
        reading = ctx.tracePads;
        for (std::size_t i = 0; i < pads.size(); ++i) {
            const bool active = i == static_cast<std::size_t>(reading);
            pads[i]->setLook(active ? Button::Look::primary : Button::Look::framed);
            pads[i]->setActive(active);
        }
        serial = r.serial;
        lastLane = ctx.traceLane;
        lastBeats = beats;
        frozen = hold;
        const auto index = static_cast<std::size_t>(lastLane);
        const int n = beats * TraceRoll::resolution;
        bool signal = false;
        for (int j = 0; j < n; ++j)
            if (std::abs(r.past(index, j)) > 0.0001f) {
                signal = true;
                break;
            }
        for (auto* b : lanes)
            b->setEnabled(signal && r.count >= n);
        route->setLabel("+ Link " + std::string(kModSources[kTraceFirst + index].tag) + " to…");
        freeze->setEnabled(hold || r.count >= TraceRoll::resolution);
        freeze->setActive(hold);
        freeze->setLabel(hold ? "Resume view" : "Hold view");
        for (std::size_t i = 0; i < lengths.size(); ++i) {
            lengths[i]->setActive(beats == (1 << i));
            lengths[i]->setLook(beats == (1 << i) ? Button::Look::primary : Button::Look::framed);
        }
        for (auto* tile : tiles) {
            tile->sync();
            tile->redraw();
        }
        return true;
    }
};
} // namespace

std::unique_ptr<visage::Frame> makeTraces(Context& ctx) {
    using namespace hba::kit;
    const auto controls = std::make_shared<Controls>();
    auto& c = *controls;
    auto page = std::make_unique<Page>(ctx, "TAPE TRACES", [&ctx, controls] {
        const auto& r = controls->roll(ctx);
        if (!r.count)
            return std::string("Play audio");
        if (controls->hold)
            return std::string("View held");
        if (r.delayBeats < 0.005f)
            return std::string("Live edge");
        char back[48];
        std::snprintf(back, sizeof back, "%.2f beats back", static_cast<double>(r.delayBeats));
        return std::string(back);
    });
    auto& p = *page;
    p.setRole("Drag the top source over a tab, then a value.");
    c.pads[0] = &p.own<Button>(ctx, "Play pads", [&ctx] { ctx.tracePads = false; });
    c.pads[1] = &p.own<Button>(ctx, "Trace pads", [&ctx] { ctx.tracePads = true; });
    p.narrowRow({c.pads[0], c.pads[1]}, 44);
    auto& head = p.own<Chooser>(ctx, ParamId::traceHead, "HEAD");
    p.narrowRow({&head}, 44);
    auto& delay = p.value(ParamId::traceDelay, "DELAY / BEATS", kLeftX, 211, 130);
    auto& glide = p.value(ParamId::traceGlide, "GLIDE", kLeftX + 151, 211, 130);
    p.group("Traces");
    for (std::size_t i = 0; i < c.tiles.size(); ++i) {
        c.tiles[i] = &p.own<TraceTile>(ctx, i, c);
        c.tiles[i]->setRow(&c.row);
        c.row.push_back(c.tiles[i]);
        if (i % 2)
            p.narrowRow({c.tiles[i - 1], c.tiles[i]}, 82);
    }
    c.route = &p.own<Button>(ctx, "Link",
                             [&ctx, &c] { addLink(ctx, *c.route, static_cast<int>(kTraceFirst) + ctx.traceLane); });
    c.route->setLook(Button::Look::primary);
    c.freeze = &p.own<Button>(ctx, "Hold view", [&ctx, controls] {
        if (!controls->hold)
            controls->held = ctx.model.visuals().engine.traces;
        controls->hold = !controls->hold;
    });
    c.freeze->setLook(Button::Look::framed);
    p.narrowRow({c.route, c.freeze}, 44);
    p.group("Print to Motion");
    for (std::size_t i = 0; i < c.lengths.size(); ++i) {
        c.lengths[i] = &p.own<Button>(ctx, i ? std::to_string(1 << i) + " beats" : "1 beat",
                                      [controls, i] { controls->beats = 1 << i; });
        c.lengths[i]->setLook(Button::Look::framed);
    }
    p.narrowRow({c.lengths.begin(), c.lengths.end()}, 44);
    for (int m = 0; m < kModCount; ++m) {
        auto* b = &p.own<Button>(ctx, "Print to M" + std::to_string(m + 1), [&ctx, controls, m] {
            if (ctx.model.printTrace(controls->roll(ctx), static_cast<std::size_t>(ctx.traceLane), controls->beats,
                                     m)) {
                ctx.selectedSource = static_cast<int>(modulatorSource(m));
                ctx.openMotion(m);
            }
        });
        b->setLook(Button::Look::framed);
        c.lanes[static_cast<std::size_t>(m)] = b;
    }
    p.narrowRow({c.lanes[0], c.lanes[1]}, 44);
    p.narrowRow({c.lanes[2], c.lanes[3]}, 44);
    p.onLayout = [&p, &ctx, controls, &head, &delay, &glide, layout = std::move(p.onLayout)] {
        layout();
        const auto& a = *controls;
        const float row = ctx.touch ? 46.0f : p.px(38), left = p.px(kLeftX), w = p.px(kLeftW);
        const float top = ctx.touch ? p.rowAfter(row) : p.px(120);
        a.pads[0]->setBounds(left, top, w * 0.49f, row - 2);
        a.pads[1]->setBounds(left + w * 0.51f, top, w * 0.49f, row - 2);
        head.setBounds(left, top + row, w, row);
        if (ctx.touch) {
            delay.setBounds(left, top + 2 * row + 3, w * 0.46f, 46);
            glide.setBounds(left + w * 0.53f, top + 2 * row + 3, w * 0.46f, 46);
        }
        const float gap = p.px(7), y = p.px(11), cellW = (p.px(kCentreW + 22) + gap) / 2,
                    cellH = (p.height() - 2 * y + gap) / 3;
        for (std::size_t i = 0; i < a.tiles.size(); ++i)
            a.tiles[i]->setBounds(p.px(kCentreX) + static_cast<float>(i % 2) * cellW,
                                  y + static_cast<float>(i / 2) * cellH, cellW - gap, cellH - gap);
        const float right = p.px(kRightX), rw = p.px(kRightW);
        const float step = (p.height() - 2 * y) / 5;
        const float bh = ctx.touch ? 44.0f : std::min(row, step - 2);
        a.route->setBounds(right, y, rw, bh);
        a.freeze->setBounds(right, y + step, rw, bh);
        for (std::size_t i = 0; i < a.lengths.size(); ++i)
            a.lengths[i]->setBounds(right + rw * static_cast<float>(i) / 3, y + step * 2, rw / 3 - 3, bh);
        for (std::size_t i = 0; i < a.lanes.size(); ++i)
            a.lanes[i]->setBounds(right + rw * static_cast<float>(i % 2) / 2, y + step * static_cast<float>(3 + i / 2),
                                  rw / 2 - 3, bh);
    };
    p.onTick = [&ctx, controls] { return controls->refresh(ctx); };
    c.refresh(ctx);
    return page;
}
} // namespace tl::ui
