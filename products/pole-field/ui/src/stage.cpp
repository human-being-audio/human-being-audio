// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage: the morph space you play. On the left the cube, its eight corners named, the slice at the morph's depth
// and the puck you drag through it (X and Y on the slice, Z along the receding edge); in the middle the response the
// fourteen poles and zeros make, as the engine plays it (both channels, the input's spectrum behind, the sub split);
// on the right the z-plane those poles and zeros sit on, moving as you morph. Under them the seven stations, each
// with a live picture of its part, which open the deck's pages; the modulation sources along the top. A narrow window
// keeps the stations' tabs and the sources, and the Morph page's picture is these: the cube, then the response, then
// the z-plane as there is room.
#include "panels.h"
#include "pictures.h"

#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/narrow.h>
#include <hba/kit/page.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace pf::ui {

using hba::kit::Hotspot;

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kTopBarH = 56.0f, kRowY = 25.0f, kHeroY = 50.0f, kHeroH = 246.0f;
constexpr float kCubeX = kMarginX, kCubeW = 336.0f;
constexpr float kResponseX = kCubeX + kCubeW + 16.0f, kResponseW = 488.0f;
constexpr float kZX = kResponseX + kResponseW + 16.0f, kZW = kMarginX + kStageW - kZX;
constexpr float kMiniY = 312.0f, kMiniH = 36.0f, kStationLine = 360.0f;
constexpr float kSourcesW = 660.0f;
constexpr float kTabsMargin = 4.0f; // over and under a narrow window's tabs

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Morph", Focus::morph},
    {"Filter", Focus::filter},
    {"Drive", Focus::drive},
    {"Sub", Focus::sub},
    {"Follow", Focus::follow},
    {"Imprint", Focus::imprint},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::morph:
        return pct(m.get(ParamId::morphX)) + " " + pct(m.get(ParamId::morphY)) + " " + pct(m.get(ParamId::morphZ));
    case Focus::filter:
        return hba::kit::choiceName(ctx, ParamId::topology) + "  " + hba::kit::choiceName(ctx, ParamId::stages);
    case Focus::drive:
        return hba::kit::choiceName(ctx, ParamId::foldType) + "  " + pct(m.get(ParamId::drive));
    case Focus::sub:
        return m.get(ParamId::subLock) >= 0.5f ? m.format(ParamId::subSplit, m.get(ParamId::subSplit)) : "Off";
    case Focus::follow:
        return hba::kit::choiceName(ctx, ParamId::envSource) + "  " +
               m.format(ParamId::envSens, m.get(ParamId::envSens));
    case Focus::imprint: {
        const auto imp = m.imprint();
        int n = 0;
        for (int s = 0; s < kNumImprintSlots; ++s)
            n += imp.slotEnabled(s) ? 1 : 0;
        return std::to_string(n) + " of 4 corners";
    }
    case Focus::output:
        return pct(m.get(ParamId::mix)) + " mix  " + m.format(ParamId::outputGain, m.get(ParamId::outputGain));
    default:
        return {};
    }
}

// What a tab says under its name in a narrow window, where it has a seventh of the width.
std::string stationBrief(Context& ctx, Focus f) {
    auto& m = ctx.model;
    const auto hundredths = [&m](ParamId id) { return std::to_string(std::lround(m.get(id) * 100.0f)); };
    switch (f) {
    case Focus::morph:
        return hundredths(ParamId::morphX) + " " + hundredths(ParamId::morphY) + " " + hundredths(ParamId::morphZ);
    case Focus::filter:
        return hba::kit::choiceName(ctx, ParamId::stages);
    case Focus::drive:
        return pct(m.get(ParamId::drive));
    case Focus::follow:
        return hba::kit::choiceName(ctx, ParamId::envSource);
    case Focus::imprint: {
        const std::string value = stationValue(ctx, f);
        return value.substr(0, value.find(" corners"));
    }
    case Focus::output:
        return pct(m.get(ParamId::mix));
    default:
        return stationValue(ctx, f);
    }
}

void panelBackground(visage::Canvas& canvas, const Context& ctx, float x, float y, float w, float h) {
    const auto& t = ctx.theme;
    canvas.setColor(visage::Brush::vertical(visage::Color(t.inkA(0.035f)), visage::Color(t.inkA(0.012f))));
    canvas.roundedRectangle(x, y, w, h, ctx.px(6.0f));
    canvas.setColor(t.inkA(0.07f));
    canvas.roundedRectangleBorder(x, y, w, h, ctx.px(6.0f), 1.0f);
}

class Cube {
  public:
    explicit Cube(Context& ctx) : ctx_(ctx) {}

    void attach(Graph& g) {
        g.setInsets(20.0f, 30.0f, 20.0f, 18.0f);
        g.plotOnly = true;
        Graph::Handle xy;
        xy.name = "Morph";
        xy.x = static_cast<int>(ParamId::morphX);
        xy.y = static_cast<int>(ParamId::morphY);
        xy.place = [this](bool played) {
            const Params p = played ? ctx_.model.playedParams() : ctx_.model.restParams();
            return view_.at(p[ParamId::morphX], p[ParamId::morphY], p[ParamId::morphZ]);
        };
        xy.pick = [this](visage::Point unit) {
            const float z = ctx_.model.restParams()[ParamId::morphZ];
            float x = 0.0f, y = 0.0f;
            view_.slice(unit, z, x, y);
            auto& m = ctx_.model;
            m.set(ParamId::morphX, m.throughRoutes(ParamId::morphX, std::clamp(x, 0.0f, 1.0f)));
            m.set(ParamId::morphY, m.throughRoutes(ParamId::morphY, std::clamp(y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(xy));
        Graph::Handle depth;
        depth.name = "Morph Z";
        depth.x = static_cast<int>(ParamId::morphZ);
        depth.place = [this](bool played) {
            const Params p = played ? ctx_.model.playedParams() : ctx_.model.restParams();
            return view_.at(1.0f, 1.0f, p[ParamId::morphZ]);
        };
        depth.pick = [this](visage::Point unit) {
            auto& m = ctx_.model;
            m.set(ParamId::morphZ, m.throughRoutes(ParamId::morphZ, std::clamp(view_.depthOf(unit), 0.0f, 1.0f)));
        };
        depth.grabOnly = true; // a click on the cube means X and Y
        g.addHandle(std::move(depth));
        g.watch = [this] {
            Key k;
            k(static_cast<double>(choiceOf(ctx_, ParamId::cube)))(ctx_.model.wiredKey());
            return k.asFloat();
        };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paint(canvas, graph); };
        g.describe = [this](visage::Point unit) { return describe(unit); };
    }

  private:
    visage::Point px(const Graph& g, float x, float y, float z) const {
        const auto u = view_.at(x, y, z);
        return {g.toX(u.x), g.toY(u.y)};
    }

    void paint(visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx_.theme;
        const Params played = ctx_.model.playedParams();
        const float x = played[ParamId::morphX], y = played[ParamId::morphY], z = played[ParamId::morphZ];
        const auto weights = cornerWeights(x, y, z);
        hba::kit::drawCaption(canvas, g, "MORPH  \xc2\xb7  " + hba::kit::choiceName(ctx_, ParamId::cube));

        const float line = std::max(1.0f, g.px(1.0f));
        const auto edge = [&](int a, int b, float alpha) {
            const auto pa =
                px(g, static_cast<float>(a & 1), static_cast<float>((a >> 1) & 1), static_cast<float>((a >> 2) & 1));
            const auto pb =
                px(g, static_cast<float>(b & 1), static_cast<float>((b >> 1) & 1), static_cast<float>((b >> 2) & 1));
            canvas.setColor(t.inkA(alpha));
            canvas.segment(pa.x, pa.y, pb.x, pb.y, line, true);
        };
        // The back face first, faint; the depth edges; the front face.
        for (const auto [a, b] : {std::pair{4, 5}, std::pair{4, 6}, std::pair{5, 7}, std::pair{6, 7}})
            edge(a, b, 0.10f);
        for (int c = 0; c < 4; ++c)
            edge(c, c + 4, c == 3 ? 0.30f : 0.12f); // (X 1, Y 1) is the depth rail: brighter
        for (const auto [a, b] : {std::pair{0, 1}, std::pair{0, 2}, std::pair{1, 3}, std::pair{2, 3}})
            edge(a, b, 0.24f);

        // The slice at the morph's depth: where X and Y move the puck.
        const auto s0 = px(g, 0, 0, z), s1 = px(g, 1, 0, z), s2 = px(g, 0, 1, z), s3 = px(g, 1, 1, z);
        visage::Path slice;
        slice.moveTo(s0.x, s0.y);
        slice.lineTo(s1.x, s1.y);
        slice.lineTo(s3.x, s3.y);
        slice.lineTo(s2.x, s2.y);
        slice.close();
        canvas.setColor(t.accentA(0.07f));
        canvas.fill(slice, 0.0f, 0.0f, g.width(), g.height());
        canvas.setColor(t.accentA(0.32f));
        canvas.stroke(slice, 0.0f, 0.0f, g.width(), g.height(), line, visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
        for (int k = 1; k < 4; ++k) {
            const float f = static_cast<float>(k) / 4.0f;
            const auto a = px(g, f, 0, z), b = px(g, f, 1, z), c = px(g, 0, f, z), d = px(g, 1, f, z);
            canvas.setColor(t.accentA(0.08f));
            canvas.segment(a.x, a.y, b.x, b.y, line, true);
            canvas.segment(c.x, c.y, d.x, d.y, line, true);
        }
        // The puck's line through the depth, so where it sits in Z reads at a glance.
        const auto front = px(g, x, y, 0.0f), back = px(g, x, y, 1.0f);
        canvas.setColor(t.inkA(0.16f));
        canvas.segment(front.x, front.y, back.x, back.y, line, true);
        canvas.setColor(t.inkA(0.30f));
        canvas.circle(front.x - g.px(2.0f), front.y - g.px(2.0f), g.px(4.0f));

        // The corners: each lit by how much of it plays, named.
        for (int c = 0; c < kNumCorners; ++c) {
            const float w = weights[static_cast<std::size_t>(c)];
            const auto p =
                px(g, static_cast<float>(c & 1), static_cast<float>((c >> 1) & 1), static_cast<float>((c >> 2) & 1));
            const float r = g.px(2.5f + 5.5f * std::sqrt(w));
            canvas.setColor(t.accentA(0.10f + 0.55f * w));
            canvas.circle(p.x - r, p.y - r, 2.0f * r);
            const bool right = (c & 1) != 0, bottom = ((c >> 1) & 1) != 0;
            // The corner across the same edge has its name on that edge too, growing towards this one: this one takes
            // what that name leaves, and at least half, less a gap, so two names never run into each other.
            const int other = c ^ 1;
            const auto across = px(g, static_cast<float>(other & 1), static_cast<float>((other >> 1) & 1),
                                   static_cast<float>((other >> 2) & 1));
            const float room = std::abs(across.x - p.x) + g.px(12.0f - 4.0f);
            const float otherW = textWidth(ctx_, cornerName(ctx_, other), 9.6f, Weight::medium);
            const float lw = std::min(g.px(118.0f), std::max(room * 0.5f, room - otherW));
            const float lx = right ? p.x - lw + g.px(6.0f) : p.x - g.px(6.0f);
            float ly = bottom ? p.y + g.px(5.0f) : p.y - g.px(17.0f);
            if ((c & 4) != 0 && bottom) // the back's lower corners sit inside the cube: label above them
                ly = p.y - g.px(17.0f);
            text(canvas, ctx_, fitText(ctx_, cornerName(ctx_, c), lw, 9.6f, Weight::medium), lx, ly, lw, g.px(13.0f),
                 9.6f, 0.30f + 0.65f * std::sqrt(w), Weight::medium,
                 right ? visage::Font::kRight : visage::Font::kLeft);
        }
        // Z's rail, with its ends marked.
        const auto z0 = px(g, 1, 1, 0), z1 = px(g, 1, 1, 1);
        caps(canvas, ctx_, "Z", (z0.x + z1.x) * 0.5f + g.px(8.0f), (z0.y + z1.y) * 0.5f - g.px(2.0f), g.px(10.0f),
             0.45f, 8.5f);
    }

    std::string describe(visage::Point unit) const {
        const Params rest = ctx_.model.restParams();
        float x = 0.0f, y = 0.0f;
        view_.slice(unit, rest[ParamId::morphZ], x, y);
        if (x < -0.05f || x > 1.05f || y < -0.05f || y > 1.05f)
            return {};
        // The point under the pointer, on the slice through the cube at the Z that plays.
        x = std::clamp(x, 0.0f, 1.0f);
        y = std::clamp(y, 0.0f, 1.0f);
        const float z = rest[ParamId::morphZ];
        const auto w = cornerWeights(x, y, z);
        int best = 0;
        for (int c = 1; c < kNumCorners; ++c)
            if (w[static_cast<std::size_t>(c)] > w[static_cast<std::size_t>(best)])
                best = c;
        return "X " + pct(x) + "  Y " + pct(y) + "  Z " + pct(z) + "  \xc2\xb7  " +
               fitText(ctx_, cornerName(ctx_, best), ctx_.px(118.0f), 9.6f, Weight::medium) + " " +
               pct(w[static_cast<std::size_t>(best)]);
    }

    Context& ctx_;
    CubeView view_{};
};

class ResponsePicture {
  public:
    explicit ResponsePicture(Context& ctx) : ctx_(ctx) {}

    void attach(Graph& g) {
        g.setInsets(34.0f, 30.0f, 12.0f, 20.0f);
        g.plotOnly = true;
        Graph::Handle freq;
        freq.name = "Freq";
        freq.x = static_cast<int>(ParamId::freq);
        freq.place = [this, &g](bool played) {
            const auto& r = played ? live() : rest();
            const float db = curveAt(r.left, r.centreHz);
            return visage::Point{kFreqAxis.unit(r.centreHz), g.traceUnit((db - kFloorDb) / (kCeilingDb - kFloorDb))};
        };
        freq.pick = [this](visage::Point unit) { dropFreqAt(ctx_.model, unit.x); };
        g.addHandle(std::move(freq));
        Graph::Handle split;
        split.name = "Sub split";
        split.x = static_cast<int>(ParamId::subSplit);
        throughRoutesX(
            ctx_, split, ParamId::subSplit, [](float v) { return kFreqAxis.unit(v); },
            [](float u) { return std::clamp(kFreqAxis.value(u), 40.0f, 250.0f); }, 0.05f);
        split.grabOnly = true; // a click on the response means Freq
        split.shown = [this] { return flagOf(ctx_, ParamId::subLock); }; // with the sub unlocked it splits nothing
        g.addHandle(std::move(split));
        g.watch = [this] {
            return ctx_.model.wiredKey() + 3.0f * static_cast<float>(choiceOf(ctx_, ParamId::cube)) +
                   (flagOf(ctx_, ParamId::subLock) ? 0.5f : 0.0f) +
                   static_cast<float>(ctx_.model.imprintKey() % 1000003ull) +
                   static_cast<float>(ctx_.model.sampleRate()) * 0.001f +
                   static_cast<float>(ctx_.model.oversampling()) * 7.0f;
        };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paint(canvas, graph); };
        g.describe = [this](visage::Point unit) {
            const float hz = kFreqAxis.value(unit.x);
            const auto& r = ctx_.model.sounding() ? live() : rest();
            const auto i = static_cast<std::size_t>(std::clamp(
                static_cast<int>(std::lround(unit.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
            char buf[64];
            if (r.parts)
                std::snprintf(buf, sizeof buf, "  L %+.1f dB  R %+.1f dB", static_cast<double>(r.left[i]),
                              static_cast<double>(r.right[i]));
            else
                std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(r.left[i]));
            return hzText(static_cast<double>(hz)) + buf;
        };
    }

    // The responses at rest (worked out again when a value or a route moves them) and as played.
    const Responses& rest() { return ctx_.responses->rest(); }
    const Responses& live() { return ctx_.responses->now(); }

  private:
    void paint(visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx_.theme;
        hba::kit::drawGrid(canvas, g, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), Axis{kFloorDb, kCeilingDb},
                           dbLines(g));
        hba::kit::drawCaption(canvas, g, "RESPONSE  \xc2\xb7  SMALL SIGNAL");

        const auto& v = ctx_.model.visuals();
        const bool sounding = ctx_.model.sounding();
        if (sounding) { // what comes in, behind the curve
            Curve db{};
            for (int i = 0; i < kCurvePoints; ++i)
                db[static_cast<std::size_t>(i)] = spectrumAt(v.inputSpectrumDb, gridHz(i));
            spectrum_.set(db, -84.0f, 0.0f);
            spectrum_.draw(canvas, g, Look::shade, 0.0f);
        }
        if (flagOf(ctx_, ParamId::subLock)) { // the mono sub below the split, untouched by the poles
            const float sx = g.toX(kFreqAxis.unit(ctx_.model.played(static_cast<int>(ParamId::subSplit))));
            canvas.setColor(t.inkA(0.035f));
            canvas.rectangle(g.plotX(), g.plotY(), sx - g.plotX(), g.plotH());
            vline(canvas, sx, g.plotY(), g.plotH(), std::max(1.0f, g.px(1.0f)), t.inkA(0.18f));
            // Beside the scale where a short plot brings its -24 down to this line.
            const float beside = g.plotH() < g.px(180.0f) ? 28.0f : 4.0f;
            caps(canvas, ctx_, "MONO SUB", g.plotX() + g.px(beside), g.plotY() + g.plotH() - g.px(28.0f), g.px(10.0f),
                 0.36f, 8.0f);
        }
        const auto& r = live();
        if (sounding) {
            const auto& home = rest();
            ghost_.set(home.left, kFloorDb, kCeilingDb);
            ghost_.draw(canvas, g, Look::ghost);
        }
        if (r.parts) {
            right_.set(r.right, kFloorDb, kCeilingDb);
            right_.draw(canvas, g, Look::ink, -1.0f, 0.55f);
        }
        left_.set(r.left, kFloorDb, kCeilingDb);
        left_.draw(canvas, g, Look::light, dbUnit(kFloorDb, kFloorDb, kCeilingDb));
        if (r.parts) {
            caps(canvas, ctx_, "L", g.plotX() + g.plotW() - g.px(30.0f), g.px(10.0f), g.px(10.0f), 0.85f, 8.5f,
                 visage::Font::kLeft, 0.0f, t.accent);
            caps(canvas, ctx_, "R", g.plotX() + g.plotW() - g.px(16.0f), g.px(10.0f), g.px(10.0f), 0.6f, 8.5f);
        }
    }

    Context& ctx_;
    Trace left_, right_, ghost_, spectrum_;
};

class ZPlane {
  public:
    ZPlane(Context& ctx, ResponsePicture& responses) : ctx_(ctx), responses_(responses) {}

    void attach(Graph& g) {
        g.setInsets(12.0f, 30.0f, 12.0f, 12.0f);
        g.watch = [this] { return ctx_.model.wiredKey() + static_cast<float>(choiceOf(ctx_, ParamId::cube)); };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paint(canvas, graph); };
        g.describe = [this, &g](visage::Point unit) { return describe(g, unit); };
    }

  private:
    struct Frame {
        float cx = 0, cy = 0, r = 1;
        visage::Point at(float radius, float theta, float side) const {
            return {cx + r * radius * std::cos(theta), cy - side * r * radius * std::sin(theta)};
        }
    };
    // The upper half of the plane (each conjugate pair's other half is its mirror below the real axis), as large
    // as the plot allows.
    static Frame frameOf(const Graph& g) {
        Frame f;
        f.r = std::min(g.plotW() * 0.5f - g.px(18.0f), g.plotH() - g.px(26.0f));
        f.cx = g.plotX() + g.plotW() * 0.5f;
        f.cy = g.plotY() + g.plotH() - g.px(14.0f);
        return f;
    }

    void paint(visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx_.theme;
        const double fs = ctx_.model.sampleRate();
        char cap[48];
        std::snprintf(cap, sizeof cap, "Z-plane  \xc2\xb7  upper half  \xc2\xb7  %.1f kHz", fs / 1000.0);
        hba::kit::drawCaption(canvas, g, cap);
        const Frame f = frameOf(g);
        const float line = std::max(1.0f, g.px(1.0f));
        canvas.setColor(t.inkA(0.10f));
        canvas.segment(f.cx - f.r * 1.06f, f.cy, f.cx + f.r * 1.06f, f.cy, line, true);
        canvas.segment(f.cx, f.cy, f.cx, f.cy - f.r * 1.06f, line, true);
        const auto arc = [&](float radius, float alpha, float width) {
            visage::Path half;
            for (int i = 0; i <= 96; ++i) {
                const auto p = f.at(radius, std::numbers::pi_v<float> * static_cast<float>(i) / 96.0f, 1.0f);
                if (i == 0)
                    half.moveTo(p.x, p.y);
                else
                    half.lineTo(p.x, p.y);
            }
            canvas.setColor(t.inkA(alpha));
            canvas.stroke(half, 0.0f, 0.0f, g.width(), g.height(), width, visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        };
        arc(1.0f, 0.34f, line * 1.2f);
        arc(0.5f, 0.07f, line);
        // The unit circle's radius, named where the axis meets it, as far out as the frequencies are.
        const auto one = f.at(1.2f, 0.0f, 1.0f);
        text(canvas, ctx_, "1", one.x - g.px(14.0f), one.y - g.px(7.0f), g.px(28.0f), g.px(12.0f), 8.5f, 0.4f,
             Weight::regular, visage::Font::kCenter);
        // Frequencies round the upper half: each sits at 2 pi f / fs.
        for (const double hz : {100.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0}) {
            const float th = static_cast<float>(2.0 * std::numbers::pi * hz / fs);
            if (th >= std::numbers::pi_v<float>)
                continue;
            const auto a = f.at(1.0f, th, 1.0f), b = f.at(1.08f, th, 1.0f);
            canvas.setColor(t.inkA(0.30f));
            canvas.segment(a.x, a.y, b.x, b.y, line, true);
            const auto l = f.at(1.2f, th, 1.0f);
            if (hz == 100.0 || hz == 500.0) // crowded at the start: ticked, not named
                continue;
            text(canvas, ctx_,
                 hz >= 1000.0 ? std::to_string(static_cast<int>(hz / 1000.0)) + "k"
                              : std::to_string(static_cast<int>(hz)),
                 l.x - g.px(14.0f), l.y - g.px(7.0f), g.px(28.0f), g.px(12.0f), 8.5f, 0.42f, Weight::regular,
                 visage::Font::kCenter);
        }

        const bool sounding = ctx_.model.sounding();
        const auto& r = responses_.live();
        if (sounding) { // where they sit at rest, faint
            const auto& home = responses_.rest();
            drawSet(canvas, g, f, home.latticeL, home.stages, fs, t.inkA(0.16f), t.inkA(0.12f));
        }
        if (r.parts)
            drawSet(canvas, g, f, r.latticeR, r.stages, fs, hba::ui::colour::withAlpha(rightColour(), 0.55f),
                    t.inkA(0.30f));
        drawSet(canvas, g, f, r.latticeL, r.stages, fs, t.accent, t.inkA(0.88f));
    }

    void drawSet(visage::Canvas& canvas, const Graph& g, const Frame& f, const ResolvedLattice& lat, int stages,
                 double fs, unsigned poleColour, unsigned zeroColour) const {
        const float glyph = g.px(4.2f), stroke = std::max(1.0f, g.px(1.6f));
        for (int s = 0; s < stages; ++s) {
            const auto zp = response::zPoint(lat.stages[static_cast<std::size_t>(s)], fs);
            const auto z = f.at(zp.zeroR, zp.zeroTheta, 1.0f);
            drawZero(canvas, z.x, z.y, glyph, stroke, zeroColour);
            const auto p = f.at(zp.poleR, zp.poleTheta, 1.0f);
            drawPole(canvas, p.x, p.y, glyph, stroke, poleColour);
        }
    }

    std::string describe(const Graph& g, visage::Point unit) const {
        const Frame f = frameOf(g);
        const float px = g.toX(unit.x), py = g.toY(unit.y);
        const auto& r = responses_.live();
        const double fs = ctx_.model.sampleRate();
        float best = g.px(14.0f);
        std::string said;
        for (int s = 0; s < r.stages; ++s) {
            const auto& spec = r.latticeL.stages[static_cast<std::size_t>(s)];
            const auto zp = response::zPoint(spec, fs);
            for (const bool pole : {true, false}) {
                const auto p = pole ? f.at(zp.poleR, zp.poleTheta, 1.0f) : f.at(zp.zeroR, zp.zeroTheta, 1.0f);
                const float d = std::hypot(p.x - px, p.y - py);
                if (d >= best)
                    continue;
                best = d;
                char buf[48];
                std::snprintf(buf, sizeof buf, "  Q %.1f  r %.3f", static_cast<double>(pole ? spec.poleQ : spec.zeroQ),
                              static_cast<double>(pole ? zp.poleR : zp.zeroR));
                said = "Section " + std::to_string(s + 1) + (pole ? " pole  " : " zero  ") +
                       hzText(static_cast<double>(pole ? spec.poleHz : spec.zeroHz)) + buf;
            }
        }
        return said;
    }

    Context& ctx_;
    ResponsePicture& responses_;
};

class Stage final : public Panel, public hba::kit::NarrowStage {
  public:
    explicit Stage(Context& ctx) : Panel(ctx), cube_(ctx), response_(ctx), zplane_(ctx, response_) {
        setName("Stage");
        cubeGraph_ = &add<Graph>(ctx);
        responseGraph_ = &add<Graph>(ctx);
        zGraph_ = &add<Graph>(ctx);
        cube_.attach(*cubeGraph_);
        response_.attach(*responseGraph_);
        zplane_.attach(*zGraph_);
        cubeGraph_->setName("Morph cube");
        responseGraph_->setName("Response in to out");
        zGraph_->setName("Z-plane");
        for (auto* graph : {cubeGraph_, responseGraph_, zGraph_})
            graph->animate = [&ctx] { return ctx.model.sounding(); };
        cubeChooser_ = &add<hba::kit::Chooser>(ctx, ParamId::cube, "CUBE");
        {
            std::vector<int> list;
            for (int m = 0; m < kModCount; ++m)
                list.push_back(static_cast<int>(modulatorSource(m)));
            for (const auto s : {ModSource::env, ModSource::key, ModSource::bend, ModSource::wheel, ModSource::slide,
                                 ModSource::pressure})
                list.push_back(static_cast<int>(s));
            list.push_back(hba::kit::kNoSource);
            sources_ = &add<hba::kit::SourceStrip>(ctx, std::move(list));
        }
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.setFocus(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    void resized() override {
        if (context_.narrow)
            return; // placeNarrow
        at_ = places();
        cubeGraph_->setBounds(px(kCubeX), px(at_.hero), px(kCubeW), px(at_.heroH));
        responseGraph_->setBounds(px(kResponseX), px(at_.hero), px(kResponseW), px(at_.heroH));
        zGraph_->setBounds(px(kZX), px(at_.hero), px(kZW), px(at_.heroH));
        cubeChooser_->setBounds(px(kMarginX), px(at_.row - 12.0f), px(280.0f), px(22.0f));
        // With fingers each source is a finger's square across, and the summary beside them shows where it still fits.
        const float sourcesW = context_.touch ? std::ceil(sources_->touchWidth() / context_.scale) : kSourcesW;
        const float trail = context_.touch ? 10.0f : 0.0f;
        at_.summaryW = std::min(at_.summaryW, kMarginX + kStageW - sourcesW - kSummaryX - 12.0f);
        sources_->setTrail(px(trail));
        sources_->setBounds(px(kMarginX + kStageW - sourcesW), px(at_.row - 13.0f), px(sourcesW + trail), px(26.0f));
        placeStations(at_.minis ? kMiniY - 4.0f : at_.line);
        heroes_ = {true, true, true};
        showParts();
    }

    float stationsHeight() const override {
        return std::max(px(48.0f), hba::ui::TouchRouter::kSquare) + 2.0f * px(kTabsMargin);
    }
    // The Morph page's picture; every other page has its own.
    std::optional<hba::kit::NarrowPicture> narrowPicture(float width) const override {
        if (context_.focus != Focus::morph)
            return std::nullopt;
        return hba::kit::NarrowPicture{"Cube", {px(150.0f), (width >= px(kBroad) ? 0.72f : 0.95f) * width}};
    }
    float sourcesHeight(float width) override {
        return std::max(px(26.0f), hba::ui::TouchRouter::kSquare) * static_cast<float>(sources_->rowsIn(width));
    }
    void placeNarrow(visage::Bounds stations, std::optional<visage::Bounds> picture,
                     std::optional<visage::Bounds> sources) override {
        // The margins give way before a tab is narrower than a finger.
        const float across = stations.width() / context_.scale;
        const float margin = std::clamp(0.5f * (across - finger() * static_cast<float>(kStationCount)), 0.0f, 16.0f);
        at_ = {.tabsX = margin, .tabsW = across - 2.0f * margin, .minis = false};
        at_.line = stations.y() / context_.scale + kTabsMargin;
        at_.foot = stations.bottom() / context_.scale - kTabsMargin;
        placeStations(at_.line);
        heroes_ = {};
        if (picture)
            placePictures(*picture);
        sourcesPlaced_ = sources.has_value();
        if (sources)
            sources_->setBounds(sources->x(), sources->y(), sources->width(), sources->height());
        showParts();
        redraw();
    }

    void tick() override {
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            for (auto* s : stations_)
                s->sync();
        }
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.06f) || moving;
        }
        if (moving || k != drawnKey_ || context_.model.sounding())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        if (context_.narrow) {
            for (const Graph* graph : graphs())
                if (graph->isVisible())
                    panelBackground(canvas, context_, graph->x(), graph->y(), graph->width(), graph->height());
            drawTabs(canvas);
            return;
        }
        for (const auto& [x, w] : {std::pair{kCubeX, kCubeW}, std::pair{kResponseX, kResponseW}, std::pair{kZX, kZW}})
            panelBackground(canvas, context_, px(x), px(at_.hero), px(w), px(at_.heroH));
        drawSummary(canvas);
        if (at_.minis)
            drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = stationAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int st = stationAt(e.position.x, e.position.y);
        if (st >= 0)
            context_.setFocus(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    static constexpr float kSummaryX = kMarginX + 292.0f;
    // A narrow window at least this wide stands two pictures side by side.
    static constexpr float kBroad = 480.0f;

    // Where the stage's parts stand, in design pixels.
    struct Places {
        float row = kRowY; // the middle of the cube's chooser and the sources
        float hero = kHeroY, heroH = kHeroH, summaryW = 220.0f;
        float tabsX = kMarginX, tabsW = kStageW, line = kStationLine, foot = kStationLine + 44.0f;
        bool minis = true; // the stations' pictures, over their line
    };
    float finger() const { return hba::ui::TouchRouter::kSquare / context_.scale; }
    // A deck grown for fingers takes its height from here. The stations' tabs keep a finger's height at the foot, their
    // pictures go, and the three pictures have what is left.
    Places places() const {
        Places at;
        if (!context_.touch)
            return at;
        at.foot = height() / context_.scale;
        at.line = at.foot - std::max(51.0f, finger());
        at.minis = false;
        // The row over the pictures keeps a finger's square between the top bar's and what the pictures take.
        at.row = std::max(kRowY, 1.5f * finger() - kTopBarH);
        at.hero = std::max(kHeroY, at.row + 0.48f * finger());
        at.heroH = at.line - at.hero - 10.0f;
        return at;
    }
    std::array<Graph*, 3> graphs() const { return {cubeGraph_, responseGraph_, zGraph_}; }

    // A narrow window's picture: the cube, with the response under or beside it where both can be read, and the
    // z-plane too where there is room for all three.
    void placePictures(visage::Bounds at) {
        const float gap = px(8.0f), tall = at.height() / context_.scale;
        const auto put = [this](std::size_t i, float x, float y, float w, float h) {
            graphs()[i]->setBounds(x, y, w, h);
            heroes_[i] = true;
        };
        if (at.width() >= px(kBroad)) {
            const float left = std::round(0.46f * (at.width() - gap)), right = at.width() - gap - left;
            if (tall < 320.0f) {
                put(0, at.x(), at.y(), left, at.height());
                put(1, at.x() + left + gap, at.y(), right, at.height());
                return;
            }
            const float top = std::round(0.54f * (at.height() - gap));
            put(0, at.x(), at.y(), right, top);
            put(2, at.x() + right + gap, at.y(), left, top);
            put(1, at.x(), at.y() + top + gap, at.width(), at.height() - top - gap);
            return;
        }
        const float cube = tall < 300.0f ? at.height() : std::round(0.56f * (at.height() - gap));
        put(0, at.x(), at.y(), at.width(), cube);
        if (cube < at.height())
            put(1, at.x(), at.y() + cube + gap, at.width(), at.height() - cube - gap);
    }
    void showParts() {
        const auto show = [](visage::Frame* frame, bool shown) {
            if (frame->isVisible() != shown)
                frame->setVisible(shown);
        };
        for (std::size_t i = 0; i < heroes_.size(); ++i)
            show(graphs()[i], heroes_[i]);
        show(cubeChooser_, !context_.narrow); // the Morph page has one
        show(sources_, !context_.narrow || sourcesPlaced_);
    }

    void placeStations(float top) {
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - stationW() * 0.5f, px(top), stationW(),
                                                              px(at_.foot - top));
    }
    float stationX(int i) const {
        return px(at_.tabsX + at_.tabsW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }
    float stationW() const { return px(at_.tabsW / static_cast<float>(kStationCount)); }
    int stationAt(float x, float y) const {
        const auto it = std::ranges::find_if(stations_, [x, y](const Hotspot* spot) {
            return x >= spot->x() && x < spot->right() && y >= spot->y() && y < spot->bottom();
        });
        return it == stations_.end() ? -1 : static_cast<int>(it - stations_.begin());
    }

    float drawKey() const {
        auto& m = context_.model;
        Key k;
        k(static_cast<double>(context_.focus))(m.wiredKey())(m.sounding() ? 1.0 : 0.0);
        for (const auto id :
             {ParamId::cube, ParamId::topology, ParamId::stages, ParamId::stereoMode, ParamId::foldType,
              ParamId::drivePos, ParamId::subLock, ParamId::envSource, ParamId::quality, ParamId::limit})
            k(static_cast<double>(m.get(id)));
        // The meters and the follower as they fall after the sound stops, a decibel (and a percent) at a time.
        const auto& v = m.visuals();
        for (const float db : {v.peakDbLeft, v.peakDbRight, v.inPeakDbLeft, v.inPeakDbRight, v.gainReductionDb})
            k(std::round(static_cast<double>(std::max(db, -90.0f))));
        k(std::round(static_cast<double>(v.engine.envLevel) * 100.0));
        return k.asFloat();
    }

    void drawSummary(visage::Canvas& canvas) {
        const std::string line = hba::kit::choiceName(context_, ParamId::topology) + "  \xc2\xb7  " +
                                 hba::kit::choiceName(context_, ParamId::stages) + "  \xc2\xb7  " +
                                 hba::kit::choiceName(context_, ParamId::stereoMode);
        if (!context_.touch || textWidth(context_, line, 10.5f) <= px(at_.summaryW))
            text(canvas, context_, line, px(kSummaryX), px(at_.row - 9.0f), px(at_.summaryW), px(16.0f), 10.5f, 0.46f);
    }

    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const Params p = m.playedParams();
        const float w = stationW() - px(30.0f), h = px(kMiniH);
        const float line = std::max(1.0f, px(1.3f));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float bright = on ? 1.0f : lerp(0.5f, 0.85f, glow_[static_cast<std::size_t>(i)].value);
            const float x = stationX(i) - w * 0.5f, y = px(kMiniY);
            const unsigned light = hba::ui::colour::withAlpha(t.accent, 0.9f * bright);
            int used = 0;
            const auto curve = [&](const auto& values, float lo, float hi, unsigned colour) {
                auto& d = minis_[static_cast<std::size_t>(i * 2 + std::min(used++, 1))];
                const int n = static_cast<int>(values.size());
                if (d.numPoints() != n)
                    d.setNumPoints(n);
                for (int k = 0; k < n; ++k)
                    d[k] = std::clamp(1.0f - (values[static_cast<std::size_t>(k)] - lo) / (hi - lo), 0.02f, 0.98f);
                canvas.setColor(colour);
                canvas.graphLine(d, x, y, w, h, line);
            };
            switch (st.focus) {
            case Focus::morph: {
                const auto wts = cornerWeights(p[ParamId::morphX], p[ParamId::morphY], p[ParamId::morphZ]);
                const float bw = w / static_cast<float>(kNumCorners);
                for (int c = 0; c < kNumCorners; ++c) {
                    const float bh = h * std::clamp(wts[static_cast<std::size_t>(c)], 0.04f, 1.0f);
                    canvas.setColor(hba::ui::colour::withAlpha(
                        t.accent, (0.35f + 0.6f * wts[static_cast<std::size_t>(c)]) * bright));
                    canvas.roundedRectangle(x + bw * static_cast<float>(c) + px(2.0f), y + h - bh, bw - px(4.0f), bh,
                                            px(1.5f));
                }
                break;
            }
            case Focus::filter: {
                const auto& r = response_.live();
                curve(r.left, kFloorDb, kCeilingDb, light);
                break;
            }
            case Focus::drive: {
                std::array<float, 64> tr{};
                const auto fold = static_cast<FoldType>(p.choice(ParamId::foldType));
                for (std::size_t k = 0; k < tr.size(); ++k) {
                    const double xin = -1.5 + 3.0 * static_cast<double>(k) / static_cast<double>(tr.size() - 1);
                    tr[k] = static_cast<float>(response::driveTransfer(
                        fold,
                        response::shaperDrive(p[ParamId::drive], static_cast<Topology>(p.choice(ParamId::topology)),
                                              static_cast<DrivePos>(p.choice(ParamId::drivePos))),
                        p[ParamId::asym], xin));
                }
                curve(tr, -1.6f, 1.6f, light);
                break;
            }
            case Focus::sub: {
                std::array<float, 64> lo{}, hi{};
                const double split = static_cast<double>(p[ParamId::subSplit]);
                for (std::size_t k = 0; k < lo.size(); ++k) {
                    const double hz =
                        20.0 * std::pow(50.0, static_cast<double>(k) / static_cast<double>(lo.size() - 1));
                    lo[k] = static_cast<float>(
                        20.0 * std::log10(std::max(1e-6, std::abs(response::lr4Low(hz, split, m.sampleRate())))));
                    hi[k] = static_cast<float>(
                        20.0 * std::log10(std::max(1e-6, std::abs(response::lr4High(hz, split, m.sampleRate())))));
                }
                const bool lock = p.on(ParamId::subLock);
                curve(hi, -48.0f, 3.0f, t.inkA((lock ? 0.55f : 0.25f) * bright));
                curve(lo, -48.0f, 3.0f, hba::ui::colour::withAlpha(t.accent, (lock ? 0.9f : 0.3f) * bright));
                break;
            }
            case Focus::follow:
                curve(m.visuals().envHistory, -0.05f, 1.05f, light);
                break;
            case Focus::imprint: {
                const auto imp = m.imprint();
                const float r = px(5.0f);
                for (int s = 0; s < kNumImprintSlots; ++s) {
                    const float cx = x + w * (0.2f + 0.2f * static_cast<float>(s)), cy = y + h * 0.5f;
                    if (imp.slotEnabled(s)) {
                        canvas.setColor(light);
                        canvas.circle(cx - r, cy - r, 2.0f * r);
                    } else {
                        canvas.setColor(t.inkA(0.3f * bright));
                        canvas.ring(cx - r, cy - r, 2.0f * r, std::max(1.0f, px(1.0f)));
                    }
                }
                break;
            }
            case Focus::output: {
                const auto& v = m.visuals();
                const auto bar = [&](float db, float row, unsigned colour) {
                    const float u = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
                    canvas.setColor(t.inkA(0.10f));
                    canvas.rectangle(x, y + row, w, px(3.0f));
                    canvas.setColor(colour);
                    canvas.rectangle(x, y + row, w * u, px(3.0f));
                };
                bar(std::max(v.inPeakDbLeft, v.inPeakDbRight), h * 0.25f, t.inkA(0.6f * bright));
                bar(std::max(v.peakDbLeft, v.peakDbRight), h * 0.62f, light);
                break;
            }
            default:
                break;
            }
        }
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float y = px(at_.line);
        hline(canvas, px(kMarginX), y, px(kStageW), 1.0f, t.inkA(0.08f));
        const float colW = stationW();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float glow = glow_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(cx - colW * 0.36f, y - px(1.0f), colW * 0.72f, px(2.0f));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(7.0f), colW, px(16.0f), 11.2f,
                 on ? 0.98f : lerp(0.58f, 0.88f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(24.0f), colW, px(14.0f),
                 9.5f, on ? 0.72f : 0.40f, Weight::regular, visage::Font::kCenter);
        }
    }

    // A narrow window's tabs: each its name and what it is set to, the open one lit.
    void drawTabs(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float w = stationW() - px(2.0f), top = px(at_.line), h = px(at_.foot - at_.line);
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float x = stationX(i) - 0.5f * w, middle = top + 0.5f * h;
            if (on) {
                canvas.setColor(t.accentA(0.12f));
                canvas.roundedRectangle(x, top, w, h, px(5.0f));
                canvas.setColor(t.accent);
                canvas.rectangle(x + px(6.0f), top + h - px(2.0f), w - px(12.0f), px(2.0f));
            }
            const auto line = [&](const std::string& words, float y, float size, float alpha, Weight weight) {
                text(canvas, context_, fitText(context_, words, w - px(2.0f), size, weight), x, y, w, px(size + 5.0f),
                     size, alpha, weight, visage::Font::kCenter);
            };
            line(st.name, middle - px(16.0f), 11.2f, on ? 0.98f : 0.68f, on ? Weight::semibold : Weight::medium);
            line(stationBrief(context_, st.focus), middle + px(0.5f), 9.5f, on ? 0.76f : 0.46f, Weight::regular);
        }
    }

    Cube cube_;
    ResponsePicture response_;
    ZPlane zplane_;
    Graph* cubeGraph_ = nullptr;
    Graph* responseGraph_ = nullptr;
    Graph* zGraph_ = nullptr;
    hba::kit::Chooser* cubeChooser_ = nullptr;
    hba::kit::SourceStrip* sources_ = nullptr;
    std::vector<Hotspot*> stations_;
    Places at_{};
    std::array<bool, 3> heroes_{true, true, true}; // which of graphs() show
    bool sourcesPlaced_ = false;
    float syncedKey_ = -1.0f;
    std::array<Smooth, kStationCount> glow_{};
    std::array<visage::GraphData, kStationCount * 2> minis_{};
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace pf::ui
