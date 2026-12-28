// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"

#include "wk/engine.h"

#include <hba/dsp/svf_response.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

namespace wk::ui {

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
using hba::ui::colour::withAlpha;
using Look = Trace::Look;
using P = ParamId;

std::string pct(float v) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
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

// Bipolar Schlieren colormap: 0.5 = obsidian rest, >0.5 = luminous glacier cyan, <0.5 = deep indigo -> amber crest.
const visage::Gradient& wavefieldRamp() {
    static const visage::Gradient ramp = visage::Gradient::fromSampleFunction(256, [](float v) {
        const float s = (v - 0.5f) * 2.0f;
        const float mag = std::min(1.0f, std::fabs(s));
        if (mag < 0.02f)
            return visage::Color(0x00090b10u);
        const float powM = std::pow(mag, 0.78f);
        if (s >= 0.0f) {
            const float hue = lerp(194.0f, 168.0f, powM);
            const float lit = lerp(0.28f, 0.92f, powM);
            const float chr = lerp(0.08f, 0.145f, std::sin(powM * std::numbers::pi_v<float> * 0.75f));
            return visage::Color(withAlpha(hba::kit::oklchArgb(hue, lit, chr), 0.15f + 0.85f * powM));
        }
        const float hue = lerp(248.0f, 44.0f, powM * powM);
        const float lit = lerp(0.24f, 0.78f, powM);
        const float chr = lerp(0.09f, 0.155f, powM);
        return visage::Color(withAlpha(hba::kit::oklchArgb(hue, lit, chr), 0.15f + 0.85f * powM));
    });
    return ramp;
}

const visage::Gradient& geometryRamp() {
    static const visage::Gradient ramp = visage::Gradient::fromSampleFunction(256, [](float v) {
        const float p = std::clamp(v, 0.0f, 1.0f);
        if (p < 0.02f)
            return visage::Color(0x00090b10u);
        const float hue = lerp(206.0f, 48.0f, p);
        const float lit = lerp(0.32f, 0.84f, std::pow(p, 0.85f));
        const float chr = lerp(0.07f, 0.14f, p);
        return visage::Color(withAlpha(hba::kit::oklchArgb(hue, lit, chr), 0.12f + 0.76f * p));
    });
    return ramp;
}

const std::vector<GridLine>& unitLines() {
    static const std::vector<GridLine> lines{
        {0.0f, "0", true}, {0.25f, "", false}, {0.5f, "50%", true}, {0.75f, "", false}, {1.0f, "100%", true}};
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

StepParams currentStepParams(const Context& ctx) {
    Params pl = Params::defaults();
    for (int i = 0; i < kParamCount; ++i)
        pl[static_cast<ParamId>(i)] = ctx.model.effective(static_cast<ParamId>(i));
    const auto& eng = ctx.model.visuals().engine;
    return Engine::buildBaseStepParams(pl, eng.gridN > 0 ? eng.gridN : 128, ctx.model.sampleRate(), 1.0f, eng.envLevel,
                                       eng.floquetPhase);
}

void drawClampOverlay(visage::Canvas& canvas, const Context& ctx, const Graph& g, const StepParams& sp, bool subtle) {
    if (sp.clampShape == 0u)
        return;
    const float strength = std::clamp(sp.clampStiff / 14.0f + std::max(0.0f, sp.clampDamp - 0.02f) / 0.14f, 0.0f, 1.0f);
    if (strength < 0.08f)
        return;
    const auto& t = ctx.theme;
    const float alpha = (subtle ? 0.28f : 0.65f) * strength;
    const unsigned wallCol = withAlpha(hba::kit::oklchArgb(52.0f, 0.78f, 0.13f), alpha);
    const unsigned lineCol = withAlpha(hba::kit::oklchArgb(56.0f, 0.85f, 0.15f), (subtle ? 0.55f : 0.90f) * strength);
    const float x0 = g.plotX(), y0 = g.plotY(), w = g.plotW(), h = g.plotH();
    const float strokeW = std::max(1.2f, g.px(1.6f));

    if (sp.clampShape == 1u) {
        const float bx = g.toX(std::clamp(sp.clampPos, 0.14f, 0.96f));
        canvas.setColor(withAlpha(wallCol, alpha * 0.42f));
        canvas.rectangle(bx, y0, std::max(0.0f, x0 + w - bx), h);
        vline(canvas, bx, y0, h, strokeW, lineCol);
    } else if (sp.clampShape == 2u) {
        const float cx = g.toX(0.5f), cy = g.toY(0.5f);
        const float rIn = std::clamp(sp.clampPos, 0.04f, 0.42f);
        const float rxIn = rIn * w, ryIn = rIn * h;
        visage::Path ringIn, ringOut;
        constexpr int segs = 48;
        for (int i = 0; i <= segs; ++i) {
            const float a = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(segs);
            const float px = cx + rxIn * std::cos(a), py = cy + ryIn * std::sin(a);
            const float ox = cx + 0.47f * w * std::cos(a), oy = cy + 0.47f * h * std::sin(a);
            if (i == 0) {
                ringIn.moveTo(px, py);
                ringOut.moveTo(ox, oy);
            } else {
                ringIn.lineTo(px, py);
                ringOut.lineTo(ox, oy);
            }
        }
        canvas.setColor(lineCol);
        canvas.stroke(ringIn, 0.0f, 0.0f, g.width(), g.height(), strokeW);
        canvas.setColor(withAlpha(t.ink, alpha * 0.7f));
        canvas.stroke(ringOut, 0.0f, 0.0f, g.width(), g.height(), std::max(1.0f, g.px(1.1f)));
    } else if (sp.clampShape == 3u) {
        visage::Path leftM, rightM;
        constexpr int segs = 32;
        for (int i = 0; i <= segs; ++i) {
            const float ny = static_cast<float>(i) / static_cast<float>(segs);
            const float dy = ny - 0.5f;
            const float curve = 0.75f * dy * dy;
            const float lx = (0.14f + 0.20f * std::clamp(sp.clampPos, 0.0f, 1.0f)) + curve;
            const float rx = (0.90f - 0.16f * std::clamp(sp.clampPos, 0.0f, 1.0f)) - 0.55f * curve;
            if (i == 0) {
                leftM.moveTo(g.toX(lx), g.toY(ny));
                rightM.moveTo(g.toX(rx), g.toY(ny));
            } else {
                leftM.lineTo(g.toX(lx), g.toY(ny));
                rightM.lineTo(g.toX(rx), g.toY(ny));
            }
        }
        canvas.setColor(lineCol);
        canvas.stroke(leftM, 0.0f, 0.0f, g.width(), g.height(), strokeW);
        canvas.stroke(rightM, 0.0f, 0.0f, g.width(), g.height(), strokeW);
    } else if (sp.clampShape == 4u) {
        const float wx = g.toX(std::clamp(sp.clampPos, 0.20f, 0.80f));
        const float s1a = g.toY(0.39f), s1b = g.toY(0.29f);
        const float s2a = g.toY(0.71f), s2b = g.toY(0.61f);
        vline(canvas, wx, y0, std::max(0.0f, s2a - y0), strokeW * 1.4f, lineCol);
        vline(canvas, wx, s2b, std::max(0.0f, s1a - s2b), strokeW * 1.4f, lineCol);
        vline(canvas, wx, s1b, std::max(0.0f, y0 + h - s1b), strokeW * 1.4f, lineCol);
    }
}

void drawFloquetOverlay(visage::Canvas& canvas, const Context& ctx, const Graph& g, const StepParams& sp) {
    if (sp.floquetDepth <= 0.005f)
        return;
    const float cx = g.toX(0.5f), cy = g.toY(0.5f);
    const float rad = std::min(g.plotW(), g.plotH()) * 0.44f;
    const int lobes = std::max(2, static_cast<int>(std::lround(sp.floquetOrder)));
    const unsigned col = withAlpha(ctx.theme.accent, 0.22f + 0.55f * (sp.floquetDepth / 0.35f));
    for (int k = 0; k < lobes; ++k) {
        const float theta =
            (2.0f * std::numbers::pi_v<float> * static_cast<float>(k) + sp.floquetPhase) / static_cast<float>(lobes);
        visage::Path ray;
        ray.moveTo(cx + rad * 0.18f * std::cos(theta), cy - rad * 0.18f * std::sin(theta));
        ray.lineTo(cx + rad * std::cos(theta), cy - rad * std::sin(theta));
        canvas.setColor(col);
        canvas.stroke(ray, 0.0f, 0.0f, g.width(), g.height(), std::max(1.0f, g.px(1.2f)), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
    }
}

void fillWavefieldHeat(visage::HeatMapData& heat, const std::array<std::int8_t, kVisGridSize * kVisGridSize>& field) {
    heat.setDimensions(kVisGridSize, kVisGridSize);
    for (int vy = 0; vy < kVisGridSize; ++vy) {
        const int dstR = kVisGridSize - 1 - vy;
        for (int vx = 0; vx < kVisGridSize; ++vx) {
            const float norm = static_cast<float>(field[static_cast<std::size_t>(vy * kVisGridSize + vx)]) / 127.0f;
            heat.set(vx, dstR, std::clamp(0.5f + 0.5f * norm, 0.0f, 1.0f));
        }
    }
}

void paintWavefieldStage(visage::Canvas& canvas, Context& ctx, Graph& g, bool compact, visage::HeatMapData& heat,
                         float& cachedHeatKey) {
    const auto& t = ctx.theme;
    const auto& eng = ctx.model.visuals().engine;
    const StepParams sp = currentStepParams(ctx);

    if (!compact) {
        drawGrid(canvas, g, kUnitAxis, unitLines(), kUnitAxis,
                 {{0.0f, "0", true}, {0.5f, "0.5", true}, {1.0f, "1.0", true}});
        char caption[128];
        std::snprintf(caption, sizeof caption, "2D GPU WAVEFIELD  ·  %d×%d CELLS  ·  %s",
                      eng.gridN > 0 ? eng.gridN : 128, eng.gridN > 0 ? eng.gridN : 128, backendShortName(eng.backend));
        drawCaption(canvas, g, caption);
    } else {
        drawGrid(canvas, g, kUnitAxis, {{0.0f, "", true}, {0.5f, "", false}, {1.0f, "", true}}, kUnitAxis,
                 {{0.0f, "", true}, {0.5f, "", false}, {1.0f, "", true}});
        drawCaption(canvas, g, "WAVEFIELD");
    }

    const float x0 = g.plotX(), y0 = g.plotY(), w = g.plotW(), h = g.plotH();

    Key hk;
    for (std::size_t i = 0; i < eng.field.size(); i += 3)
        hk(static_cast<int>(eng.field[i]));
    const float hKey = hk.asFloat();
    if (hKey != cachedHeatKey) {
        cachedHeatKey = hKey;
        fillWavefieldHeat(heat, eng.field);
    }
    canvas.setColor(visage::Brush::horizontal(wavefieldRamp()));
    canvas.heatMap(heat, x0, y0, w, h);

    // Subtle edge absorber glow if open-boundary sponge is active.
    if (sp.edgeAbsorb != 0u) {
        canvas.setColor(withAlpha(t.accent, 0.14f));
        canvas.roundedRectangleBorder(x0 + g.px(2.0f), y0 + g.px(2.0f), w - g.px(4.0f), h - g.px(4.0f), g.px(3.0f),
                                      g.px(3.0f));
    }

    drawClampOverlay(canvas, ctx, g, sp, false);
    drawFloquetOverlay(canvas, ctx, g, sp);

    // Live markers for Exciter, Pickup L, Pickup R (actual played/smoothed positions).
    const float ex = g.toX(ctx.model.sounding() ? eng.excX : ctx.model.effective(P::excX));
    const float ey = g.toY(ctx.model.sounding() ? eng.excY : ctx.model.effective(P::excY));
    const float lx = g.toX(ctx.model.sounding() ? eng.pickLX : ctx.model.effective(P::pickLX));
    const float ly = g.toY(ctx.model.sounding() ? eng.pickLY : ctx.model.effective(P::pickLY));
    const float rx = g.toX(ctx.model.sounding() ? eng.pickRX : ctx.model.effective(P::pickRX));
    const float ry = g.toY(ctx.model.sounding() ? eng.pickRY : ctx.model.effective(P::pickRY));

    // Mach V-cone indicator behind exciter when supersonic or moving fast.
    if (eng.machNumber > 0.25f) {
        const float sinMu = 1.0f / std::max(1.05f, eng.machNumber);
        const float halfAngle = std::asin(std::clamp(sinMu, 0.22f, 1.0f));
        const float coneLen = g.px(26.0f + 24.0f * std::min(eng.machNumber, 2.5f));
        visage::Path cone;
        cone.moveTo(ex - coneLen * std::cos(halfAngle), ey - coneLen * std::sin(halfAngle));
        cone.lineTo(ex, ey);
        cone.lineTo(ex - coneLen * std::cos(halfAngle), ey + coneLen * std::sin(halfAngle));
        canvas.setColor(withAlpha(machColour(eng.machNumber), 0.72f));
        canvas.stroke(cone, 0.0f, 0.0f, g.width(), g.height(), std::max(1.2f, g.px(1.6f)), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
    }

    const unsigned excCol = machColour(eng.machNumber);
    const float rExc = g.px(compact ? 4.5f : 6.0f);
    canvas.setColor(withAlpha(excCol, 0.24f));
    canvas.circle(ex - rExc * 2.2f, ey - rExc * 2.2f, rExc * 4.4f);
    canvas.setColor(excCol);
    canvas.circle(ex - rExc, ey - rExc, rExc * 2.0f);

    const float rPick = g.px(compact ? 4.0f : 5.0f);
    canvas.setColor(withAlpha(t.ink, 0.85f));
    canvas.ring(lx - rPick, ly - rPick, rPick * 2.0f, std::max(1.2f, g.px(1.5f)));
    canvas.ring(rx - rPick, ry - rPick, rPick * 2.0f, std::max(1.2f, g.px(1.5f)));
    if (!compact) {
        caps(canvas, ctx, "L", lx + rPick + g.px(3.0f), ly - g.px(6.0f), g.px(12.0f), 0.78f, 8.2f, visage::Font::kLeft,
             0.0f, t.ink);
        caps(canvas, ctx, "R", rx + rPick + g.px(3.0f), ry - g.px(6.0f), g.px(12.0f), 0.78f, 8.2f, visage::Font::kLeft,
             0.0f, t.ink);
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

} // namespace

float pictureKey(const Context& ctx) {
    auto& m = ctx.model;
    const auto& e = m.visuals().engine;
    Key k;
    k(m.wiredKey())(m.sounding() ? 1.0 : 0.0)(e.gridN)(static_cast<int>(e.backend))(e.frozen ? 1 : 0);
    if (m.sounding()) {
        k(e.machNumber)(e.envLevel)(e.excX)(e.excY)(e.pickLX)(e.pickLY)(e.pickRX)(e.pickRY)(e.clampPos);
        if (e.floquetDepth > 1.0e-4f)
            k(e.floquetPhase);
        for (std::size_t i = 0; i < e.field.size(); i += 8)
            k(static_cast<int>(e.field[i]));
    }
    for (const P id :
         {P::surfaceMode, P::tension,   P::stiffness,    P::crash,        P::buckle,       P::decay,      P::damping,
          P::inputWarp,   P::keyTrack,  P::edgeAbsorb,   P::excX,         P::excY,         P::bow,        P::machWake,
          P::grain,       P::excWidth,  P::strikeGain,   P::stereoInject, P::freeze,       P::clampShape, P::clampPos,
          P::clampStiff,  P::clampDamp, P::floquetDepth, P::floquetRate,  P::floquetOrder, P::orbitMode,  P::orbitRate,
          P::pickLX,      P::pickLY,    P::pickRX,       P::pickRY,       P::pickupBlend,  P::subPivot,   P::subMono,
          P::tilt,        P::mix,       P::ceiling,      P::outputGain,   P::limit})
        k(m.get(id));
    return k.asFloat();
}

void wavefieldStageGraph(Context& ctx, Graph& graph, bool compact) {
    graph.setInsets(compact ? 24.0f : 36.0f, compact ? 18.0f : 26.0f, compact ? 10.0f : 14.0f, compact ? 14.0f : 20.0f);
    auto heat = std::make_shared<visage::HeatMapData>();
    auto heatKey = std::make_shared<float>(-1.0f);
    graph.onPaint = [&ctx, compact, heat, heatKey](visage::Canvas& canvas, Graph& g) {
        paintWavefieldStage(canvas, ctx, g, compact, *heat, *heatKey);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "Surface (%.0f%%, %.0f%%)  ·  Mach %.2f×  ·  drag Exciter / L / R / Clamp",
                      static_cast<double>(u.x * 100.0f), static_cast<double>(u.y * 100.0f),
                      static_cast<double>(ctx.model.visuals().engine.machNumber));
        return std::string(buf);
    };

    if (!compact) {
        auto exc = hba::kit::handle(ctx.model, "Exciter", P::excX, P::excY);
        exc.follow = true;
        graph.addHandle(std::move(exc));

        auto pickL = hba::kit::handle(ctx.model, "Pickup L", P::pickLX, P::pickLY);
        pickL.grabOnly = true;
        graph.addHandle(std::move(pickL));

        auto pickR = hba::kit::handle(ctx.model, "Pickup R", P::pickRX, P::pickRY);
        pickR.grabOnly = true;
        graph.addHandle(std::move(pickR));

        auto cl = hba::kit::handleX(ctx.model, "Clamp Pos", P::clampPos);
        cl.fixedY = 0.08f;
        cl.grabOnly = true;
        graph.addHandle(std::move(cl));
    }
}

void surfacePhysicsGraph(Context& ctx, Graph& graph) {
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kUnitAxis, {{0.0f, "0", true}, {0.5f, "STRAIN", false}, {1.0f, "MAX", true}}, {1.0f, 3.0f},
                 {{1.0f, "1.0×", true}, {1.5f, "1.5×", false}, {2.0f, "2.0×", false}, {3.0f, "3.0×", false}});
        drawCaption(canvas, g, "NONLINEAR WAVE-SPEED STIFFENING");
        const StepParams sp = currentStepParams(ctx);
        constexpr int kPts = 129;
        std::array<float, kPts> linearRef{}, restCurve{}, liveCurve{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            const float strain = u * 0.35f;
            linearRef[static_cast<std::size_t>(i)] = 1.0f;
            restCurve[static_cast<std::size_t>(i)] =
                effectiveWaveSpeedRatio(strain, sp.betaNonlinear, sp.lambda0Sq, sp.lambdaHeadroom, 0.0f);
            liveCurve[static_cast<std::size_t>(i)] =
                effectiveWaveSpeedRatio(strain, sp.betaNonlinear, sp.lambda0Sq, sp.lambdaHeadroom, sp.tensionWarp);
        }
        Trace ref;
        ref.set(linearRef, 1.0f, 3.0f);
        ref.draw(canvas, g, Look::ghost, -1.0f, 0.55f);
        if (sp.tensionWarp > 0.02f) {
            Trace warped;
            warped.set(liveCurve, 1.0f, 3.0f);
            warped.draw(canvas, g, Look::shade, 0.0f, 0.55f);
        }
        Trace tr;
        tr.set(restCurve, 1.0f, 3.0f);
        tr.draw(canvas, g, Look::light, 0.0f, 1.0f);

        char info[64];
        std::snprintf(info, sizeof info, "c0 %.2f  ·  STIFF %.0f%%", static_cast<double>(std::sqrt(sp.lambda0Sq)),
                      static_cast<double>(ctx.model.effective(P::stiffness) * 100.0f));
        caps(canvas, ctx, info, g.plotX() + g.plotW() - g.px(148.0f), g.plotY() + g.px(6.0f), g.px(12.0f), 0.72f, 8.2f,
             visage::Font::kRight, g.px(140.0f), ctx.theme.ink);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.describe = [&ctx](visage::Point) {
        return "Crash " + pct(ctx.model.effective(P::crash)) + "  ·  Tension " + pct(ctx.model.effective(P::tension)) +
               "  ·  drag to shape";
    };
    auto h = hba::kit::handle(ctx.model, "Crash / Tension", P::crash, P::tension);
    graph.addHandle(std::move(h));
}

void kineticMachGraph(Context& ctx, Graph& graph) {
    graph.setInsets(40.0f, 22.0f, 12.0f, 20.0f);
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kMachAxis,
                 {{0.0f, "0", true}, {1.0f, "MACH 1", true}, {2.0f, "2×", false}, {3.0f, "3×", false}}, {0.0f, 1.2f},
                 {{0.0f, "0", true}, {0.6f, "0.6", false}, {1.2f, "1.2", false}});
        drawCaption(canvas, g, "STRIBECK BOW & SUPERSONIC MACH WAKE");
        const StepParams sp = currentStepParams(ctx);
        const float c0 = std::sqrt(std::max(1.0e-4f, sp.lambda0Sq));

        // Sonic barrier vertical rule at Mach 1.0.
        const float sonicX = g.toX(kMachAxis.unit(1.0f));
        canvas.setColor(withAlpha(machColour(1.2f), 0.08f));
        canvas.rectangle(sonicX, g.plotY(), std::max(0.0f, g.plotX() + g.plotW() - sonicX), g.plotH());
        vline(canvas, sonicX, g.plotY(), g.plotH(), std::max(1.0f, g.px(1.25f)), withAlpha(machColour(1.2f), 0.65f));

        constexpr int kPts = 129;
        std::array<float, kPts> curve{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            const float mach = kMachAxis.value(u);
            curve[static_cast<std::size_t>(i)] =
                std::min(1.2f, kineticForceCurve(mach * c0, c0, sp.bowGain, sp.wakeGain));
        }
        Trace tr;
        tr.set(curve, 0.0f, 1.2f);
        tr.draw(canvas, g, Look::light, 0.0f, 1.0f);

        const float liveMach = std::clamp(ctx.model.visuals().engine.machNumber, 0.0f, 3.0f);
        if (liveMach > 0.02f) {
            const float liveF = std::min(1.2f, kineticForceCurve(liveMach * c0, c0, sp.bowGain, sp.wakeGain));
            const float dx = g.toX(kMachAxis.unit(liveMach));
            const float dy = g.toY(liveF / 1.2f);
            const float dr = g.px(4.5f);
            canvas.setColor(machColour(liveMach));
            canvas.circle(dx - dr, dy - dr, dr * 2.0f);
        }
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.describe = [&ctx](visage::Point u) {
        char buf[80];
        std::snprintf(buf, sizeof buf, "Mach %.2f×  ·  Bow %d%%  ·  Wake %d%%",
                      static_cast<double>(kMachAxis.value(u.x)),
                      static_cast<int>(std::lround(ctx.model.effective(P::bow) * 100.0f)),
                      static_cast<int>(std::lround(ctx.model.effective(P::machWake) * 100.0f)));
        return std::string(buf);
    };
    auto h = hba::kit::handle(ctx.model, "Mach Wake / Bow", P::machWake, P::bow);
    graph.addHandle(std::move(h));
}

void clampGeometryGraph(Context& ctx, Graph& graph) {
    graph.setInsets(32.0f, 22.0f, 12.0f, 18.0f);
    auto heat = std::make_shared<visage::HeatMapData>();
    auto heatKey = std::make_shared<float>(-1.0f);
    graph.onPaint = [&ctx, heat, heatKey](visage::Canvas& canvas, Graph& g) {
        drawGrid(canvas, g, kUnitAxis, {{0.0f, "0", true}, {0.5f, "0.5", false}, {1.0f, "1", true}}, kUnitAxis,
                 {{0.0f, "0", true}, {0.5f, "0.5", false}, {1.0f, "1", true}});
        drawCaption(canvas, g, "CLAMP WALL & FLOQUET VORTEX FIELD");
        const StepParams sp = currentStepParams(ctx);

        Key hk;
        hk(static_cast<int>(sp.clampShape))(sp.clampPos)(sp.clampStiff)(sp.clampDamp)(sp.floquetDepth)(sp.floquetOrder);
        if (ctx.model.sounding() && sp.floquetDepth > 1.0e-4f)
            hk(sp.floquetPhase);
        const float k = hk.asFloat();
        if (k != *heatKey) {
            *heatKey = k;
            constexpr int kN = 48;
            heat->setDimensions(kN, kN);
            const float half = 0.5f * static_cast<float>(kN);
            for (int y = 0; y < kN; ++y) {
                const int dstR = kN - 1 - y;
                for (int x = 0; x < kN; ++x) {
                    const float wall =
                        computeWallMask(static_cast<float>(x), static_cast<float>(y), static_cast<float>(kN), sp);
                    float v = wall * std::clamp(sp.clampStiff / 24.0f + sp.clampDamp * 2.0f, 0.0f, 1.0f);
                    if (sp.floquetDepth > 1.0e-4f) {
                        const float th = std::atan2(static_cast<float>(y) - half, static_cast<float>(x) - half);
                        const float fl = 0.5f + 0.5f * std::cos(sp.floquetOrder * th - sp.floquetPhase);
                        v = std::max(v, fl * (sp.floquetDepth / 0.35f) * 0.55f);
                    }
                    heat->set(x, dstR, std::clamp(v, 0.0f, 1.0f));
                }
            }
        }
        canvas.setColor(visage::Brush::horizontal(geometryRamp()));
        canvas.heatMap(*heat, g.plotX(), g.plotY(), g.plotW(), g.plotH());
        drawClampOverlay(canvas, ctx, g, sp, false);
        drawFloquetOverlay(canvas, ctx, g, sp);
    };
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding() && ctx.model.effective(P::floquetDepth) > 0.01f; };
    graph.describe = [&ctx](visage::Point) {
        return hba::kit::choiceName(ctx, static_cast<int>(P::clampShape)) + "  ·  Pos " +
               pct(ctx.model.effective(P::clampPos)) + "  ·  Stiff " + pct(ctx.model.effective(P::clampStiff));
    };
    auto h = hba::kit::handle(ctx.model, "Clamp Pos / Stiff", P::clampPos, P::clampStiff);
    graph.addHandle(std::move(h));
}

void pickupsToneGraph(Context& ctx, Graph& graph) {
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

        const float tiltDb = ctx.model.effective(P::tilt);
        char tbuf[32];
        std::snprintf(tbuf, sizeof tbuf, "TILT %+.1f dB", static_cast<double>(tiltDb));
        caps(canvas, ctx, tbuf, g.plotX() + g.plotW() - g.px(108.0f), g.plotY() + g.px(5.0f), g.px(12.0f), 0.72f, 8.0f,
             visage::Font::kRight, g.px(100.0f), std::fabs(tiltDb) > 0.05f ? ctx.theme.accent : ctx.theme.ink);
        constexpr int kPts = 129;
        std::array<float, kPts> eq{}, zero{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            eq[static_cast<std::size_t>(i)] = toneGainDb(kFrequency.value(u), pivotHz, tiltDb, ctx.model.sampleRate());
        }
        Trace eqRef;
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
        return hzWithNote(hz) +
               (hz < ctx.model.effective(P::subPivot) ? "  ·  sub-mono band" : "  ·  drag for Sub Pivot / Tilt");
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

} // namespace wk::ui
