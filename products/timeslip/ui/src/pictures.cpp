// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"

#include "tl/timeslip_math.h"
#include "tl/splice.h"
#include "tl/wet_tone.h"

#include <hba/dsp/gain.h>
#include <hba/kit/mod.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace tl::ui {

namespace {

using hba::kit::caps;
using hba::kit::drawCaption;
using hba::kit::drawGrid;
using hba::kit::frequencyLines;
using hba::kit::GridLine;
using hba::kit::Trace;
using hba::ui::colour::withAlpha;
using Look = Trace::Look;
using P = ParamId;

std::string pct(float v) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string hzText(float hz) {
    char buf[32];
    if (hz >= 1000.0f)
        std::snprintf(buf, sizeof buf, "%.2f kHz", static_cast<double>(hz) * 0.001);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", static_cast<double>(hz));
    return buf;
}

const std::vector<GridLine>& fullFreqLines() {
    static const std::vector<GridLine> lines = frequencyLines(20.0f, 20000.0f);
    return lines;
}

const std::vector<GridLine>& phaseLines() {
    static const std::vector<GridLine> lines{
        {0, "0%", true}, {0.25f, "25%", false}, {0.5f, "50%", true}, {0.75f, "75%", false}, {1, "100%", true}};
    return lines;
}

const std::vector<GridLine>& speedLines() {
    static const std::vector<GridLine> lines{
        {-1.0f, "-1x", false}, {0.0f, "0x", true}, {0.5f, "0.5x", false}, {1.0f, "1x", true}, {2.0f, "2x", false}};
    return lines;
}

const std::vector<GridLine>& gateLines() {
    static const std::vector<GridLine> lines{{0.0f, "0%", true}, {0.5f, "50%", false}, {1.0f, "100%", true}};
    return lines;
}

const std::vector<GridLine>& filterDbLines() {
    static const std::vector<GridLine> lines{
        {-18.0f, "-18", false}, {-12.0f, "-12", false}, {0.0f, "0 dB", true}, {12.0f, "+12", false}};
    return lines;
}

const std::vector<GridLine>& crossDbLines() {
    static const std::vector<GridLine> lines{
        {-30.0f, "-30", false}, {-18.0f, "-18", false}, {-6.0f, "-6", false}, {0.0f, "0 dB", true}};
    return lines;
}

float toDbClamped(double mag, float lo, float hi) {
    const double db = 20.0 * std::log10(std::max(1.0e-5, mag));
    return std::clamp(static_cast<float>(db), lo, hi);
}

} // namespace

float pictureKey(Context& ctx) {
    auto& m = ctx.model;
    const auto& eng = m.visuals().engine;
    Key k;
    k(static_cast<int>(m.slotsRevision() & 0xFFFFFFFFu));
    k(m.sounding() ? 1 : 0);
    k(m.sampleRate());
    for (int i = 0; i < kParamCount; ++i)
        k(m.effective(static_cast<ParamId>(i)));
    if (m.sounding())
        k(eng.activeSlot)(eng.cyclePhase)(eng.platterVelocity)(eng.gateGain)(eng.airGain)(eng.airHz);
    return k.asFloat();
}

namespace {
void drawScan(Context& ctx, visage::Canvas& canvas, Graph& g, const Splice& live) {
    auto& m = ctx.model;
    const int start = hba::kit::choiceOf(ctx, P::spliceSlot);
    const float offset = m.effective(P::padScan);
    const float spacing = g.plotH() / kSlotCount;
    const bool gate = live.gate > 0.0 && live.amount <= 0.0;
    const auto ink = gate ? gateColour() : bandColour(2);
    drawGrid(canvas, g, kCycleAxis, phaseLines(), kGateAxis, {});
    drawCaption(canvas, g, gate ? "PAD SCAN   /   GATE" : "PAD SCAN   /   TIME");
    constexpr int steps = 192;
    for (int i = 0; i < steps; ++i) {
        const float x = static_cast<float>(i) / steps;
        const float weight = static_cast<float>(live.weight(x));
        if (weight > 0.0f)
            vline(canvas, g.toX(x), g.plotY(), g.plotH(), g.plotW() / steps + 0.5f, withAlpha(ink, 0.075f * weight));
    }
    for (int i = 0; i <= kSlotCount; ++i) {
        const int pad = (start + i) % kSlotCount;
        const float row = static_cast<float>(i);
        const float at = g.toY(row / kSlotCount);
        const float share = std::max(0.0f, 1.0f - std::abs(offset - row));
        const auto slot = m.slotData(pad);
        const auto& shape = gate ? slot.gateCurve : slot.timeCurve;
        const float bright = 0.52f + 0.48f * share;
        if (spacing >= g.px(11) || i % 2 == 0)
            caps(canvas, ctx, std::to_string(pad + 1), 0, at - g.px(6), g.px(12), bright, 8.5f, visage::Font::kRight,
                 g.plotX() - g.px(8), share > 0.0f ? ink : ctx.theme.ink);
        visage::Path ribbon;
        for (int j = 0; j <= steps; ++j) {
            const double phase = static_cast<double>(j) / steps;
            const float x = g.toX(static_cast<float>(phase));
            const float y = at - 0.35f * spacing *
                                     hba::dsp::evaluate(shape, hba::dsp::frac(std::min(phase, 0.99999) + live.offset));
            if (j == 0)
                ribbon.moveTo(x, y);
            else
                ribbon.lineTo(x, y);
        }
        canvas.setColor(share > 0.0f ? withAlpha(ink, bright) : ctx.theme.inkA(0.35f));
        canvas.stroke(ribbon, 0, 0, g.width(), g.height(), std::max(1.0f, g.px(1.0f + share)),
                      visage::Path::Join::Round);
    }
    hline(canvas, g.plotX(), g.toY(offset / kSlotCount), g.plotW(), 1.0f, withAlpha(ink, 0.5f));
}
} // namespace

void spliceGraph(Context& ctx, Graph& graph) {
    graph.plotOnly = true;
    graph.setInsets(48.0f, 28.0f, 12.0f, 21.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        auto& m = ctx.model;
        const bool multi = m.get(P::multiband) >= 0.5f;
        const Splice live = spliceFrom([&](P id) { return m.effective(id); });
        const Splice base = spliceFrom([&](P id) { return m.get(id); });
        if (ctx.spliceAxis == 2) {
            drawScan(ctx, canvas, g, live);
        } else {
            const bool gate = ctx.spliceAxis == 1;
            drawGrid(canvas, g, kCycleAxis, phaseLines(), kGateAxis, gateLines());
            const bool closed = gate && m.effective(P::gateDepth) <= 0.0f;
            const auto title = gate ? "SPLICE GATE" : "SPLICE TIME";
            drawCaption(canvas, g,
                        std::string(title) + (closed  ? "   /   GATE DEPTH IS ZERO"
                                              : multi ? "   /   LOW  ·  MID  ·  HIGH"
                                                      : "   /   CYCLE POSITION"));
            constexpr int count = 385;
            const auto drawWindow = [&](const Splice& window, int band, bool outline) {
                std::array<float, count> values{};
                const double amount = outline ? 1.0 : gate ? window.gate : window.amount;
                for (int i = 0; i < count; ++i) {
                    const double u = static_cast<double>(i) / (count - 1);
                    values[static_cast<std::size_t>(i)] = static_cast<float>(window.weight(u, band) * amount);
                }
                Trace trace;
                trace.set(values, 0, 1);
                trace.setTint(gate && !multi ? gateColour() : bandColour(band));
                trace.draw(canvas, g, outline ? Look::ghost : Look::light, outline ? -1.0f : 0.0f,
                           outline ? 0.48f : 0.93f);
            };
            drawWindow(base, 1, true);
            if (multi) {
                drawWindow(live, 0, false);
                drawWindow(live, 2, false);
            }
            drawWindow(live, 1, false);
        }
        if (m.sounding())
            vline(canvas, g.toX(m.visuals().engine.cyclePhase), g.plotY(), g.plotH(), 1.0f, ctx.theme.inkA(0.6f));
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) {
        std::string label = "Center " + pct(u.x) + "  ·  ";
        if (ctx.spliceAxis == 2)
            return label + "Scan +" + ctx.model.format(P::padScan, u.y * kSlotCount);
        return label + (ctx.spliceAxis == 1 ? "Gate " : "Time ") + pct(u.y);
    };
    const auto add = [&](int axis, P param, const char* label) {
        auto handle = hba::kit::handle(ctx.model, label, P::spliceCenter, param);
        handle.shown = [&ctx, axis] { return ctx.spliceAxis == axis; };
        graph.addHandle(std::move(handle));
    };
    add(0, P::spliceAmount, "Center / Splice Time");
    add(1, P::spliceGate, "Center / Splice Gate");
    add(2, P::padScan, "Center / Pad Scan");
}

namespace {
constexpr Axis kPitch{-24.0f, 24.0f}, kBody{-12.0f, 12.0f};

float pitchAt(float unit) { return std::round(kPitch.value(unit)); }
float bodyAt(float unit) {
    const float shift = kBody.value(unit);
    return std::abs(shift) < 0.3f ? 0.0f : shift;
}

void drawBody(Context& ctx, visage::Canvas& canvas, Graph& g) {
    static const std::vector<GridLine> pitchLines{{-24, "-24", true}, {-12, "-12", true}, {-7, "-7", false},
                                                  {0, "0", true},     {7, "+7", false},   {12, "+12", true},
                                                  {24, "+24", true}};
    static const std::vector<GridLine> bodyLines{
        {-12, "-12", true}, {-6, "-6", false}, {0, "0", true}, {6, "+6", false}, {12, "+12", true}};
    auto& m = ctx.model;
    const auto mode = static_cast<ReadMode>(hba::kit::choiceOf(ctx, P::readMode));
    drawGrid(canvas, g, kPitch, pitchLines, kBody, bodyLines);
    drawCaption(canvas, g,
                mode == ReadMode::tape          ? "BODY SHIFT    /    PITCH NEEDS GRAINS"
                : mode == ReadMode::freezeGrain ? "HOLD PITCH    /    BODY SHIFT"
                                                : "PITCH    /    BODY SHIFT    (ST)");
    const auto x = [&](float p) { return g.toX(kPitch.unit(p)); };
    const auto y = [&](float b) { return g.toY(kBody.unit(b)); };
    const auto ink = bandColour(2);
    for (int key = -23; key < 24; ++key) {
        const float length = g.px(key % 12 == 0 ? 8.0f : 3.0f);
        vline(canvas, x(static_cast<float>(key)), g.plotY() + g.plotH() - length, length, g.px(1.0f),
              ctx.theme.inkA(0.35f));
    }
    const auto& t = m.visuals().engine;
    const auto& trail = t.trail;
    // In Formant the slanted line marks zero correction, including the pad's own transposition.
    if (mode == ReadMode::formant) {
        const int pad = m.sounding() ? std::clamp(t.activeSlot, 0, kSlotCount - 1) : hba::kit::choiceOf(ctx, P::slot);
        const float offset = m.slotData(pad).pitchOffsetSt;
        canvas.setColor(withAlpha(ink, 0.38f));
        for (int i = -12; i <= 12; ++i) {
            const float b = static_cast<float>(i);
            const float p = b - offset;
            if (p >= kPitch.min && p <= kPitch.max)
                canvas.circle(x(p) - g.px(1.2f), y(b) - g.px(1.2f), g.px(2.4f));
        }
    }
    if (m.sounding()) {
        for (std::size_t i = 1; i < trail.count; ++i) {
            const std::size_t index = trail.next + trail.capacity - trail.count + i;
            const auto a = trail.points[(index - 1) % trail.capacity];
            const auto b = trail.points[index % trail.capacity];
            if (a.pitch == b.pitch && a.body == b.body)
                continue;
            const float age = static_cast<float>(i) / static_cast<float>(trail.count);
            canvas.setColor(withAlpha(ink, 0.1f + 0.78f * age));
            canvas.segment(x(a.pitch), y(a.body), x(b.pitch), y(b.body), g.px(1.0f + age * 1.5f), true);
        }
    }
    const float px = x(m.effective(P::pitchShift));
    const float py = y(m.effective(P::bodyShift));
    hline(canvas, g.plotX(), py, g.plotW(), g.px(1.0f), withAlpha(ink, 0.65f));
    vline(canvas, px, g.plotY(), g.plotH(), g.px(1.0f), withAlpha(ctx.theme.accent, 0.45f));
    canvas.setColor(withAlpha(ctx.theme.accent, 0.13f));
    canvas.circle(px - g.px(11.0f), py - g.px(11.0f), g.px(22.0f));
}
} // namespace

void velocityGraph(Context& ctx, Graph& graph) {
    graph.plotOnly = true;
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        if (ctx.timeAxis == 1)
            return drawBody(ctx, canvas, g);
        drawGrid(canvas, g, kCycleAxis, phaseLines(), kSpeedAxis, speedLines());
        drawCaption(canvas, g,
                    ctx.model.effective(P::cycleSwing) > 0.5f ? "SPEED BEFORE SWING" : "PLATTER SPEED PROFILE");

        auto& m = ctx.model;
        const auto& eng = m.visuals().engine;
        const int slotIdx = m.sounding() ? std::clamp(eng.activeSlot, 0, kSlotCount - 1)
                                         : std::clamp(static_cast<int>(std::lround(m.get(P::slot))), 0, kSlotCount - 1);
        const SlotData slot = m.slotData(slotIdx);
        const ScanView scan(ctx);
        const auto& donor = scan.first;
        const auto splice = scan.apply(spliceFrom([&](P id) { return m.effective(id); }));
        const int lenIdx =
            slot.cycleOverride >= 0 ? slot.cycleOverride : static_cast<int>(std::lround(m.get(P::cycleLen)));
        const double cycQ = effectiveCycleQuarters(lenIdx, static_cast<int>(std::lround(m.get(P::cycleFeel))),
                                                   static_cast<double>(m.effective(P::cycleSpeed)));
        const bool multi = m.get(P::multiband) >= 0.5f;
        const double bandDepth = multi ? static_cast<double>(m.effective(P::midTime)) : 1.0;
        const double restBandDepth = multi ? static_cast<double>(m.get(P::midTime)) : 1.0;
        const BandScale scale =
            multi ? static_cast<BandScale>(std::clamp(static_cast<int>(std::lround(m.get(P::midScale))), 0, 4))
                  : BandScale::unity;
        const double depth = static_cast<double>(m.effective(P::timeDepth));
        const double scrub = static_cast<double>(m.effective(P::scrubOffset));
        const ScanView baseScan(ctx, false);
        const auto baseSplice = baseScan.apply(spliceFrom([&](P id) { return m.get(id); }));
        const double restDepth = static_cast<double>(m.get(P::timeDepth));
        const double restScrub = static_cast<double>(m.get(P::scrubOffset));

        constexpr int kPts = 129;
        std::array<float, kPts> restVel{}, liveVel{};
        for (int i = 0; i < kPts; ++i) {
            const double ph = std::min(0.99999, static_cast<double>(i) / static_cast<double>(kPts - 1));
            restVel[static_cast<std::size_t>(i)] = static_cast<float>(
                baseSplice.velocity(slot, baseScan.first, ph, cycQ, restDepth, restBandDepth, scale, restScrub));
            liveVel[static_cast<std::size_t>(i)] =
                static_cast<float>(splice.velocity(slot, donor, ph, cycQ, depth, bandDepth, scale, scrub));
        }

        // Highlight 0x freeze line subtly.
        hline(canvas, g.plotX(), g.toY(kSpeedAxis.unit(0.0f)), g.plotW(), std::max(1.0f, g.px(1.0f)),
              withAlpha(ctx.theme.ink, 0.22f));

        if (liveVel != restVel) {
            Trace ghost;
            ghost.set(restVel, kSpeedAxis.min, kSpeedAxis.max);
            ghost.draw(canvas, g, Look::ghost, -1.0f, 0.7f);
        }
        Trace tr;
        tr.set(liveVel, kSpeedAxis.min, kSpeedAxis.max);
        tr.draw(canvas, g, Look::light, kSpeedAxis.unit(1.0f), 1.0f);

        if (m.sounding()) {
            const auto& e = m.visuals().engine;
            const float pxX = g.toX(std::clamp(e.cyclePhase, 0.0f, 1.0f));
            const float pxY = g.toY(kSpeedAxis.unit(std::clamp(e.platterVelocity, kSpeedAxis.min, kSpeedAxis.max)));
            vline(canvas, pxX, g.plotY(), g.plotH(), std::max(1.0f, g.px(1.0f)), withAlpha(ctx.theme.accent, 0.45f));
            canvas.setColor(ctx.theme.accent);
            canvas.circle(pxX - g.px(4.0f), pxY - g.px(4.0f), g.px(8.0f));
        }
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) {
        char buf[64];
        if (ctx.timeAxis == 1) {
            std::snprintf(buf, sizeof buf, "Pitch %+.1f st  ·  Body %+.1f st", static_cast<double>(pitchAt(u.x)),
                          static_cast<double>(bodyAt(u.y)));
            return std::string(buf);
        }
        std::snprintf(buf, sizeof buf, "Phase %d%%  ·  %+.2fx speed  ·  Depth %s",
                      static_cast<int>(std::lround(u.x * 100.0f)), static_cast<double>(kSpeedAxis.value(u.y)),
                      pct(ctx.model.effective(P::timeDepth)).c_str());
        return std::string(buf);
    };
    auto h = hba::kit::handle(ctx.model, "Scrub / Time Depth", P::scrubOffset, P::timeDepth);
    h.follow = false;
    h.shown = [&ctx] { return ctx.timeAxis == 0; };
    graph.addHandle(std::move(h));
    auto body = hba::kit::handle(ctx.model, "Pitch / Body Shift", P::pitchShift, P::bodyShift);
    // A one-axis drag must leave a fine-tuned value on the other axis untouched.
    body.xValue = [&ctx](float u) {
        const float set = ctx.model.get(P::pitchShift);
        return std::abs(kPitch.unit(set) - u) < 1.e-6f ? set : pitchAt(u);
    };
    body.yValue = [&ctx](float u) {
        const float set = ctx.model.get(P::bodyShift);
        return std::abs(kBody.unit(set) - u) < 1.e-6f ? set : bodyAt(u);
    };
    body.shown = [&ctx] { return ctx.timeAxis == 1; };
    graph.addHandle(std::move(body));
}

void crossoverGraph(Context& ctx, Graph& graph) {
    graph.plotOnly = true;
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kFrequency, fullFreqLines(), kCrossDbAxis, crossDbLines());
        drawCaption(canvas, g, "LR4 3-BAND CROSSOVER");

        auto& m = ctx.model;
        Trace spec;
        spec.set(m.visuals().inputSpectrumDb, kSpectrumDbAxis.min, kSpectrumDbAxis.max);
        spec.draw(canvas, g, Look::shade, 0.0f, 0.85f);

        const bool multi = m.get(P::multiband) >= 0.5f;
        const double sr = m.sampleRate();
        const double loHz = static_cast<double>(m.effective(P::lowSplit));
        const double hiHz = static_cast<double>(m.effective(P::highSplit));

        constexpr int kPts = 129;
        std::array<float, kPts> loCurve{}, midCurve{}, hiCurve{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            const double hz = static_cast<double>(kFrequency.value(u));
            double lm = 1.0, mm = 1.0, hm = 1.0;
            threeBandMagnitudes(loHz, hiHz, hz, sr, lm, mm, hm);
            loCurve[static_cast<std::size_t>(i)] = toDbClamped(lm, kCrossDbAxis.min, kCrossDbAxis.max);
            midCurve[static_cast<std::size_t>(i)] = toDbClamped(mm, kCrossDbAxis.min, kCrossDbAxis.max);
            hiCurve[static_cast<std::size_t>(i)] = toDbClamped(hm, kCrossDbAxis.min, kCrossDbAxis.max);
        }

        const float alpha = multi ? 1.0f : 0.35f;
        Trace tLo, tMid, tHi;
        tLo.set(loCurve, kCrossDbAxis.min, kCrossDbAxis.max);
        tLo.setTint(bandColour(0));
        tLo.draw(canvas, g, Look::light, 0.0f, alpha);
        tMid.set(midCurve, kCrossDbAxis.min, kCrossDbAxis.max);
        tMid.setTint(bandColour(1));
        tMid.draw(canvas, g, Look::light, 0.0f, alpha);
        tHi.set(hiCurve, kCrossDbAxis.min, kCrossDbAxis.max);
        tHi.setTint(bandColour(2));
        tHi.draw(canvas, g, Look::light, 0.0f, alpha);

        if (m.get(P::subMono) >= 0.5f) {
            const float sx = g.toX(kFrequency.unit(static_cast<float>(loHz)));
            canvas.setColor(withAlpha(bandColour(0), 0.12f));
            canvas.rectangle(g.plotX(), g.plotY(), std::max(0.0f, sx - g.plotX()), g.plotH());
            caps(canvas, ctx, "SUB MONO", g.plotX() + g.px(6.0f), g.plotY() + g.plotH() - g.px(16.0f), g.px(10.0f),
                 0.75f, 8.0f, visage::Font::kLeft, g.px(80.0f), bandColour(0));
        }
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) {
        return hzText(kFrequency.value(u.x)) + "  ·  Low " + hzText(ctx.model.effective(P::lowSplit)) + " / High " +
               hzText(ctx.model.effective(P::highSplit));
    };
    auto hLo = hba::kit::handle(ctx.model, "Low Split / Low Time", P::lowSplit, P::lowTime);
    hLo.xUnit = [](float hz) { return kFrequency.unit(hz); };
    hLo.xValue = [](float x) { return clampValue(spec(P::lowSplit), kFrequency.value(x)); };
    graph.addHandle(std::move(hLo));

    auto hHi = hba::kit::handle(ctx.model, "High Split / High Time", P::highSplit, P::highTime);
    hHi.xUnit = [](float hz) { return kFrequency.unit(hz); };
    hHi.xValue = [](float x) { return clampValue(spec(P::highSplit), kFrequency.value(x)); };
    graph.addHandle(std::move(hHi));
}

namespace {
constexpr float hitCentre = 0.4f;
constexpr float hitFloor = 0.055f;

float hitPosition(float ms) {
    if (ms < 0.0f)
        return hitCentre * (1.0f - std::sqrt(-ms / spec(P::hitLead).max));
    return hitCentre + (1.0f - hitCentre) * std::cbrt(ms / spec(P::hitTail).max);
}

float hitTime(float x) {
    if (x < hitCentre) {
        const auto d = 1.0f - x / hitCentre;
        return -spec(P::hitLead).max * d * d;
    }
    const auto d = (x - hitCentre) / (1.0f - hitCentre);
    return spec(P::hitTail).max * d * d * d;
}

float hitHeight(float value) { return hitFloor + (0.96f - hitFloor) * value; }

void drawHit(Context& ctx, visage::Canvas& canvas, Graph& g) {
    auto& m = ctx.model;
    const auto live = m.sounding();
    const float lead = m.effective(P::hitLead), tail = m.effective(P::hitTail);
    const auto& eng = m.visuals().engine;
    const float pulse = live ? eng.source[static_cast<std::size_t>(ModSource::tapeHit)] : 0.0f;
    static const std::vector<GridLine> times{{0, "-300", true},
                                             {hitPosition(-75), "-75", false},
                                             {hitCentre, "HIT", true},
                                             {hitPosition(24), "24", false},
                                             {hitPosition(150), "150", false},
                                             {hitPosition(540), "540", false},
                                             {1, "1200", true}};
    static const std::vector<GridLine> levels{
        {hitFloor, "0%", true}, {hitHeight(0.5f), "50%", false}, {hitHeight(1.0f), "100%", true}};
    drawGrid(canvas, g, kCycleAxis, times, kGateAxis, levels);
    const auto title = [&](const char* label, float at, float width, auto colour) {
        caps(canvas, ctx, label, g.toX(at), g.px(1.0f), g.px(12.0f), 1.0f, 9.5f, visage::Font::kLeft, g.plotW() * width,
             colour);
    };
    title("LEAD   /   MS", 0.0f, hitCentre, bandColour(2));
    title("TAIL   /   MS", hitCentre + 0.035f, 0.4f, ctx.theme.accent);
    const auto envelope = [&](float attack, float decay, bool ghost) {
        std::array<float, 401> level{};
        for (std::size_t i = 0; i < level.size(); ++i) {
            const float ms = hitTime(static_cast<float>(i) / 400.0f);
            const float duration = ms < 0.0f ? attack : decay;
            const float v = duration > 0.0f ? std::max(0.0f, 1.0f - std::abs(ms) / duration) : 0.0f;
            level[i] = hitHeight(v * v);
        }
        Trace trace;
        trace.set(level, 0.0f, 1.0f);
        trace.setTint(ghost ? ctx.theme.inkA(0.6f) : ctx.theme.accent);
        trace.draw(canvas, g, ghost ? Look::ghost : Look::light, ghost ? -1.0f : hitFloor, ghost ? 0.5f : 1.0f);
    };
    if (live && (std::abs(lead - m.get(P::hitLead)) > 0.1f || std::abs(tail - m.get(P::hitTail)) > 0.1f))
        envelope(m.get(P::hitLead), m.get(P::hitTail), true);
    envelope(lead, tail, false);
    vline(canvas, g.toX(hitCentre), g.toY(hitHeight(1.0f)), g.plotH() * (hitHeight(1.0f) - hitFloor), g.px(1.5f),
          ctx.theme.inkA(0.55f));
    if (pulse > 0.0001f) {
        const auto ink = eng.hitRising ? bandColour(2) : ctx.theme.accent;
        const float x = g.toX(hitPosition((eng.hitRising ? -lead : tail) * (1.0f - std::sqrt(pulse))));
        const float y = g.toY(hitHeight(pulse));
        vline(canvas, x, y, g.toY(hitFloor) - y, g.px(1.5f), withAlpha(ink, 0.65f));
        canvas.setColor(withAlpha(ink, 0.24f));
        canvas.circle(x - g.px(9.0f), y - g.px(9.0f), g.px(18.0f));
        canvas.setColor(ctx.theme.inkA(1.0f));
        canvas.circle(x - g.px(4.0f), y - g.px(4.0f), g.px(8.0f));
    }
}
} // namespace

void gateGraph(Context& ctx, Graph& graph) {
    graph.plotOnly = true;
    graph.setInsets(48.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        if (ctx.gateAxis == 1)
            return drawHit(ctx, canvas, g);
        caps(canvas, ctx, "GATE", g.plotX(), g.px(1.0f), g.px(12.0f), 1.0f, 9.5f, visage::Font::kLeft, g.px(45.0f),
             gateColour());
        caps(canvas, ctx, "TAPE HIT", g.plotX() + g.px(50.0f), g.px(1.0f), g.px(12.0f), 1.0f, 9.5f, visage::Font::kLeft,
             g.px(84.0f), ctx.theme.accent);

        auto& m = ctx.model;
        const auto& eng = m.visuals().engine;
        const int slotIdx = m.sounding() ? std::clamp(eng.activeSlot, 0, kSlotCount - 1)
                                         : std::clamp(static_cast<int>(std::lround(m.get(P::slot))), 0, kSlotCount - 1);
        const SlotData slot = m.slotData(slotIdx);
        const ScanView scan(ctx);
        const auto& donor = scan.first;
        const auto splice = scan.apply(spliceFrom([&](P id) { return m.effective(id); }));
        const double depth = static_cast<double>(m.effective(P::gateDepth));
        const bool multi = m.get(P::multiband) >= 0.5f;
        const double mainDepth = multi ? depth * static_cast<double>(m.effective(P::midGate)) : depth;

        constexpr int kPts = 129;
        std::array<float, kPts> mainGate{}, loGate{}, hiGate{};
        for (int i = 0; i < kPts; ++i) {
            const double ph = std::min(0.99999, static_cast<double>(i) / static_cast<double>(kPts - 1));
            mainGate[static_cast<std::size_t>(i)] = static_cast<float>(splice.gain(slot, donor, ph, mainDepth));
            loGate[static_cast<std::size_t>(i)] = static_cast<float>(
                splice.gain(slot, donor, ph, depth * static_cast<double>(m.effective(P::lowGate)), 0));
            hiGate[static_cast<std::size_t>(i)] = static_cast<float>(
                splice.gain(slot, donor, ph, depth * static_cast<double>(m.effective(P::highGate)), 2));
        }

        if (multi) {
            Trace tLo, tHi;
            tLo.set(loGate, 0.0f, 1.0f);
            tLo.setTint(bandColour(0));
            tLo.draw(canvas, g, Look::ghost, -1.0f, 0.65f);
            tHi.set(hiGate, 0.0f, 1.0f);
            tHi.setTint(bandColour(2));
            tHi.draw(canvas, g, Look::ghost, -1.0f, 0.65f);
        }

        if (m.sounding()) {
            const auto w = g.plotW() / static_cast<float>(kWaveBins);
            for (std::size_t i = 0; i < eng.tapeHit.size(); ++i) {
                const float pulse = eng.tapeHit[i];
                if (pulse <= 0.0f)
                    continue;
                const auto x = g.plotX() + static_cast<float>(i) * w;
                const auto y = g.toY(pulse);
                canvas.setColor(withAlpha(ctx.theme.accent, 0.14f + 0.28f * pulse));
                canvas.rectangle(x, y, std::max(1.0f, w - 1.0f), g.toY(0.0f) - y);
                hline(canvas, x, y, w, g.px(1.6f), ctx.theme.accent);
            }
        }

        drawGrid(canvas, g, kCycleAxis, phaseLines(), kGateAxis, gateLines());
        Trace tr;
        tr.set(mainGate, 0.0f, 1.0f);
        tr.setTint(gateColour());
        tr.draw(canvas, g, Look::light, 0.0f, 1.0f);

        if (m.sounding()) {
            const auto& e = m.visuals().engine;
            const float pxX = g.toX(std::clamp(e.cyclePhase, 0.0f, 1.0f));
            const float pxY = g.toY(std::clamp(e.gateGain, 0.0f, 1.0f));
            vline(canvas, pxX, g.plotY(), g.plotH(), std::max(1.0f, g.px(1.0f)), withAlpha(gateColour(), 0.45f));
            canvas.setColor(gateColour());
            canvas.circle(pxX - g.px(4.0f), pxY - g.px(4.0f), g.px(8.0f));
        }
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) {
        if (ctx.gateAxis == 1) {
            const float ms = hitTime(u.x);
            return (ms < 0.0f ? "Lead " : "Tail ") +
                   ctx.model.format(ms < 0.0f ? P::hitLead : P::hitTail, std::abs(ms));
        }
        std::string readout = "Phase " + pct(u.x) + "  ·  Gate " + pct(ctx.model.effective(P::gateDepth));
        if (ctx.model.sounding()) {
            const auto& hits = ctx.model.visuals().engine.tapeHit;
            const auto bin = static_cast<std::size_t>(std::clamp(static_cast<int>(u.x * kWaveBins), 0, kWaveBins - 1));
            readout += "  ·  Hit " + pct(hits[bin]);
        }
        return readout;
    };
    auto h = hba::kit::handle(ctx.model, "Smooth / Gate Depth", P::gateSmooth, P::gateDepth);
    h.follow = false;
    h.shown = [&ctx] { return ctx.gateAxis == 0; };
    graph.addHandle(std::move(h));
    for (const auto id : {P::hitLead, P::hitTail}) {
        const bool lead = id == P::hitLead;
        auto point = hba::kit::handleX(ctx.model, lead ? "Hit Lead" : "Hit Tail", id);
        point.xUnit = [lead](float value) { return hitPosition(lead ? -value : value); };
        point.xValue = [lead](float x) { return std::max(0.0f, (lead ? -1.0f : 1.0f) * hitTime(x)); };
        // A press on either slope is for reading time. Only an endpoint edits it.
        point.grabOnly = true;
        point.fixedY = hitFloor;
        point.shown = [&ctx] { return ctx.gateAxis == 1; };
        graph.addHandle(std::move(point));
    }
}

namespace {
constexpr Axis kAirAxis{1000.0f, 16000.0f, true};

void drawAir(Context& ctx, visage::Canvas& canvas, Graph& g) {
    static const std::vector<GridLine> frequencies{
        {1000, "1k", true}, {2000, "2k", false}, {4000, "4k", true}, {8000, "8k", false}, {16000, "16k", true}};
    drawGrid(canvas, g, kAirAxis, frequencies, kGateAxis, gateLines());
    auto& m = ctx.model;
    const float edge = m.effective(P::airEdge);
    const float amount = m.effective(P::airReturn);
    const float live = m.sounding() ? m.visuals().engine.airGain : 0.0f;
    const float liveEdge = m.sounding() ? m.visuals().engine.airHz : edge;
    const auto band = m.get(P::multiband) >= 0.5f ? "HIGH BAND" : "FULL BAND";
    drawCaption(canvas, g, std::string(band) + "    /    SET " + pct(amount) + "    /    NOW " + pct(live));

    std::array<float, 129> profile{}, playing{};
    for (std::size_t i = 0; i < profile.size(); ++i) {
        const auto x = static_cast<float>(i) / static_cast<float>(profile.size() - 1);
        const double hz = kAirAxis.value(x);
        const auto gain =
            hz < 0.5 * m.sampleRate() ? static_cast<float>(airFilterGain(hz, edge, m.sampleRate())) : 0.0f;
        profile[i] = gain * amount;
        playing[i] =
            hz < 0.5 * m.sampleRate() ? static_cast<float>(airFilterGain(hz, liveEdge, m.sampleRate())) * live : 0.0f;
    }
    Trace set, returning;
    set.set(profile, 0, 1);
    set.setTint(bandColour(2));
    set.draw(canvas, g, Look::light, 0.0f, 0.85f);
    if (live > 0.001f) {
        returning.set(playing, 0, 1);
        returning.draw(canvas, g, Look::light, 0.0f, 0.95f);
    }
    vline(canvas, g.toX(kAirAxis.unit(edge)), g.plotY(), g.plotH(), g.px(1.0f), ctx.theme.inkA(0.38f));
}
} // namespace

void toneGraph(Context& ctx, Graph& graph) {
    graph.plotOnly = true;
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        if (ctx.toneAxis == 1)
            return drawAir(ctx, canvas, g);
        drawGrid(canvas, g, kFrequency, fullFreqLines(), kFilterDbAxis, filterDbLines());
        drawCaption(canvas, g, "STUDIO FILTER & VELOCITY TRACK");

        auto& m = ctx.model;
        Trace spec;
        spec.set(m.visuals().inputSpectrumDb, kSpectrumDbAxis.min, kSpectrumDbAxis.max);
        spec.draw(canvas, g, Look::shade, 0.0f, 0.85f);

        const bool on = m.get(P::filterOn) >= 0.5f;
        const auto model = filterModelAt(static_cast<int>(std::lround(m.get(P::filterModel))));
        const int qIdx = std::clamp(static_cast<int>(std::lround(m.get(P::quality))), 0, 2);
        const double sr = m.sampleRate();
        const double filterRate = sr * static_cast<double>(kQualityFactors[static_cast<std::size_t>(qIdx)]);
        const double baseCut = static_cast<double>(m.effective(P::filterCutoff));
        const double vel = m.sounding() ? static_cast<double>(m.visuals().engine.platterVelocity) : 1.0;
        const double liveCut =
            velocityFilterCutoff(baseCut, vel, static_cast<double>(m.effective(P::filterVelTrack)), filterRate);
        const double res = static_cast<double>(m.effective(P::filterRes));
        const double shape = static_cast<double>(m.effective(P::filterShape));
        const double tiltDb = static_cast<double>(m.effective(P::tilt));

        constexpr int kPts = 129;
        std::array<float, kPts> baseDb{}, liveDb{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            const double hz = static_cast<double>(kFrequency.value(u));
            baseDb[static_cast<std::size_t>(i)] =
                toDbClamped(filterAndTiltGain(model, on, baseCut, res, shape, tiltDb, hz, sr, filterRate),
                            kFilterDbAxis.min, kFilterDbAxis.max);
            liveDb[static_cast<std::size_t>(i)] =
                toDbClamped(filterAndTiltGain(model, on, liveCut, res, shape, tiltDb, hz, sr, filterRate),
                            kFilterDbAxis.min, kFilterDbAxis.max);
        }

        if (std::abs(liveCut - baseCut) > 1.0) {
            Trace ghost;
            ghost.set(baseDb, kFilterDbAxis.min, kFilterDbAxis.max);
            ghost.draw(canvas, g, Look::ghost, -1.0f, 0.65f);
        }
        Trace tr;
        tr.set(liveDb, kFilterDbAxis.min, kFilterDbAxis.max);
        tr.draw(canvas, g, Look::light, kFilterDbAxis.unit(0.0f), on ? 1.0f : 0.45f);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) {
        if (ctx.toneAxis == 1)
            return "Edge " + hzText(kAirAxis.value(u.x)) + "  ·  Return " + pct(u.y);
        return hzText(kFrequency.value(u.x)) + "  ·  " +
               std::to_string(static_cast<int>(std::lround(kFilterDbAxis.value(u.y)))) + " dB";
    };
    auto h = hba::kit::handle(ctx.model, "Cutoff / Resonance", P::filterCutoff, P::filterRes);
    h.xUnit = [](float hz) { return kFrequency.unit(hz); };
    h.xValue = [](float x) { return clampValue(spec(P::filterCutoff), kFrequency.value(x)); };
    h.shown = [&ctx] { return ctx.toneAxis == 0; };
    graph.addHandle(std::move(h));
    auto air = hba::kit::handle(ctx.model, "Air Edge / Return", P::airEdge, P::airReturn);
    air.shown = [&ctx] { return ctx.toneAxis == 1; };
    graph.addHandle(std::move(air));
}

void outputGraph(Context& ctx, Graph& graph) {
    graph.plotOnly = true;
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kTransferAxis, {{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "+1", false}},
                 kTransferAxis, {{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "+1", false}});
        drawCaption(canvas, g, "ADAA2 TRANSFER & CEILING");

        auto& m = ctx.model;
        const double drv = static_cast<double>(m.effective(P::drive));
        const double ceilLin = hba::dsp::dbToGain(static_cast<double>(m.effective(P::ceiling)));
        const bool limOn = m.get(P::limit) >= 0.5f;

        constexpr int kPts = 129;
        std::array<float, kPts> unity{}, transfer{};
        for (int i = 0; i < kPts; ++i) {
            const double x = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(kPts - 1);
            unity[static_cast<std::size_t>(i)] = static_cast<float>(x);
            double y = evalDriveStatic(x, drv);
            if (limOn)
                y = std::clamp(y, -ceilLin, ceilLin);
            transfer[static_cast<std::size_t>(i)] = static_cast<float>(std::clamp(y, -1.0, 1.0));
        }

        Trace ref;
        ref.set(unity, -1.0f, 1.0f);
        ref.draw(canvas, g, Look::ghost, -1.0f, 0.5f);

        Trace tr;
        tr.set(transfer, -1.0f, 1.0f);
        tr.draw(canvas, g, Look::light, 0.5f, 1.0f);

        // Ceiling guides.
        const float yHi = g.toY(kTransferAxis.unit(static_cast<float>(std::min(1.0, ceilLin))));
        const float yLo = g.toY(kTransferAxis.unit(static_cast<float>(-std::min(1.0, ceilLin))));
        const unsigned ceilCol = withAlpha(ctx.theme.accent, limOn ? 0.55f : 0.2f);
        hline(canvas, g.plotX(), yHi, g.plotW(), std::max(1.0f, g.px(1.0f)), ceilCol);
        hline(canvas, g.plotX(), yLo, g.plotW(), std::max(1.0f, g.px(1.0f)), ceilCol);

        // Live envelope follower overlay along bottom strip.
        Trace env;
        env.set(m.visuals().envHistory, 0.0f, 1.0f);
        env.draw(canvas, g, Look::shade, 0.0f, 0.55f);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point) {
        return "Drive " + pct(ctx.model.effective(P::drive)) + "  ·  Ceiling " +
               ctx.model.format(P::ceiling, ctx.model.effective(P::ceiling));
    };
    auto h = hba::kit::handle(ctx.model, "Drive / Ceiling", P::drive, P::ceiling);
    h.xUnit = [](float d) { return 0.5f + 0.48f * std::clamp(d, 0.0f, 1.0f); };
    h.xValue = [](float u) { return std::clamp((u - 0.5f) / 0.48f, 0.0f, 1.0f); };
    h.yUnit = [](float db) {
        return kTransferAxis.unit(static_cast<float>(std::min(1.0, hba::dsp::dbToGain(static_cast<double>(db)))));
    };
    h.yValue = [](float u) {
        const double lin = std::max(0.05, static_cast<double>(kTransferAxis.value(u)));
        return clampValue(spec(P::ceiling), static_cast<float>(hba::dsp::gainToDb(lin)));
    };
    h.follow = false;
    graph.addHandle(std::move(h));
}

} // namespace tl::ui
