// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor Deck: 6 Knob-Twister & Automation Station Pages:
//   0 = Complex Osc & Sub
//   1 = ADAA2 Wavefolder & CdS Vactrol LPG
//   2 = Diode-Acid & Nord Filter
//   3 = 32-Step Polymetric Sequencer & Arpeggiator
//   4 = Envelopes & Standard Studio Voicing
//   5 = Dimension Chorus, Ping-Pong Delay & Dark Space
// Plus 4 Motion Curve Modulators, 32-Slot Via-Scaled Matrix, Route Responses, and Preset Library.
#include "panels.h"

#include "vr/dsp_law.h"

#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace vr::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotTop;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

constexpr float kLowHz = 20.0f;
constexpr float kHighHz = 20000.0f;
constexpr float kFloorDb = -24.0f;
constexpr float kCeilingDb = 18.0f;
inline const Axis kFreqAxis{kLowHz, kHighHz, true};

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::vector<hba::kit::GridLine> dbLines() {
    return {{+12.0f, "+12"}, {0.0f, "0 dB", true}, {-12.0f, "-12"}, {-24.0f, "-24"}};
}

// ============================================================================
// 0. COMPLEX OSCILLATOR & SUB PAGE
// ============================================================================
std::unique_ptr<Page> oscPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "COMPLEX OSC  ·  WEST COAST & FEEDBACK",
                                       [&ctx] { return choiceText(ctx, ParamId::oscShape); });
    Page& p = *page;
    p.setRole("Thru-zero FM, hard sync, ring mod, JP feedback oscillator, and sub anchor.");
    p.chooser(ParamId::oscShape, "CARRIER SHAPE");
    p.chooser(ParamId::xmodMode, "X-MOD MODE");
    p.toggle(ParamId::modRatioLock, "Harmonic Mod Ratio Lock");
    p.tokens(ParamId::subOctave, "SUB OCTAVE", 11.0f, 12.0f);

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Symmetry · FM Index";
        h.x = static_cast<int>(ParamId::oscSym);
        h.y = static_cast<int>(ParamId::fmIndex);
        h.place = [&ctx](bool played) {
            const float sym =
                played ? ctx.model.played(static_cast<int>(ParamId::oscSym)) : ctx.model.restParams()[ParamId::oscSym];
            const float fm = played ? ctx.model.played(static_cast<int>(ParamId::fmIndex))
                                    : ctx.model.restParams()[ParamId::fmIndex];
            return visage::Point{std::clamp(sym, 0.0f, 1.0f), std::clamp(fm, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::oscSym, ctx.model.throughRoutes(ParamId::oscSym, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::fmIndex, ctx.model.throughRoutes(ParamId::fmIndex, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h));
    }
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::oscShape));
        k.add(ctx.model.get(ParamId::oscSym));
        k.add(ctx.model.get(ParamId::modRatio));
        k.add(ctx.model.get(ParamId::modFine));
        k.add(ctx.model.get(ParamId::modRatioLock));
        k.add(ctx.model.get(ParamId::fmIndex));
        k.add(ctx.model.get(ParamId::xmodMode));
        k.add(ctx.model.get(ParamId::fbAmount));
        k.add(ctx.model.get(ParamId::modLevel));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const auto shape = static_cast<OscShape>(played.choice(ParamId::oscShape));
        const auto xmod = static_cast<XModMode>(played.choice(ParamId::xmodMode));
        const double sym = std::clamp(static_cast<double>(played[ParamId::oscSym]), 0.06, 0.94);
        const double fm = std::clamp(static_cast<double>(played[ParamId::fmIndex]), 0.0, 1.0);
        const double fb = std::clamp(static_cast<double>(played[ParamId::fbAmount]), 0.0, 1.0);
        const double mult =
            modFreqMultiplier(played[ParamId::modRatio], played[ParamId::modFine], played.on(ParamId::modRatioLock));

        char cap[112];
        std::snprintf(cap, sizeof cap, "%s  ·  %s  ·  RATIO %.2fx  ·  FM %.0f%%",
                      upper(choices::oscShape[static_cast<std::size_t>(shape)]).c_str(),
                      upper(choices::xmodMode[static_cast<std::size_t>(xmod)]).c_str(), mult, fm * 100.0);
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;
        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.08f));

        // Modulator ghost wave in Electric Cyan + Complex Carrier wave in Acid Chartreuse
        constexpr int kN = 144;
        float ox = 0.0f, oy = 0.0f;
        canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.45f));
        const double visMult = std::clamp(mult, 0.5, 6.0);
        for (int i = 0; i < kN; ++i) {
            const double p01 = static_cast<double>(i) / static_cast<double>(kN - 1);
            const double m = std::sin(2.0 * law::kPi * p01 * visMult);
            const float x = px0 + static_cast<float>(p01) * pw;
            const float y = midY - static_cast<float>(m) * ph * 0.30f;
            if (i > 0)
                canvas.segment(ox, oy, x, y, graph.px(1.2f), true);
            ox = x;
            oy = y;
        }

        double phase = 0.0;
        double prevFb1 = 0.0;
        double prevFb2 = 0.0;
        double prev = 0.0;
        canvas.setColor(acidLight());
        for (int i = 0; i < kN; ++i) {
            const double p01 = static_cast<double>(i) / static_cast<double>(kN - 1);
            const double modSig = std::sin(2.0 * law::kPi * p01 * visMult);
            double dp = 1.0 / static_cast<double>(kN - 1);
            if (xmod == XModMode::tzFm)
                dp *= (1.0 + fm * fm * 4.5 * modSig);
            else if (xmod == XModMode::sync)
                dp *= std::exp2(fm * 2.2);
            phase += dp;
            const double fbSmooth = 0.5 * (prevFb1 + prevFb2);
            const double phW = (phase + fbSmooth * fb * 0.25) - std::floor(phase + fbSmooth * fb * 0.25);
            const double fbNow = std::sin(2.0 * law::kPi * phW);
            double s = 0.0;
            if (shape == OscShape::sine)
                s = std::sin(2.0 * law::kPi * (phW + (sym - 0.5) * 0.18 * std::sin(2.0 * law::kPi * phW)));
            else if (shape == OscShape::triangle)
                s = (phW < sym) ? (-1.0 + 2.0 * phW / sym) : (1.0 - 2.0 * (phW - sym) / (1.0 - sym));
            else if (shape == OscShape::saw)
                s = 2.0 * phW - 1.0;
            else if (shape == OscShape::pulse)
                s = (phW < sym) ? 1.0 : -1.0;
            else
                s = std::tanh((2.0 * phW - 1.0) * 0.8 + prev * (0.45 + 0.50 * fb) * 1.35);

            if (xmod == XModMode::ring)
                s = s * (1.0 - fm) + s * (modSig / (1.0 + 0.14 * std::abs(modSig))) * 1.12 * fm;
            else if (xmod == XModMode::dualFold)
                s = s * (1.0 + 0.6 * fm * modSig);
            prevFb2 = prevFb1;
            prevFb1 = fbNow;
            prev = s;
            const float x = px0 + static_cast<float>(p01) * pw;
            const float y = midY - static_cast<float>(std::clamp(s, -1.25, 1.25)) * ph * 0.40f;
            if (i > 0)
                canvas.segment(ox, oy, x, y, graph.px(2.0f), true);
            ox = x;
            oy = y;
        }
    };

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::modFine, "MOD FINE", kCentreX, kSubY, kSubW);
    p.value(ParamId::unisonDetune, "DETUNE", kCentreX + 166.0f, kSubY, kSubW);
    p.value(ParamId::noiseLevel, "NOISE BURST", kCentreX + 332.0f, kSubY, kSubW);

    p.valueAt(ParamId::oscSym, "SYMMETRY", 0, 0);
    p.valueAt(ParamId::modRatio, "MOD RATIO", 1, 0);
    p.valueAt(ParamId::fmIndex, "FM INDEX", 0, 1);
    p.valueAt(ParamId::fbAmount, "FEEDBACK", 1, 1);
    p.valueAt(ParamId::modLevel, "MOD MIX", 0, 2);
    p.valueAt(ParamId::subLevel, "SUB LEVEL", 1, 2);
    p.valueAt(ParamId::foldAmount, "FOLD DEPTH", 0, 3);
    p.valueAt(ParamId::overdrive, "OVERDRIVE", 1, 3);
    return page;
}

// ============================================================================
// 1. ADAA2 WAVEFOLDER & CdS VACTROL LOW-PASS GATE PAGE
// ============================================================================
std::unique_ptr<Page> foldLpgPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "WAVEFOLDER  ·  CdS VACTROL LPG",
                                       [&ctx] { return choiceText(ctx, ParamId::foldModel); });
    Page& p = *page;
    p.setRole("Antiderivative wavefolding, stage overdrive, and dual-exponential vactrol low-pass gate.");
    p.chooser(ParamId::foldModel, "FOLD MODEL");
    p.chooser(ParamId::lpgMode, "LPG MODE");
    p.tokens(ParamId::circuitRoute, "CIRCUIT ROUTE", 10.2f, 12.0f);

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle fh;
        fh.name = "Fold Depth · Fold Bias";
        fh.x = static_cast<int>(ParamId::foldAmount);
        fh.y = static_cast<int>(ParamId::foldSym);
        fh.place = [&ctx](bool played) {
            const float amt = played ? ctx.model.played(static_cast<int>(ParamId::foldAmount))
                                     : ctx.model.restParams()[ParamId::foldAmount];
            const float sym = played ? ctx.model.played(static_cast<int>(ParamId::foldSym))
                                     : ctx.model.restParams()[ParamId::foldSym];
            return visage::Point{std::clamp(amt, 0.0f, 1.0f), std::clamp(sym * 0.5f + 0.5f, 0.0f, 1.0f)};
        };
        fh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::foldAmount,
                          ctx.model.throughRoutes(ParamId::foldAmount, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::foldSym,
                          ctx.model.throughRoutes(ParamId::foldSym, std::clamp(u.y, 0.0f, 1.0f) * 2.0f - 1.0f));
        };
        g.addHandle(std::move(fh));
    }
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::foldModel));
        k.add(ctx.model.get(ParamId::foldAmount));
        k.add(ctx.model.get(ParamId::foldSym));
        k.add(ctx.model.get(ParamId::foldMix));
        k.add(ctx.model.get(ParamId::overdrive));
        k.add(ctx.model.get(ParamId::lpgDecay));
        k.add(ctx.model.get(ParamId::lpgDamp));
        k.add(ctx.model.get(ParamId::lpgStrike));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const auto fModel = static_cast<FoldModel>(played.choice(ParamId::foldModel));
        const double drive = law::foldDriveGain(played[ParamId::foldAmount]);
        const double bias = law::foldBiasOffset(played[ParamId::foldSym]);
        const double mix = played[ParamId::foldMix];
        const double od = played[ParamId::overdrive];
        const double decMs = played[ParamId::lpgDecay];
        const double damp = played[ParamId::lpgDamp];

        char cap[112];
        std::snprintf(cap, sizeof cap, "TRANSFER: %s (%.1fx)  ·  CdS DECAY %.0f MS  ·  TRAP %.0f%%",
                      upper(choices::foldModel[static_cast<std::size_t>(fModel)]).c_str(), drive, decMs, damp * 100.0);
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;
        const float midX = px0 + pw * 0.5f;
        hline(canvas, px0, midY, pw, graph.px(0.9f), t.inkA(0.08f));
        vline(canvas, midX, py0, ph, graph.px(0.9f), t.inkA(0.08f));

        // Left half: exact static ADAA2 Wavefolder Transfer Curve (Chartreuse)
        constexpr int kN = 96;
        float ox = 0.0f, oy = 0.0f;
        canvas.setColor(acidLight());
        for (int i = 0; i < kN; ++i) {
            const double u = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(kN - 1);
            const double folded = law::foldTransfer(fModel, u * drive + bias);
            const double blended = u * (1.0 - mix) + folded * mix;
            const double yOut = law::nordOverdrive(blended, od);
            const float x = px0 + (static_cast<float>(i) / static_cast<float>(kN - 1)) * (pw * 0.48f);
            const float y = midY - static_cast<float>(std::clamp(yOut, -1.25, 1.25)) * ph * 0.40f;
            if (i > 0)
                canvas.segment(ox, oy, x, y, graph.px(2.0f), true);
            ox = x;
            oy = y;
        }

        // Right half: Dual-Exponential CdS Photoresistor Conductance Recovery Curve (Cyan + Gold fast strike)
        const float rx0 = px0 + pw * 0.53f;
        const float rw = pw * 0.47f;
        const double decSec = std::clamp(decMs, 15.0, 2400.0) * 0.001;
        const double tauFast = std::max(0.010, decSec * (0.38 + 0.35 * (1.0 - damp)));
        const double tauSlow = std::max(0.055, decSec * (1.65 + 2.65 * damp));
        const double slowW = 0.22 + 0.28 * damp;
        const double spanSec = std::max(0.25, decSec * 3.0);

        canvas.setColor(cyanLight());
        for (int i = 0; i < kN; ++i) {
            const double frac = static_cast<double>(i) / static_cast<double>(kN - 1);
            const double sec = frac * spanSec;
            const double rise = 1.0 - std::exp(-sec / 0.003);
            const double gFast = rise * std::exp(-sec / tauFast);
            const double gSlow = rise * std::exp(-sec / tauSlow);
            const double gTot = (1.0 - slowW) * gFast + slowW * gSlow;
            const float x = rx0 + static_cast<float>(frac) * rw;
            const float y = py0 + ph * (0.92f - 0.84f * static_cast<float>(std::clamp(gTot, 0.0, 1.0)));
            if (i > 0)
                canvas.segment(ox, oy, x, y, graph.px(2.0f), true);
            ox = x;
            oy = y;
        }
    };

    constexpr float kSubW = 114.0f;
    constexpr float kSubPitch = 124.5f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::foldTone, "FOLD TILT", kCentreX, kSubY, kSubW);
    p.value(ParamId::foldMix, "FOLD MIX", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::overdrive, "OVERDRIVE", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::lpgEnvAmt, "LPG ENV", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);

    p.valueAt(ParamId::foldAmount, "FOLD DEPTH", 0, 0);
    p.valueAt(ParamId::foldSym, "FOLD BIAS", 1, 0);
    p.valueAt(ParamId::lpgCutoff, "VACTROL HZ", 0, 1);
    p.valueAt(ParamId::lpgStrike, "LED STRIKE", 1, 1);
    p.valueAt(ParamId::lpgDecay, "CdS DECAY", 0, 2);
    p.valueAt(ParamId::lpgRes, "LPG BLOOM", 1, 2);
    p.valueAt(ParamId::lpgDamp, "TRAP DAMP", 0, 3);
    p.valueAt(ParamId::velToLpg, "VEL -> LPG", 1, 3);
    return page;
}

// ============================================================================
// 2. DIODE-ACID & NORD BASS-COMPENSATED FILTER PAGE
// ============================================================================
std::unique_ptr<Page> acidPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ACID FILTER  ·  DIODE 18 & LADDER 24",
                                       [&ctx] { return choiceText(ctx, ParamId::acidModel); });
    Page& p = *page;
    p.setRole("Diode-acid ladder, bass-compensated 24 dB filter, and wow-capacitor accent.");
    p.chooser(ParamId::acidModel, "FILTER MODEL");
    p.chooser(ParamId::circuitRoute, "CIRCUIT ROUTE");
    p.leftValue(ParamId::acidMix, "FILTER MIX");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(34.0f, 24.0f, 10.0f, 18.0f);
    {
        Graph::Handle ah;
        ah.name = "Acid Cutoff · Res";
        ah.x = static_cast<int>(ParamId::acidCutoff);
        ah.y = static_cast<int>(ParamId::acidRes);
        ah.shown = [&ctx] { return static_cast<AcidModel>(choiceOf(ctx, ParamId::acidModel)) != AcidModel::bypass; };
        ah.place = [&ctx](bool played) {
            const float cut = played ? ctx.model.played(static_cast<int>(ParamId::acidCutoff))
                                     : ctx.model.restParams()[ParamId::acidCutoff];
            const float res = played ? ctx.model.played(static_cast<int>(ParamId::acidRes))
                                     : ctx.model.restParams()[ParamId::acidRes];
            return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
        };
        ah.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::acidCutoff,
                          ctx.model.throughRoutes(ParamId::acidCutoff, static_cast<double>(kFreqAxis.value(u.x))));
            ctx.model.set(ParamId::acidRes, ctx.model.throughRoutes(ParamId::acidRes, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(ah));
    }

    const auto traceAcid = std::make_shared<Trace>();
    const auto traceLpg = std::make_shared<Trace>();
    const auto traceBoth = std::make_shared<Trace>();
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::acidModel));
        k.add(ctx.model.get(ParamId::acidCutoff));
        k.add(ctx.model.get(ParamId::acidRes));
        k.add(ctx.model.get(ParamId::acidDrive));
        k.add(ctx.model.get(ParamId::acidMix));
        k.add(ctx.model.get(ParamId::lpgMode));
        k.add(ctx.model.get(ParamId::lpgCutoff));
        k.add(ctx.model.get(ParamId::lpgRes));
        k.add(ctx.model.get(ParamId::circuitRoute));
        return k.asFloat();
    };
    g.onPaint = [&ctx, traceAcid, traceLpg, traceBoth](visage::Canvas& canvas, Graph& graph) {
        const Params played = ctx.model.playedParams();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              upper(choiceText(ctx, ParamId::acidModel)) + "  ·  " +
                                  upper(choiceText(ctx, ParamId::circuitRoute)));

        constexpr int kN = 128;
        std::array<float, kN> dAcid{}, dLpg{}, dBoth{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(kFreqAxis.value(u));
            dAcid[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeAcidDb(played, hz)), kFloorDb, kCeilingDb);
            dLpg[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeLpgDb(played, hz)), kFloorDb, kCeilingDb);
            dBoth[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeCombinedDb(played, hz)), kFloorDb, kCeilingDb);
        }
        traceLpg->setTint(cyanLight());
        traceLpg->set(dLpg, kFloorDb, kCeilingDb);
        traceLpg->draw(canvas, graph, Look::light, 0.0f, 0.65f);

        traceAcid->setTint(acidLight());
        traceAcid->set(dAcid, kFloorDb, kCeilingDb);
        traceAcid->draw(canvas, graph, Look::light, 0.0f, 0.90f);

        traceBoth->set(dBoth, kFloorDb, kCeilingDb);
        traceBoth->draw(canvas, graph, Look::ink);
    };

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::acidKeytrack, "KEY TRACK", kCentreX, kSubY, kSubW);
    p.value(ParamId::velToAcid, "VEL -> ACID", kCentreX + 166.0f, kSubY, kSubW);
    p.value(ParamId::pitchPunch, "PITCH PUNCH", kCentreX + 332.0f, kSubY, kSubW);

    p.valueAt(ParamId::acidCutoff, "ACID CUTOFF", 0, 0);
    p.valueAt(ParamId::acidRes, "ACID RES", 1, 0);
    p.valueAt(ParamId::acidEnvAmt, "ACID ENV", 0, 1);
    p.valueAt(ParamId::acidAccent, "ACCENT", 1, 1);
    p.valueAt(ParamId::acidDrive, "DIODE DRIVE", 0, 2);
    p.valueAt(ParamId::acidMix, "FILTER MIX", 1, 2);
    p.valueAt(ParamId::lpgCutoff, "VACTROL HZ", 0, 3);
    p.valueAt(ParamId::lpgDecay, "CdS DECAY", 1, 3);
    return page;
}

// ============================================================================
// 3. 32-STEP POLYMETRIC PARAMETER-LOCK SEQUENCER & ARPEGGIATOR PAGE
// ============================================================================
class DeckSeqEditor final : public visage::Frame, public Live {
  public:
    explicit DeckSeqEditor(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~DeckSeqEditor() override {
        endDrag(true);
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override { layoutHeader(); }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& snap = ctx_.model.visuals();
        const std::uint64_t rev = ctx_.model.sequenceRevision();
        Key k;
        k.add(static_cast<float>(ctx_.seqPage));
        k.add(static_cast<float>(ctx_.seqEditLane));
        k.add(ctx_.model.get(ParamId::seqPitchLen));
        k.add(ctx_.model.get(ParamId::seqLockLen));
        k.add(static_cast<float>(snap.seqPitchStep));
        k.add(static_cast<float>(snap.seqLockStep));
        if (rev == 0) {
            const auto seq = ctx_.model.sequence();
            for (int i = 0; i < kSeqMaxSteps; ++i) {
                const auto& s = seq.steps[static_cast<std::size_t>(i)];
                k.add(s.active ? 1.0f : 0.0f);
                k.add(static_cast<float>(s.semi));
                k.add(s.accent ? 2.0f : 0.0f);
                k.add(s.slide ? 4.0f : 0.0f);
                k.add(static_cast<float>(s.ratchet));
                k.add(s.foldLock);
                k.add(s.cutoffLock);
                k.add(s.pingLock);
                k.add(static_cast<float>(s.prob));
            }
        }
        const float now = k.asFloat();
        if (now != drawnKey_ || rev != drawnRev_) {
            drawnKey_ = now;
            drawnRev_ = rev;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width();
        const float h = height();
        const float r = ctx_.px(6.0f);
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();
        const auto seq = ctx_.model.sequence();

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float topH = ctx_.px(26.0f);
        hline(canvas, 0.0f, topH, w, ctx_.px(1.0f), t.inkA(0.08f));

        layoutHeader();

        // 5 Lane tabs: NOTES, FOLD, CUT, PING, PROB (unlocks per-step generative probability!)
        static constexpr std::array<const char*, 5> kLanes{"NOTES", "FOLD", "CUT", "PING", "PROB"};
        for (int i = 0; i < 5; ++i) {
            const auto& lr = laneRects_[static_cast<std::size_t>(i)];
            const bool active = (ctx_.seqEditLane == i);
            const unsigned col = (i == 0) ? acidLight() : ((i == 3 || i == 4) ? goldLight() : cyanLight());
            canvas.setColor(active ? hba::ui::colour::withAlpha(col, 0.22f) : t.inkA(0.045f));
            canvas.roundedRectangle(lr.x, lr.y, lr.w, lr.h, ctx_.px(3.5f));
            canvas.setColor(active ? hba::ui::colour::withAlpha(col, 0.65f) : t.inkA(0.09f));
            canvas.roundedRectangleBorder(lr.x, lr.y, lr.w, lr.h, ctx_.px(3.5f), ctx_.px(0.8f));
            caps(canvas, ctx_, kLanes[static_cast<std::size_t>(i)], lr.x, ctx_.px(8.0f), ctx_.px(9.5f),
                 active ? 0.96f : 0.60f, 6.6f, visage::Font::kCenter, lr.w, active ? col : t.ink);
        }

        // Utility buttons on right: 1-16/17-32, < (rot L), > (rot R), ACID, EUCLID
        const std::array<const char*, 5> bLbl{ctx_.seqPage == 0 ? "1-16" : "17-32", "<", ">", "ACID", "EUCLID"};
        for (int i = 0; i < 5; ++i) {
            const auto& br = btnRects_[static_cast<std::size_t>(i)];
            canvas.setColor(t.inkA(0.06f));
            canvas.roundedRectangle(br.x, br.y, br.w, br.h, ctx_.px(3.5f));
            canvas.setColor(t.inkA(0.12f));
            canvas.roundedRectangleBorder(br.x, br.y, br.w, br.h, ctx_.px(3.5f), ctx_.px(0.8f));
            caps(canvas, ctx_, bLbl[static_cast<std::size_t>(i)], br.x, ctx_.px(8.0f), ctx_.px(9.5f), 0.78f, 6.6f,
                 visage::Font::kCenter, br.w, t.ink);
        }

        // 16 step bars for active edit lane
        const int pitchLen = std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::seqPitchLen))), 1, 32);
        const int lockLen = std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::seqLockLen))), 1, 32);
        const float gx = ctx_.px(8.0f);
        const float gy = topH + ctx_.px(8.0f);
        const float gw = w - ctx_.px(16.0f);
        const float gh = h - topH - ctx_.px(16.0f);
        const float gap = ctx_.px(3.0f);
        const float cw = (gw - 15.0f * gap) / 16.0f;
        const int baseIdx = ctx_.seqPage * 16;

        const float barBot = gy + gh - ctx_.px(16.0f);
        const float barTop = gy + ctx_.px(6.0f);
        const float barH = std::max(8.0f, barBot - barTop);
        const float cyMid = barTop + barH * 0.5f;

        if (ctx_.seqEditLane == 1 || ctx_.seqEditLane == 2)
            hline(canvas, gx, cyMid, gw, ctx_.px(0.85f), t.inkA(0.14f));

        for (int i = 0; i < 16; ++i) {
            const int stepIdx = baseIdx + i;
            const auto& st = seq.steps[static_cast<std::size_t>(stepIdx)];
            const float cx = gx + static_cast<float>(i) * (cw + gap);
            const bool inLen =
                (ctx_.seqEditLane == 0 || ctx_.seqEditLane == 4) ? (stepIdx < pitchLen) : (stepIdx < lockLen);
            const bool isHead = (ctx_.seqEditLane == 0 || ctx_.seqEditLane == 4) ? (snap.seqPitchStep == stepIdx)
                                                                                 : (snap.seqLockStep == stepIdx);

            canvas.setColor(inLen ? ((i % 4 == 0) ? t.inkA(0.055f) : t.inkA(0.03f)) : t.inkA(0.012f));
            canvas.roundedRectangle(cx, gy, cw, gh, ctx_.px(3.0f));

            if (ctx_.seqEditLane == 0) {
                const float norm = std::clamp((static_cast<float>(st.semi) + 24.0f) / 48.0f, 0.08f, 1.0f);
                const float bh = barH * norm;
                if (st.active && inLen) {
                    const unsigned col = st.accent ? goldLight() : acidLight();
                    canvas.setColor(hba::ui::colour::withAlpha(col, isHead ? 0.96f : 0.72f));
                    canvas.roundedRectangle(cx + ctx_.px(3.0f), barBot - bh, cw - ctx_.px(6.0f), bh, ctx_.px(2.0f));
                }
                char b[8];
                std::snprintf(b, sizeof b, "%+d", static_cast<int>(st.semi));
                tabular(canvas, ctx_, st.active ? (st.semi == 0 ? "R" : b) : "-", cx, gy + gh - ctx_.px(12.0f),
                        ctx_.px(10.0f), 7.6f, st.active && inLen ? 0.88f : 0.35f, Weight::regular,
                        visage::Font::kCenter, cw);
            } else if (ctx_.seqEditLane == 1 || ctx_.seqEditLane == 2) {
                const float val = (ctx_.seqEditLane == 1) ? st.foldLock : st.cutoffLock;
                const float halfH = barH * 0.48f;
                const float bh = std::abs(val) * halfH;
                const unsigned col = (ctx_.seqEditLane == 1) ? acidLight() : cyanLight();
                if (bh > 1.0f && inLen) {
                    canvas.setColor(hba::ui::colour::withAlpha(col, isHead ? 0.96f : 0.78f));
                    const float topY = (val >= 0.0f) ? (cyMid - bh) : cyMid;
                    canvas.roundedRectangle(cx + ctx_.px(3.0f), topY, cw - ctx_.px(6.0f), bh, ctx_.px(2.0f));
                }
                char b[8];
                std::snprintf(b, sizeof b, "%+.0f", static_cast<double>(val * 100.0f));
                tabular(canvas, ctx_, b, cx, gy + gh - ctx_.px(12.0f), ctx_.px(10.0f), 7.2f, inLen ? 0.76f : 0.30f,
                        Weight::regular, visage::Font::kCenter, cw);
            } else if (ctx_.seqEditLane == 3) {
                const float bh = barH * std::clamp(st.pingLock, 0.0f, 1.0f);
                if (bh > 1.0f && inLen) {
                    canvas.setColor(hba::ui::colour::withAlpha(goldLight(), isHead ? 0.96f : 0.78f));
                    canvas.roundedRectangle(cx + ctx_.px(3.0f), barBot - bh, cw - ctx_.px(6.0f), bh, ctx_.px(2.0f));
                }
                char b[8];
                std::snprintf(b, sizeof b, "%.0f", static_cast<double>(st.pingLock * 100.0f));
                tabular(canvas, ctx_, b, cx, gy + gh - ctx_.px(12.0f), ctx_.px(10.0f), 7.2f, inLen ? 0.76f : 0.30f,
                        Weight::regular, visage::Font::kCenter, cw);
            } else {
                const float prob01 = std::clamp(static_cast<float>(st.prob) * 0.01f, 0.0f, 1.0f);
                const float bh = barH * prob01;
                if (bh > 1.0f && inLen && st.active) {
                    canvas.setColor(hba::ui::colour::withAlpha(goldLight(), isHead ? 0.96f : 0.72f));
                    canvas.roundedRectangle(cx + ctx_.px(3.0f), barBot - bh, cw - ctx_.px(6.0f), bh, ctx_.px(2.0f));
                }
                char b[8];
                std::snprintf(b, sizeof b, "%d", static_cast<int>(st.prob));
                tabular(canvas, ctx_, st.active ? b : "-", cx, gy + gh - ctx_.px(12.0f), ctx_.px(10.0f), 7.2f,
                        st.active && inLen ? 0.80f : 0.30f, Weight::regular, visage::Font::kCenter, cw);
            }

            if (isHead) {
                canvas.setColor(ctx_.seqEditLane == 0 ? acidLight() : cyanLight());
                canvas.roundedRectangleBorder(cx, gy, cw, gh, ctx_.px(3.0f), ctx_.px(1.2f));
            }
        }

        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        if (e.position.y >= ctx_.px(30.0f)) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::seqLockDepth),
                          "Drag steps to paint notes, locks, or probability; Shift-drag snaps notes to minor scale; "
                          "right-drag clears.");
        } else {
            ctx_.leaveTip(*this);
        }
    }

    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        if (dragging_)
            return;
        if (!e.isLeftButton() && !e.isRightButton())
            return;
        layoutHeader();
        if (e.isLeftButton()) {
            for (int i = 0; i < 5; ++i) {
                const auto& r = laneRects_[static_cast<std::size_t>(i)];
                if (e.position.x >= r.x && e.position.x <= r.x + r.w && e.position.y >= r.y &&
                    e.position.y <= r.y + r.h) {
                    ctx_.seqEditLane = i;
                    redraw();
                    return;
                }
            }
            for (int i = 0; i < 5; ++i) {
                const auto& r = btnRects_[static_cast<std::size_t>(i)];
                if (e.position.x >= r.x && e.position.x <= r.x + r.w && e.position.y >= r.y &&
                    e.position.y <= r.y + r.h) {
                    if (i == 0) {
                        ctx_.seqPage = 1 - ctx_.seqPage;
                    } else if (i == 1) {
                        rotatePattern(-1);
                    } else if (i == 2) {
                        rotatePattern(+1);
                    } else if (i == 3) {
                        generateAcidPattern();
                    } else {
                        generateEuclidPattern();
                    }
                    redraw();
                    return;
                }
            }
        }

        const int step = stepAt(e.position.x, e.position.y);
        if (step < 0)
            return;
        dragging_ = true;
        dragReset_ = e.isRightButton();
        dragStartSeq_ = ctx_.model.sequence();
        ctx_.model.beginSeqEdit();
        paintAt(e.position.x, e.position.y, dragReset_, e.isShiftDown());
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            paintAt(e.position.x, e.position.y, dragReset_, e.isShiftDown());
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        const bool matchBtn = dragReset_ ? e.isRightButton() : e.isLeftButton();
        if (!matchBtn && !e.isCancelled())
            return;
        endDrag(e.isCancelled());
    }

  private:
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    void layoutHeader() {
        const std::array<float, 5> lW{46.0f, 44.0f, 38.0f, 42.0f, 44.0f};
        const float lh = ctx_.px(18.0f);
        float lx = ctx_.px(6.0f);
        for (int i = 0; i < 5; ++i) {
            const float lw = ctx_.px(lW[static_cast<std::size_t>(i)]);
            laneRects_[static_cast<std::size_t>(i)] = {lx, ctx_.px(4.0f), lw, lh};
            lx += lw + ctx_.px(3.0f);
        }
        const std::array<float, 5> bW{38.0f, 20.0f, 20.0f, 42.0f, 48.0f};
        float rx = width() - ctx_.px(6.0f);
        for (int i = 4; i >= 0; --i) {
            const float bw = ctx_.px(bW[static_cast<std::size_t>(i)]);
            rx -= bw;
            btnRects_[static_cast<std::size_t>(i)] = {rx, ctx_.px(4.0f), bw, lh};
            rx -= ctx_.px(3.0f);
        }
    }

    static int quantizeMinorScale(int semi) {
        static constexpr std::array<int, 7> kMinor{0, 2, 3, 5, 7, 8, 10};
        const int oct = (semi >= 0) ? (semi / 12) : ((semi - 11) / 12);
        const int pc = ((semi % 12) + 12) % 12;
        int best = kMinor[0];
        int bestD = std::abs(pc - best);
        for (int k : kMinor) {
            if (const int d = std::abs(pc - k); d < bestD) {
                bestD = d;
                best = k;
            }
        }
        return std::clamp(oct * 12 + best, -24, 24);
    }

    int stepAtX(float px) const {
        const float gx = ctx_.px(8.0f);
        const float gw = width() - ctx_.px(16.0f);
        const float u = (px - gx) / std::max(1.0f, gw);
        if (u < 0.0f || u >= 1.0f)
            return -1;
        return ctx_.seqPage * 16 + std::clamp(static_cast<int>(u * 16.0f), 0, 15);
    }

    int stepAt(float px, float py) const {
        if (py < ctx_.px(30.0f))
            return -1;
        return stepAtX(px);
    }

    void paintAt(float px, float py, bool resetVal, bool snapScale) {
        const int step = stepAtX(px);
        if (step < 0)
            return;
        const float topH = ctx_.px(26.0f);
        const float gy = topH + ctx_.px(8.0f);
        const float gh = height() - topH - ctx_.px(16.0f);
        const float barTop = gy + ctx_.px(6.0f);
        const float barBot = gy + gh - ctx_.px(16.0f);
        const float v01 = std::clamp(1.0f - (py - barTop) / std::max(1.0f, barBot - barTop), 0.0f, 1.0f);

        auto seq = ctx_.model.sequence();
        auto& st = seq.steps[static_cast<std::size_t>(step)];
        if (ctx_.seqEditLane == 0) {
            if (resetVal) {
                st.active = false;
            } else {
                st.active = true;
                int semi = std::clamp(static_cast<int>(std::lround(v01 * 48.0f - 24.0f)), -24, 24);
                if (snapScale)
                    semi = quantizeMinorScale(semi);
                st.semi = static_cast<std::int8_t>(semi);
            }
        } else if (ctx_.seqEditLane == 1) {
            st.foldLock = resetVal ? 0.0f : (v01 * 2.0f - 1.0f);
        } else if (ctx_.seqEditLane == 2) {
            st.cutoffLock = resetVal ? 0.0f : (v01 * 2.0f - 1.0f);
        } else if (ctx_.seqEditLane == 3) {
            st.pingLock = resetVal ? 0.0f : v01;
        } else {
            st.prob = resetVal
                          ? static_cast<std::uint8_t>(100)
                          : static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(v01 * 100.0f)), 0, 100));
        }
        ctx_.model.setSequence(seq);
        redraw();
    }

    void rotatePattern(int dir) {
        ctx_.model.beginSeqEdit();
        SeqPattern cur = ctx_.model.sequence();
        SeqPattern rot = cur;
        const int pitchLen = std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::seqPitchLen))), 1, 32);
        const int lockLen = std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::seqLockLen))), 1, 32);
        const bool isPitchLane = (ctx_.seqEditLane == 0 || ctx_.seqEditLane == 4);
        const int len = isPitchLane ? pitchLen : lockLen;
        for (int i = 0; i < len; ++i) {
            const int src = ((i - dir) % len + len) % len;
            const auto& s = cur.steps[static_cast<std::size_t>(src)];
            auto& d = rot.steps[static_cast<std::size_t>(i)];
            if (isPitchLane) {
                d.active = s.active;
                d.semi = s.semi;
                d.accent = s.accent;
                d.slide = s.slide;
                d.ratchet = s.ratchet;
                d.prob = s.prob;
            } else {
                d.foldLock = s.foldLock;
                d.cutoffLock = s.cutoffLock;
                d.pingLock = s.pingLock;
            }
        }
        ctx_.model.setSequence(rot);
        ctx_.model.endSeqEdit();
    }

    void generateAcidPattern() {
        ctx_.model.beginSeqEdit();
        SeqPattern p = defaultSeqPattern();
        rngState_ = rngState_ * 1664525u + 1013904223u;
        constexpr std::array<int, 7> kScale{0, 0, 3, 5, 7, 10, 12};
        for (int i = 0; i < 32; ++i) {
            rngState_ = rngState_ * 1664525u + 1013904223u;
            auto& st = p.steps[static_cast<std::size_t>(i)];
            st.active = ((rngState_ >> 24u) % 100u) < 76u || (i % 4 == 0);
            st.semi = static_cast<std::int8_t>(kScale[(rngState_ >> 16u) % kScale.size()] +
                                               (((rngState_ >> 8u) % 5u == 0u) ? 12 : 0));
            st.accent = ((rngState_ >> 12u) % 4u == 0u);
            st.slide = ((rngState_ >> 20u) % 5u == 0u);
            st.ratchet = ((rngState_ >> 28u) % 9u == 0u) ? 2 : 1;
            st.foldLock = static_cast<float>(static_cast<int>((rngState_ >> 4u) % 160u) - 80) * 0.01f;
            st.cutoffLock = static_cast<float>(static_cast<int>((rngState_ >> 10u) % 140u) - 70) * 0.01f;
            st.pingLock = st.accent ? 0.72f : 0.18f;
        }
        ctx_.model.setSequence(p);
        ctx_.model.endSeqEdit();
    }

    void generateEuclidPattern() {
        ctx_.model.beginSeqEdit();
        SeqPattern p = ctx_.model.sequence();
        // Cycle through distinct polymetric Euclidean distributions & rotations on repeated clicks!
        static constexpr std::array<int, 5> kPulses{11, 9, 13, 7, 10};
        static constexpr std::array<std::array<int, 7>, 4> kCells{{
            {0, 7, 3, 12, 10, 5, 0},
            {0, 0, 10, 7, 3, 12, 5},
            {0, 5, 7, 12, 15, 7, 3},
            {-12, 0, 7, 0, 10, 12, 3},
        }};
        const int idx = euclidStep_++;
        const int pulses = kPulses[static_cast<std::size_t>(idx % static_cast<int>(kPulses.size()))];
        const int rot = (idx * 3) % 16;
        const auto& notes = kCells[static_cast<std::size_t>(idx % static_cast<int>(kCells.size()))];
        for (int i = 0; i < 32; ++i) {
            auto& st = p.steps[static_cast<std::size_t>(i)];
            const int r = (i + rot) % 16;
            st.active = ((r * pulses) % 16) < pulses;
            st.semi = static_cast<std::int8_t>(notes[static_cast<std::size_t>((i + idx) % 7)]);
            st.accent = ((i + idx) % 5 == 0);
            st.slide = ((i + idx) % 7 == 3);
            st.ratchet = ((i + rot) % 16 == 14) ? 2 : 1;
            st.foldLock = std::sin(static_cast<float>(i + idx) * 0.9f) * 0.65f;
            st.cutoffLock = std::cos(static_cast<float>(i + idx) * 0.7f) * 0.55f;
            st.pingLock = st.accent ? 0.65f : 0.12f;
        }
        ctx_.model.setSequence(p);
        ctx_.model.endSeqEdit();
    }

    void endDrag(bool cancelled) {
        if (dragging_) {
            dragging_ = false;
            if (cancelled)
                ctx_.model.setSequence(dragStartSeq_);
            ctx_.model.endSeqEdit();
        }
    }

    Context& ctx_;
    std::array<Rect, 5> laneRects_{};
    std::array<Rect, 5> btnRects_{};
    bool dragging_ = false;
    bool dragReset_ = false;
    SeqPattern dragStartSeq_{};
    int euclidStep_ = 0;
    std::uint32_t rngState_ = 0x51A7C3E9u;
    std::uint64_t drawnRev_ = 0;
    float drawnKey_ = -1.0f;
};

std::unique_ptr<Page> seqPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SEQUENCER  ·  32-STEP POLYMETRIC & ARP",
                                       [&ctx] { return choiceText(ctx, ParamId::seqMode); });
    Page& p = *page;
    p.setRole("Thirty-two-step polymetric parameter-lock sequencer and seven-pattern arpeggiator.");
    p.chooser(ParamId::seqMode, "SEQ MODE");
    p.chooser(ParamId::arpPattern, "ARP PATTERN");
    p.tokens(ParamId::arpOctaves, "ARP OCTAVES", 10.5f, 12.0f);
    p.toggle(ParamId::seqLatch, "Latch Held Notes");

    auto& editor = p.own<DeckSeqEditor>(ctx);
    p.place(editor, kCentreX, kPlotTop, kCentreW, 184.0f);

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::seqPitchLen, "PITCH STEPS", kCentreX, kSubY, kSubW);
    p.value(ParamId::seqLockLen, "LOCK STEPS", kCentreX + 166.0f, kSubY, kSubW);
    p.value(ParamId::seqTranspose, "TRANSPOSE", kCentreX + 332.0f, kSubY, kSubW);

    p.valueAt(ParamId::seqRate, "STEP RATE", 0, 0);
    p.valueAt(ParamId::seqSwing, "SWING", 1, 0);
    p.valueAt(ParamId::seqGate, "STEP GATE", 0, 1);
    p.valueAt(ParamId::seqSlideTime, "SLIDE TIME", 1, 1);
    p.valueAt(ParamId::seqLockDepth, "LOCK DEPTH", 0, 2);
    p.valueAt(ParamId::acidAccent, "ACCENT", 1, 2);
    p.valueAt(ParamId::lpgStrike, "LED STRIKE", 0, 3);
    p.valueAt(ParamId::foldAmount, "FOLD DEPTH", 1, 3);
    return page;
}

// ============================================================================
// 4. ENVELOPES & STANDARD STUDIO VOICING PAGE
// ============================================================================
std::unique_ptr<Page> voicingPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "VOICING  ·  ENVELOPES & POLYPHONY",
                                       [&ctx] { return choiceText(ctx, ParamId::voiceMode); });
    Page& p = *page;
    hba::kit::voicingColumn(p, voicing());

    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& modGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::modAttack, ParamId::modDecay, ParamId::modSustain,
                                               ParamId::modRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.place(ampGraph, kCentreX, 26.0f, 238.0f, 114.0f);
    p.place(modGraph, kCentreX + 250.0f, 26.0f, 238.0f, 114.0f);

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 162.0f, 326.0f, 102.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    auto& uniTokens = p.own<hba::kit::TokenRow>(ctx, ParamId::unisonVoices, 11.0f, 12.0f);
    p.place(uniTokens, kCentreX + 338.0f, 186.0f, 150.0f, 34.0f);

    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "AMP ENVELOPE", p.px(kCentreX), p.px(11.0f), p.px(11.0f), 0.78f, 8.0f, visage::Font::kLeft,
             0.0f, acidLight());
        caps(canvas, ctx, "MOD / ACID ENVELOPE", p.px(kCentreX + 250.0f), p.px(11.0f), p.px(11.0f), 0.78f, 8.0f,
             visage::Font::kLeft, 0.0f, cyanLight());
        caps(canvas, ctx, "UNISON VOICES", p.px(kCentreX + 338.0f), p.px(166.0f), p.px(11.0f), 0.56f, 8.0f);
    };

    p.valueAt(ParamId::ampAttack, "AMP ATTACK", 0, 0);
    p.valueAt(ParamId::ampDecay, "AMP DECAY", 1, 0);
    p.valueAt(ParamId::ampSustain, "AMP SUSTAIN", 0, 1);
    p.valueAt(ParamId::ampRelease, "AMP RELEASE", 1, 1);
    p.valueAt(ParamId::modAttack, "MOD ATTACK", 0, 2);
    p.valueAt(ParamId::modDecay, "MOD DECAY", 1, 2);
    p.valueAt(ParamId::modSustain, "MOD SUSTAIN", 0, 3);
    p.valueAt(ParamId::modRelease, "MOD RELEASE", 1, 3);
    return page;
}

// ============================================================================
// 5. SPACE & DRIVE PAGE (Dimension Chorus, Ping-Pong Delay, Dark Chamber & Master)
// ============================================================================
std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  ·  DIMENSION, ECHO & CHAMBER",
                                       [&ctx] { return choiceText(ctx, ParamId::delayTime); });
    Page& p = *page;
    p.setRole("Bucket-brigade dimension chorus, ping-pong echo, dark chamber, sub mono lock, and limiter.");
    p.chooser(ParamId::delayTime, "DELAY TIME");
    p.toggle(ParamId::delayPingPong, "Ping-Pong Echo");
    p.toggle(ParamId::subMonoLock, "Sub Mono Lock (<120 Hz)");
    p.toggle(ParamId::limit, "Output Peak Limiter");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle sh;
        sh.name = "Delay Feedback · Dark Space";
        sh.x = static_cast<int>(ParamId::delayFb);
        sh.y = static_cast<int>(ParamId::spaceMix);
        sh.place = [&ctx](bool played) {
            const float fb = played ? ctx.model.played(static_cast<int>(ParamId::delayFb))
                                    : ctx.model.restParams()[ParamId::delayFb];
            const float sp = played ? ctx.model.played(static_cast<int>(ParamId::spaceMix))
                                    : ctx.model.restParams()[ParamId::spaceMix];
            return visage::Point{std::clamp(fb / 0.92f, 0.0f, 1.0f), std::clamp(sp, 0.0f, 1.0f)};
        };
        sh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::delayFb,
                          ctx.model.throughRoutes(ParamId::delayFb, std::clamp(u.x * 0.92f, 0.0f, 0.92f)));
            ctx.model.set(ParamId::spaceMix, ctx.model.throughRoutes(ParamId::spaceMix, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(sh));
    }
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::chorusMix));
        k.add(ctx.model.get(ParamId::delayMix));
        k.add(ctx.model.get(ParamId::delayFb));
        k.add(ctx.model.get(ParamId::delayTime));
        k.add(ctx.model.get(ParamId::delayPingPong));
        k.add(ctx.model.get(ParamId::spaceMix));
        k.add(ctx.model.get(ParamId::spaceDecay));
        k.add(ctx.model.get(ParamId::stereoWidth));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const float ch = played[ParamId::chorusMix];
        const float dMix = played[ParamId::delayMix];
        const float dFb = played[ParamId::delayFb];
        const float sp = played[ParamId::spaceMix];
        const float spDec = played[ParamId::spaceDecay];
        const bool pp = played.on(ParamId::delayPingPong);

        char cap[112];
        std::snprintf(cap, sizeof cap, "DIM %.0f%%  ·  ECHO %.0f%% (%s)  ·  SPACE %.0f%%",
                      static_cast<double>(ch * 100.0f), static_cast<double>(dMix * 100.0f), pp ? "PING-PONG" : "STEREO",
                      static_cast<double>(sp * 100.0f));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;
        hline(canvas, px0, midY, pw, graph.px(0.9f), t.inkA(0.10f));

        // 12 Stereo Ping-Pong Delay Tap Pins (L up in Chartreuse, R down in Cyan) + Dark Chamber Cloud!
        float amp = 0.25f + 0.72f * dMix;
        for (int i = 0; i < 12; ++i) {
            const float u = 0.05f + 0.90f * (static_cast<float>(i) / 11.0f);
            const float x = px0 + u * pw;
            const float tapH = ph * 0.42f * amp;
            const bool rightTap = pp && ((i & 1) == 1);
            const unsigned col = rightTap ? cyanLight() : acidLight();
            if (sp > 0.02f) {
                const float haloW = graph.px(10.0f + 16.0f * spDec);
                const float haloH = ph * 0.38f * sp * std::pow(0.45f + 0.52f * spDec, static_cast<float>(i) * 0.4f);
                canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.14f));
                canvas.roundedRectangle(x - haloW * 0.5f, midY - haloH, haloW, haloH * 2.0f, graph.px(3.0f));
            }
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.45f + 0.50f * dMix));
            if (rightTap)
                canvas.roundedRectangle(x - graph.px(1.8f), midY, graph.px(3.6f), tapH, graph.px(1.5f));
            else
                canvas.roundedRectangle(x - graph.px(1.8f), midY - tapH, graph.px(3.6f), tapH, graph.px(1.5f));
            amp *= std::clamp(dFb, 0.15f, 0.92f);
        }
    };

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::delayFreeMs, "DELAY FREE", kCentreX, kSubY, kSubW);
    p.value(ParamId::ceiling, "CEILING", kCentreX + 166.0f, kSubY, kSubW);
    auto& tp = p.own<hba::kit::Toggle>(ctx, ParamId::touchPlay, "Touch Play");
    p.place(tp, kCentreX + 332.0f, kSubY + 12.0f, kSubW, 24.0f);

    p.valueAt(ParamId::chorusMix, "DIMENSION", 0, 0);
    p.valueAt(ParamId::delayMix, "DELAY MIX", 1, 0);
    p.valueAt(ParamId::delayFb, "DELAY FB", 0, 1);
    p.valueAt(ParamId::spaceMix, "DARK SPACE", 1, 1);
    p.valueAt(ParamId::spaceDecay, "SPACE DECAY", 0, 2);
    p.valueAt(ParamId::stereoWidth, "WIDTH", 1, 2);
    p.valueAt(ParamId::motion, "MOTION", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string heading = "MOTION  ·  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, heading, [&ctx, field] { return choiceText(ctx, field(ModField::shape)); });
    Page& p = *page;
    p.setTabs(
        {"M1", "M2", "M3", "M4", "MATRIX"}, [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); });
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (kLeftW - 16.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };

    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(ModField::rate));
    values.hz = static_cast<int>(field(ModField::hz));
    values.feel = static_cast<int>(field(ModField::feel));
    values.speed = static_cast<int>(field(ModField::speed));
    values.phase = static_cast<int>(field(ModField::phase));
    values.swing = static_cast<int>(field(ModField::swing));
    values.sustain = static_cast<int>(field(ModField::sustain));
    values.depth = static_cast<int>(field(ModField::depth));
    hba::kit::addMotionValues(p, mod, values);
    hba::kit::addMotion(p, mod);
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  ·  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setTabs(
        {"M1", "M2", "M3", "M4", "MATRIX"}, [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); });
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(oscPage(ctx));
        addPage(foldLpgPage(ctx));
        addPage(acidPage(ctx));
        addPage(seqPage(ctx));
        addPage(voicingPage(ctx));
        addPage(spacePage(ctx));
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
        addPage(matrixPage(ctx));
        addPage(hba::kit::makeResponsesPage(ctx));
        addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const override {
        switch (context_.focus) {
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pageCount() - 1;
        default:
            return static_cast<std::size_t>(context_.focus);
        }
    }
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace vr::ui
