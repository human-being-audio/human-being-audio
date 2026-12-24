// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"

#include <hba/kit/mod.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

namespace sk::ui {

// A deterministic band-limited test pulse. Scaling each relative phase by c
// demonstrates the same time displacement about Center as the FFT.
float phaseExample(float u, float scale, float center) {
    constexpr double turn = 2.0 * std::numbers::pi;
    double sum = 0.0;
    for (int n = 2; n <= 12; ++n) {
        const double relative = 0.18 * n + 0.033 * n * n;
        sum += std::cos(turn * n * (u - center) + scale * relative);
    }
    return static_cast<float>(0.5 + 0.45 * sum / 11.0);
}

float toneGainDb(float hz, float pivot, float tilt, double sampleRate) {
    using namespace hba::dsp::response;
    const auto wet = 1.0 + lr4Hp(hz, pivot, sampleRate) * (tiltResponse(hz, tilt, sampleRate) - 1.0);
    return static_cast<float>(20.0 * std::log10(std::max(1.e-9, std::abs(wet))));
}

namespace {

using hba::kit::caps;
using hba::kit::drawCaption;
using hba::kit::drawGrid;
using hba::kit::frequencyLines;
using hba::kit::GridLine;
using hba::kit::Trace;
using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;
using Look = Trace::Look;
using P = ParamId;

constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;

std::string pct(float v) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string signedPct(float v) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%+d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string hzWithNote(float hz) {
    char buf[40];
    if (hz >= 1000.0f)
        std::snprintf(buf, sizeof buf, "%.2f kHz", static_cast<double>(hz) * 0.001);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", static_cast<double>(hz));
    return std::string(buf) + " (" + hba::kit::noteName(hz) + ")";
}

const visage::Gradient& spectrogramRamp() {
    static const visage::Gradient ramp = visage::Gradient::fromSampleFunction(256, [](float v) {
        const float hue = lerp(kHue + 16.0f, kHue - 12.0f, v);
        const float lit = 0.44f + 0.48f * std::pow(v, 0.85f);
        const float chr = 0.07f + 0.085f * std::sin(v * std::numbers::pi_v<float> * 0.85f);
        return visage::Color(withAlpha(hba::kit::oklchArgb(hue, lit, chr), 0.72f * std::pow(v, 1.35f)));
    });
    return ramp;
}

const std::vector<GridLine>& barLines() {
    static const std::vector<GridLine> lines{
        {0.0f, "0", true}, {0.25f, "1/4", false}, {0.5f, "1/2", true}, {0.75f, "3/4", false}, {1.0f, "100%", true}};
    return lines;
}

const std::vector<GridLine>& warpLines() {
    static const std::vector<GridLine> lines{{-1.0f, "-100%", false}, {0.0f, "0", true}, {1.0f, "+100%", false}};
    return lines;
}

const std::vector<GridLine>& dbLines() {
    static const std::vector<GridLine> lines{
        {-72.0f, "-72", false}, {-48.0f, "-48", false}, {-24.0f, "-24", false}, {0.0f, "0 dB", true}};
    return lines;
}

const std::vector<GridLine>& fullFreqLines() {
    static const std::vector<GridLine> lines = frequencyLines(20.0f, 20000.0f);
    return lines;
}

std::array<float, kWarpPoints> readWarp(const Context& ctx) {
    std::array<float, kWarpPoints> warp{};
    for (std::size_t i = 0; i < kWarpPoints; ++i)
        warp[i] = ctx.model.effective(kWarps[i]);
    return warp;
}

void drawSubLockBand(visage::Canvas& canvas, const Context& ctx, const Graph& g, float pivotHz, bool showLabel) {
    const auto& t = ctx.theme;
    const float pivotNorm = kFrequency.unit(std::clamp(pivotHz, 20.0f, 20000.0f));
    const float pivotY = g.toY(pivotNorm);
    const float x0 = g.plotX(), w = g.plotW();
    const float bandH = std::max(0.0f, g.toY(0.0f) - pivotY);
    if (bandH > 1.0f) {
        canvas.setColor(withAlpha(t.accent, 0.075f));
        canvas.rectangle(x0, pivotY, w, bandH);
        canvas.setColor(visage::Brush::vertical(visage::Color(withAlpha(t.accent, 0.16f)),
                                                visage::Color(withAlpha(t.accent, 0.0f))));
        canvas.rectangle(x0, pivotY, w, std::min(bandH, g.px(18.0f)));
    }
    hline(canvas, x0, pivotY, w, std::max(1.0f, g.px(1.25f)), withAlpha(t.accent, 0.48f));
    if (showLabel) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "SUB PIVOT %.0f Hz · %s", static_cast<double>(pivotHz),
                      hba::kit::noteName(pivotHz).c_str());
        caps(canvas, ctx, buf, x0 + g.px(12.0f), std::min(g.toY(0.0f) - g.px(15.0f), pivotY + g.px(6.0f)), g.px(12.0f),
             0.72f, 8.2f, visage::Font::kLeft, 0.0f, t.ink);
    }
}

void drawSubGuardVertical(visage::Canvas& canvas, const Context& ctx, const Graph& g, float pivotHz) {
    const float xCut = g.toX(kFrequency.unit(std::clamp(pivotHz, 20.0f, 20000.0f)));
    const float x0 = g.plotX(), y0 = g.plotY(), h = g.plotH();
    if (xCut > x0 + 1.0f) {
        canvas.setColor(ctx.theme.bgA(0.55f));
        canvas.rectangle(x0, y0, xCut - x0, h);
    }
    vline(canvas, xCut, y0, h, std::max(1.0f, g.px(1.0f)), withAlpha(ctx.theme.accent, 0.42f));
}

void fillSpectrogramHeat(visage::HeatMapData& heat, const FieldReport& rep) {
    constexpr int kCols = kSpecCols * 2;
    constexpr int kRows = kSpecRows * 2;
    heat.setDimensions(kCols, kRows);
    heat.clear();
    for (int r = 0; r < kSpecRows; ++r) {
        for (int c = 0; c < kSpecCols; ++c) {
            const float mag = rep.spectrogram[static_cast<std::size_t>(r * kSpecCols + c)];
            if (mag < 0.03f)
                continue;
            // HeatMap row 0 is top (20 kHz), row kRows - 1 is bottom (20 Hz).
            const int dstR = (kSpecRows - 1 - r) * 2;
            const int dstC = c * 2;
            for (int dr = -1; dr <= 2; ++dr) {
                for (int dc = -1; dc <= 2; ++dc) {
                    const int rr = dstR + dr;
                    const int cc = dstC + dc;
                    if (rr < 0 || rr >= kRows || cc < 0 || cc >= kCols)
                        continue;
                    const float falloff = (dr == 0 || dr == 1) && (dc == 0 || dc == 1) ? 1.0f : 0.36f;
                    const float v = std::clamp(mag * falloff, 0.0f, 1.0f);
                    if (v > heat.at(cc, rr))
                        heat.set(cc, rr, v);
                }
            }
        }
    }
}

void paintWarpField(visage::Canvas& canvas, Context& ctx, Graph& g, bool compact, visage::HeatMapData& heat,
                    float& cachedHeatKey) {
    const auto& t = ctx.theme;
    const auto& eng = ctx.model.visuals().engine;
    const auto& rep = eng.field;

    if (!compact) {
        drawGrid(canvas, g, kBarTime, barLines(), kFrequency, fullFreqLines());
        char caption[96];
        const double sr = std::max(8000.0, static_cast<double>(eng.sampleRate));
        const double dur = eng.captureSamples > 0 ? static_cast<double>(eng.captureSamples) / sr : 0.0;
        std::snprintf(caption, sizeof caption, "GROUP-DELAY WARP FIELD  ·  %d CLUSTERS  ·  %.2f s", eng.clusterCount,
                      dur);
        drawCaption(canvas, g, caption);
    } else {
        drawGrid(canvas, g, kBarTime, {{0.0f, "", true}, {0.5f, "", false}, {1.0f, "", true}}, kFrequency,
                 {{100.0f, "100", false}, {1000.0f, "1k", false}, {10000.0f, "10k", false}});
        drawCaption(canvas, g, "WARP FIELD");
    }

    const float x0 = g.plotX(), y0 = g.plotY(), w = g.plotW(), h = g.plotH();

    // Single GPU HeatMap draw call replacing 1,536 CPU roundedRectangles.
    Key hk;
    hk(eng.captureSamples)(eng.clusterCount)(rep.reportedCount);
    for (const auto magnitude : rep.spectrogram)
        hk(magnitude);
    const float hKey = hk.asFloat();
    if (hKey != cachedHeatKey) {
        cachedHeatKey = hKey;
        fillSpectrogramHeat(heat, rep);
    }
    canvas.setColor(visage::Brush::horizontal(spectrogramRamp()));
    canvas.heatMap(heat, x0, y0, w, h);

    // Sub Pivot zero-shift lock band.
    const float pivotHz = ctx.model.effective(P::subPivot);
    drawSubLockBand(canvas, ctx, g, pivotHz, !compact);

    // Zero-phase / reverse Center vertical axis line.
    const float centerNorm = ctx.model.effective(P::center);
    const float centerX = g.toX(centerNorm);
    const float phaseScale = phaseFactor(ctx.model);
    const bool phaseActive = std::fabs(phaseScale - 1.0f) > 0.03f;
    vline(canvas, centerX, y0, h, std::max(1.0f, g.px(phaseActive ? 1.5f : 1.0f)),
          phaseActive ? withAlpha(t.accent, 0.42f) : t.inkA(0.14f));
    if (!compact && phaseActive) {
        char cbuf[32];
        std::snprintf(cbuf, sizeof cbuf, "CENTER %.0f%%", static_cast<double>(centerNorm * 100.0f));
        caps(canvas, ctx, cbuf, centerX - g.px(88.0f), y0 + g.px(4.0f), g.px(12.0f), 0.68f, 8.0f, visage::Font::kRight,
             g.px(80.0f), t.accent);
    }

    // Apel DAFx26 cluster displacement arcs (glow halo + core arc, hollow origin ring, glowing target dot).
    for (int i = 0; i < rep.reportedCount; ++i) {
        const auto& cl = rep.clusters[static_cast<std::size_t>(i)];
        const float ox = g.toX(cl.origNorm);
        const float tx = g.toX(cl.targetNorm);
        const float cy = g.toY(cl.freqNorm);
        const unsigned col = clusterColour(cl.freqNorm, cl.subLocked);

        if (std::fabs(tx - ox) > g.px(2.0f)) {
            const float arcLift = std::min(g.px(compact ? 14.0f : 22.0f), 0.2f * std::fabs(tx - ox));
            visage::Path arc;
            arc.moveTo(ox, cy);
            arc.quadraticTo(0.5f * (ox + tx), cy - arcLift, tx, cy);
            canvas.setColor(withAlpha(col, 0.16f));
            canvas.stroke(arc, 0.0f, 0.0f, g.width(), g.height(), g.px(5.0f), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
            canvas.setColor(withAlpha(col, 0.72f));
            canvas.stroke(arc, 0.0f, 0.0f, g.width(), g.height(), g.px(1.5f), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        }

        const float rOrig = g.px((compact ? 2.0f : 2.5f) + 2.0f * cl.ampNorm);
        canvas.setColor(withAlpha(t.ink, 0.42f));
        canvas.ring(ox - rOrig, cy - rOrig, rOrig * 2.0f, std::max(1.0f, g.px(1.1f)));

        const float rTgt = g.px((compact ? 2.4f : 3.0f) + 2.8f * cl.ampNorm);
        canvas.setColor(withAlpha(col, 0.22f));
        canvas.circle(tx - rTgt * 1.9f, cy - rTgt * 1.9f, rTgt * 3.8f);
        canvas.setColor(col);
        canvas.circle(tx - rTgt, cy - rTgt, rTgt * 2.0f);
    }

    // Continuous log-frequency warp / shear / bounce ribbon (strictly above Sub Pivot).
    const auto settings = fieldSettings(ctx);
    visage::Path ribbon;
    constexpr int kSamples = 80;
    float maxDev = 0.0f;
    bool started = false;
    for (int i = 0; i <= kSamples; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kSamples);
        const float hz = kFrequency.value(u);
        if (hz < pivotHz)
            continue;
        const float off = delayFraction(settings, hz);
        maxDev = std::max(maxDev, std::fabs(off));
        const float rx = g.toX(std::clamp(0.5f + off, 0.02f, 0.98f));
        const float ry = g.toY(u);
        if (!started) {
            ribbon.moveTo(rx, ry);
            started = true;
        } else {
            ribbon.lineTo(rx, ry);
        }
    }
    if (started) {
        const bool warped = maxDev > 0.01f;
        if (warped) {
            canvas.setColor(withAlpha(t.accent, 0.16f));
            canvas.stroke(ribbon, 0.0f, 0.0f, g.width(), g.height(), g.px(7.0f), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        }
        canvas.setColor(withAlpha(t.accent, warped ? 0.92f : 0.22f));
        canvas.stroke(ribbon, 0.0f, 0.0f, g.width(), g.height(), g.px(warped ? 2.0f : 1.15f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
    }

    // Playhead (glowing cyan vertical bar + caret) and capture write-head (subtle ink hairline).
    if (eng.active || eng.transformReady) {
        vline(canvas, g.toX(eng.captureNorm), y0, h, std::max(1.0f, g.px(1.0f)), t.inkA(0.22f));
        const float pxPos = g.toX(eng.playheadNorm);
        vline(canvas, pxPos, y0, h, g.px(6.0f), withAlpha(t.accent, 0.10f));
        vline(canvas, pxPos, y0, h, std::max(1.25f, g.px(1.6f)), withAlpha(t.accent, 0.95f));
        visage::Path caret;
        const float cs = g.px(compact ? 3.5f : 4.5f);
        caret.moveTo(pxPos - cs, y0);
        caret.lineTo(pxPos + cs, y0);
        caret.lineTo(pxPos, y0 + cs * 1.25f);
        canvas.setColor(t.accent);
        canvas.fill(caret, 0.0f, 0.0f, g.width(), g.height());
    }
}

std::string describeWarpField(const Context& ctx, visage::Point u) {
    const auto& rep = ctx.model.visuals().engine.field;
    for (int i = 0; i < rep.reportedCount; ++i) {
        const auto& cl = rep.clusters[static_cast<std::size_t>(i)];
        const float dx = u.x - cl.targetNorm;
        const float dy = u.y - cl.freqNorm;
        if (dx * dx + dy * dy < 0.0014f) {
            const float hz = kFrequency.value(cl.freqNorm);
            return hzWithNote(hz) + (cl.subLocked ? "  ·  sub-locked"
                                                  : "  ·  " + pct(cl.origNorm) + " → " + pct(cl.targetNorm) + " (" +
                                                        signedPct(cl.targetNorm - cl.origNorm) + ")");
        }
    }
    const float hz = kFrequency.value(u.y);
    return hzWithNote(hz) + "  ·  " + pct(u.x) + " of capture  ·  drag for Shear / Phase";
}

} // namespace

TransformSettings fieldSettings(Context& ctx) {
    TransformSettings settings{};
    settings.warp = readWarp(ctx);
    settings.subPivotHz = ctx.model.effective(P::subPivot);
    settings.shear = ctx.model.effective(P::shear);
    settings.bounce = ctx.model.effective(P::bounce);
    settings.bounceRate = ctx.model.effective(P::bounceRate);
    settings.bouncePhaseDeg = ctx.model.effective(P::bouncePhase);
    return settings;
}

float phaseFactor(Model& model) { return 1.f + (model.effective(P::phaseScale) - 1.f) * model.effective(P::phaseMix); }

float pictureKey(const Context& ctx) {
    auto& m = ctx.model;
    const auto& e = m.visuals().engine;
    Key k;
    k(m.wiredKey())(m.sounding() ? 1.0 : 0.0)(e.captureSamples)(e.transformReady ? 1 : 0)(e.clusterCount);
    for (int i = 0; i < e.field.reportedCount; ++i)
        k(e.field.clusters[static_cast<std::size_t>(i)].targetNorm);
    if (m.sounding())
        k(e.playheadNorm)(e.captureNorm)(e.envLevel);
    for (const P id : {P::reorderMode, P::reorder,    P::phaseScale,   P::phaseMix,    P::center,    P::shear,
                       P::unfold,      P::bounce,     P::bounceRate,   P::bouncePhase, P::snap,      P::snapDiv,
                       P::subPivot,    P::subMono,    P::stereoSpread, P::tilt,        P::crestSafe, P::mix,
                       P::ceiling,     P::outputGain, P::freeze,       P::limit})
        k(m.get(id));
    for (const P id : kWarps)
        k(m.get(id));
    return k.asFloat();
}

void drawWavelet(visage::Canvas& canvas, float x, float y, float w, float h, float phaseScale, float center,
                 unsigned colour, float lineWidth, float glowAlpha) {
    constexpr int kPts = 97;
    static thread_local visage::GraphData data;
    if (data.numPoints() != kPts)
        data.setNumPoints(kPts);
    for (int i = 0; i < kPts; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
        data[i] = 1.0f - std::clamp(phaseExample(u, phaseScale, center), 0.02f, 0.98f);
    }
    if (glowAlpha > 0.0f) {
        canvas.setColor(withAlpha(colour, glowAlpha));
        canvas.graphLine(data, x, y, w, h, lineWidth * 4.5f);
    }
    canvas.setColor(colour);
    canvas.graphLine(data, x, y, w, h, lineWidth);
}

void warpFieldGraph(Context& ctx, Graph& graph, bool compact) {
    graph.setInsets(compact ? 30.0f : 42.0f, compact ? 18.0f : 26.0f, compact ? 10.0f : 14.0f, compact ? 14.0f : 20.0f);
    auto heat = std::make_shared<visage::HeatMapData>();
    auto heatKey = std::make_shared<float>(-1.0f);
    graph.onPaint = [&ctx, compact, heat, heatKey](visage::Canvas& canvas, Graph& g) {
        paintWarpField(canvas, ctx, g, compact, *heat, *heatKey);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) { return describeWarpField(ctx, u); };

    if (!compact) {
        // Primary XY gesture anywhere on the plot: Shear (X) x Phase Scale (Y), relative drag (follow = false).
        auto xy = hba::kit::handle(ctx.model, "Shear / Phase", P::shear, P::phaseScale);
        xy.follow = false;
        graph.addHandle(std::move(xy));

        // Direct Sub Pivot rail drag handle (right edge keeps left SUB LOCK label clear).
        auto sub = hba::kit::handleY(ctx.model, "Sub Pivot", P::subPivot);
        sub.fixedX = 0.95f;
        sub.yUnit = [](float hz) { return kFrequency.unit(hz); };
        sub.yValue = [](float u) { return kFrequency.value(u); };
        sub.grabOnly = true;
        graph.addHandle(std::move(sub));

        // Direct Center / Palindrome pivot drag handle.
        auto ctr = hba::kit::handleX(ctx.model, "Center", P::center);
        ctr.fixedY = 0.90f;
        ctr.grabOnly = true;
        graph.addHandle(std::move(ctr));
    }
}

void warpCurveGraph(Context& ctx, Graph& graph) {
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kFrequency, fullFreqLines(), kWarpAxis, warpLines());
        drawCaption(canvas, g, "LOG-FREQ GROUP-DELAY WARP");
        drawSubGuardVertical(canvas, ctx, g, ctx.model.effective(P::subPivot));
        const auto warp = readWarp(ctx);
        constexpr int kPts = 129;
        std::array<float, kPts> vals{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            vals[static_cast<std::size_t>(i)] = previewWarpCurve(warp, u);
        }
        Trace trace;
        trace.set(vals, -1.0f, 1.0f);
        trace.draw(canvas, g, Look::light, 0.5f, 1.0f);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.describe = [&ctx](visage::Point u) {
        const float hz = kFrequency.value(u.x);
        const float delay = kWarpAxis.value(u.y);
        const bool locked = subMask(hz, ctx.model.effective(P::subPivot)) == 0.0f;
        return hzWithNote(hz) + (locked ? "  ·  sub-locked" : "  ·  " + signedPct(delay) + " shift");
    };
    for (std::size_t i = 0; i < kWarpPoints; ++i) {
        const P id = kWarps[i];
        const float u = static_cast<float>(i) / static_cast<float>(kWarpPoints - 1);
        Graph::Handle h;
        h.name = std::string(spec(id).name);
        h.y = static_cast<int>(id);
        h.fixedX = u;
        h.yUnit = [](float v) { return kWarpAxis.unit(v); };
        h.yValue = [](float y) { return kWarpAxis.value(y); };
        h.liveY = [&ctx, id] { return ctx.model.played(static_cast<int>(id)); };
        h.follow = true;
        graph.addHandle(std::move(h));
    }
}

void phaseScaleGraph(Context& ctx, Graph& graph) {
    graph.setInsets(12.0f, 22.0f, 12.0f, 18.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kBarTime, {{0.0f, "0", true}, {0.5f, "50%", false}, {1.0f, "100%", true}}, {-1.0f, 1.0f},
                 {{-1.0f, "", false}, {0.0f, "", true}, {1.0f, "", false}});
        drawCaption(canvas, g, "PHASE EXAMPLE");
        const float c = phaseFactor(ctx.model);
        const float center = ctx.model.effective(P::center);
        constexpr int kPts = 129;
        std::array<float, kPts> ghost{}, active{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            ghost[static_cast<std::size_t>(i)] = phaseExample(u, 1.0f, center) * 2.0f - 1.0f;
            active[static_cast<std::size_t>(i)] = phaseExample(u, c, center) * 2.0f - 1.0f;
        }
        Trace ref;
        ref.set(ghost, -1.0f, 1.0f);
        ref.draw(canvas, g, Look::ghost, -1.0f, 0.7f);
        Trace tr;
        tr.set(active, -1.0f, 1.0f);
        tr.draw(canvas, g, Look::light, 0.5f, 1.0f);
        vline(canvas, g.toX(center), g.plotY(), g.plotH(), std::max(1.0f, g.px(1.0f)),
              withAlpha(ctx.theme.accent, 0.35f));
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.describe = [&ctx](visage::Point u) {
        return "Center " + pct(u.x) + "  ·  Phase " + pct(ctx.model.effective(P::phaseScale));
    };
    auto h = hba::kit::handleX(ctx.model, "Center", P::center);
    h.fixedY = 0.5f;
    graph.addHandle(std::move(h));
}

void bounceGraph(Context& ctx, Graph& graph) {
    graph.setInsets(40.0f, 22.0f, 10.0f, 18.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kFrequency, {{100.0f, "100", false}, {1000.0f, "1k", true}, {10000.0f, "10k", false}},
                 kWarpAxis, {{-1.0f, "", false}, {0.0f, "0", true}, {1.0f, "", false}});
        drawCaption(canvas, g, "BOUNCE GD");
        drawSubGuardVertical(canvas, ctx, g, ctx.model.effective(P::subPivot));
        const float depth = ctx.model.effective(P::bounce);
        const float rate = ctx.model.effective(P::bounceRate);
        const float phase = ctx.model.effective(P::bouncePhase) * (kTwoPi / 360.0f);
        constexpr int kPts = 129;
        std::array<float, kPts> vals{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            vals[static_cast<std::size_t>(i)] = subMask(kFrequency.value(u), ctx.model.effective(P::subPivot)) * depth *
                                                std::sin(kTwoPi * rate * u + phase);
        }
        Trace tr;
        tr.set(vals, -1.0f, 1.0f);
        tr.draw(canvas, g, Look::light, 0.5f, 1.0f);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.describe = [&ctx](visage::Point u) {
        return hzWithNote(kFrequency.value(u.x)) + "  ·  " + pct(ctx.model.effective(P::bounce)) + " depth";
    };
    auto h = hba::kit::handle(ctx.model, "Bounce / Rate", P::bounceRate, P::bounce);
    h.follow = false;
    graph.addHandle(std::move(h));
}

void spaceGraph(Context& ctx, Graph& graph) {
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kFrequency, fullFreqLines(), kDbAxis, dbLines());
        drawCaption(canvas, g, "SUB PIVOT & TILT EQ");
        const auto& spec = ctx.model.visuals().inputSpectrumDb;
        Trace shade;
        shade.set(spec, kDbAxis.min, kDbAxis.max);
        shade.draw(canvas, g, Look::shade, 0.0f, 0.9f);

        const float pivotHz = ctx.model.effective(P::subPivot);
        drawSubGuardVertical(canvas, ctx, g, pivotHz);

        // Overlaid Tilt EQ response (pivoted at 1 kHz, +/- 12 dB mapped across plot).
        const float tiltDb = ctx.model.effective(P::tilt);
        char tbuf[32];
        std::snprintf(tbuf, sizeof tbuf, "TILT %+.1f dB", static_cast<double>(tiltDb));
        caps(canvas, ctx, tbuf, g.plotX() + g.plotW() - g.px(108.0f), g.plotY() + g.px(5.0f), g.px(12.0f), 0.72f, 8.0f,
             visage::Font::kRight, g.px(100.0f), std::fabs(tiltDb) > 0.05f ? ctx.theme.accent : ctx.theme.ink);
        constexpr int kPts = 129;
        std::array<float, kPts> eq{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            const float hz = kFrequency.value(u);
            eq[static_cast<std::size_t>(i)] = toneGainDb(hz, pivotHz, tiltDb, ctx.model.sampleRate());
        }
        Trace eqRef;
        std::array<float, kPts> zero{};
        eqRef.set(zero, -15.0f, 15.0f);
        eqRef.draw(canvas, g, Look::ghost, -1.0f, 0.5f);
        Trace eqTrace;
        eqTrace.set(eq, -15.0f, 15.0f);
        eqTrace.draw(canvas, g, Look::light, -1.0f, 1.0f);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) {
        const float hz = kFrequency.value(u.x);
        const bool locked = subMask(hz, ctx.model.effective(P::subPivot)) == 0.0f;
        return hzWithNote(hz) + (locked ? "  ·  sub-locked" : "  ·  drag for Sub Pivot / Tilt");
    };
    auto h = hba::kit::handle(ctx.model, "Sub Pivot / Tilt", P::subPivot, P::tilt);
    h.xUnit = [](float hz) { return kFrequency.unit(hz); };
    h.xValue = [](float x) { return kFrequency.value(x); };
    graph.addHandle(std::move(h));
}

void outputGraph(Context& ctx, Graph& graph) {
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kFrequency, fullFreqLines(), kDbAxis, dbLines());
        drawCaption(canvas, g, "SPECTRUM, FOLLOWER & CEILING");
        const auto& v = ctx.model.visuals();
        Trace spec;
        spec.set(v.inputSpectrumDb, kDbAxis.min, kDbAxis.max);
        spec.draw(canvas, g, Look::shade, 0.0f, 0.9f);

        Trace env;
        env.set(v.envHistory, 0.0f, 1.0f);
        env.draw(canvas, g, Look::light, 0.0f, 0.85f);

        const float ceilDb = ctx.model.effective(P::ceiling);
        const float yCeil = g.toY(kDbAxis.unit(ceilDb));
        hline(canvas, g.plotX(), yCeil, g.plotW(), std::max(1.0f, g.px(1.25f)),
              withAlpha(ctx.theme.accent, v.gainReductionDb > 0.2f ? 0.95f : 0.45f));
        char buf[32];
        std::snprintf(buf, sizeof buf, "CEILING %+.1f dB", static_cast<double>(ceilDb));
        caps(canvas, ctx, buf, g.plotX() + g.plotW() - g.px(122.0f),
             std::min(g.toY(0.0f) - g.px(18.0f), yCeil + g.px(7.0f)), g.px(12.0f), 0.72f, 8.0f, visage::Font::kRight,
             g.px(114.0f), ctx.theme.ink);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [](visage::Point u) {
        return hzWithNote(kFrequency.value(u.x)) + "  ·  " +
               std::to_string(static_cast<int>(std::lround(kDbAxis.value(u.y)))) + " dB";
    };
    auto h = hba::kit::handleY(ctx.model, "Ceiling", P::ceiling);
    h.fixedX = 0.92f;
    h.yUnit = [](float db) { return kDbAxis.unit(db); };
    h.yValue = [](float y) { return clampValue(spec(P::ceiling), kDbAxis.value(y)); };
    graph.addHandle(std::move(h));
}

} // namespace sk::ui
