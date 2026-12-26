// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Vitrelith Deck: 6 precision station pages (Exciter, Resonator, Body & Formant, Space, Voicing, Morph & Gestures),
// plus 4 shared Motion curve modulators, 48-slot via-scaled Matrix, Route Responses, and Preset Library.
#include "panels.h"

#include "vt/formant_law.h"
#include "vt/resonator_law.h"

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

namespace vt::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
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
// 1. EXCITER PAGE (Hybrid Physical Impulse / Bow / Blow + VPM + Sub Anchor)
// ============================================================================
std::unique_ptr<Page> exciterPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "EXCITER  ·  HYBRID & VPM", [&ctx] { return choiceText(ctx, ParamId::excModel); });
    Page& p = *page;
    p.setRole("Physical strike, bow, breath, formant noise, VPM carrier, and pitch-locked sub.");
    p.chooser(ParamId::excModel, "EXCITER MODEL");
    p.chooser(ParamId::vpmMode, "VPM MODE");
    p.toggle(ParamId::vpmRatioLock, "Harmonic VPM Ratio Lock");
    p.tokens(ParamId::subOctave, "SUB OCTAVE", 11.0f, 12.0f);

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Strike Pos · Force";
        h.x = static_cast<int>(ParamId::excPos);
        h.y = static_cast<int>(ParamId::excForce);
        h.place = [&ctx](bool played) {
            const float pos =
                played ? ctx.model.played(static_cast<int>(ParamId::excPos)) : ctx.model.restParams()[ParamId::excPos];
            const float frc = played ? ctx.model.played(static_cast<int>(ParamId::excForce))
                                     : ctx.model.restParams()[ParamId::excForce];
            return visage::Point{std::clamp((pos - 0.05f) / 0.90f, 0.0f, 1.0f), std::clamp(frc, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::excPos,
                          ctx.model.throughRoutes(ParamId::excPos, lerp(0.05f, 0.95f, std::clamp(u.x, 0.0f, 1.0f))));
            ctx.model.set(ParamId::excForce, ctx.model.throughRoutes(ParamId::excForce, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h));
    }
    {
        Graph::Handle vh;
        vh.name = "VPM Index · Fold";
        vh.x = static_cast<int>(ParamId::vpmIndex);
        vh.y = static_cast<int>(ParamId::vpmShape);
        vh.place = [&ctx](bool played) {
            const float idx = played ? ctx.model.played(static_cast<int>(ParamId::vpmIndex))
                                     : ctx.model.restParams()[ParamId::vpmIndex];
            const float shp = played ? ctx.model.played(static_cast<int>(ParamId::vpmShape))
                                     : ctx.model.restParams()[ParamId::vpmShape];
            return visage::Point{std::clamp(idx, 0.0f, 1.0f), std::clamp(shp, 0.0f, 1.0f)};
        };
        vh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::vpmIndex, ctx.model.throughRoutes(ParamId::vpmIndex, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::vpmShape, ctx.model.throughRoutes(ParamId::vpmShape, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(vh));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::excModel));
        k.add(ctx.model.get(ParamId::excPos));
        k.add(ctx.model.get(ParamId::excForce));
        k.add(ctx.model.get(ParamId::excHardness));
        k.add(ctx.model.get(ParamId::excNoiseAmt));
        k.add(ctx.model.get(ParamId::vpmMode));
        k.add(ctx.model.get(ParamId::vpmRatio));
        k.add(ctx.model.get(ParamId::vpmIndex));
        k.add(ctx.model.get(ParamId::vpmFeedback));
        k.add(ctx.model.get(ParamId::vpmShape));
        k.add(ctx.model.get(ParamId::vpmRatioLock));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const float mSweep =
            std::clamp(played[ParamId::morph], 0.0f, 1.0f) * std::clamp(played[ParamId::morphDepth], 0.0f, 1.0f);
        const float pos = std::clamp(played[ParamId::excPos] + 0.18f * mSweep, 0.05f, 0.95f);
        const float frc = std::clamp(played[ParamId::excForce] + 0.14f * mSweep, 0.0f, 1.0f);
        const float idx = std::clamp(played[ParamId::vpmIndex] + 0.24f * mSweep, 0.0f, 1.0f);
        const float shp = std::clamp(played[ParamId::vpmShape] + 0.20f * mSweep, 0.0f, 1.0f);
        const float fb = std::clamp(played[ParamId::vpmFeedback] + 0.16f * mSweep, 0.0f, 1.0f);
        const auto vpmMode = static_cast<VpmMode>(played.choice(ParamId::vpmMode));
        const double mult =
            vpmFreqMultiplier(played[ParamId::vpmRatio], played[ParamId::vpmFine], played.on(ParamId::vpmRatioLock));

        char cap[112];
        std::snprintf(cap, sizeof cap, "POS %.0f%%  ·  VPM %.2fx  ·  INDEX %.0f%%  ·  FOLD %.0f%%",
                      static_cast<double>(pos * 100.0f), mult, static_cast<double>(idx * 100.0f),
                      static_cast<double>(shp * 100.0f));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;
        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.08f));

        // Draw Strike-Position comb envelope (Teal) and exact 4-mode VPM carrier waveform (Cerise)
        constexpr int kN = 128;
        float ox = 0.0f, oy = 0.0f;
        canvas.setColor(hba::ui::colour::withAlpha(tealLight(), 0.55f));
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const float combEnv =
                std::abs(std::sin(static_cast<float>(kPi) * (1.0f + 5.0f * u) * pos)) * (0.3f + 0.7f * frc);
            const float x = px0 + u * pw;
            const float y = py0 + ph * (0.88f - 0.74f * combEnv);
            if (i > 0)
                canvas.segment(ox, oy, x, y, graph.px(1.35f), true);
            ox = x;
            oy = y;
        }

        double fb1 = 0.0, fb2 = 0.0;
        const double visMult = std::clamp(mult, 0.25, 9.0);
        canvas.setColor(ceriseLight());
        for (int i = 0; i < kN; ++i) {
            const double p01 = static_cast<double>(i) / static_cast<double>(kN - 1);
            const double modP = (p01 * visMult) - std::floor(p01 * visMult);
            const double s = evalVpmSample(vpmMode, p01, modP, idx, fb, shp, 0.5 * (fb1 + fb2));
            fb2 = fb1;
            fb1 = s;
            const float x = px0 + static_cast<float>(p01) * pw;
            const float y = midY - static_cast<float>(std::clamp(s, -1.25, 1.25)) * ph * 0.38f;
            if (i > 0)
                canvas.segment(ox, oy, x, y, graph.px(2.0f), true);
            ox = x;
            oy = y;
        }
    };

    // 5 clean sub-tapes beneath graph so every Exciter detail parameter is typable & modulatable!
    constexpr float kSubW = 91.0f;
    constexpr float kSubPitch = 99.2f;
    constexpr float kSubY = 214.0f;
    p.value(ParamId::excBurstMs, "BURST", kCentreX, kSubY, kSubW);
    p.value(ParamId::excNoiseFreq, "NOISE HZ", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::excNoiseSkirt, "N SKIRT", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::vpmFeedback, "VPM FB", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::vpmDirect, "VPM DIR", kCentreX + 4.0f * kSubPitch, kSubY, kSubW);

    p.valueAt(ParamId::excForce, "FORCE", 0, 0);
    p.valueAt(ParamId::excPos, "STRIKE POS", 1, 0);
    p.valueAt(ParamId::excHardness, "HARDNESS", 0, 1);
    p.valueAt(ParamId::excNoiseAmt, "AIR NOISE", 1, 1);
    p.valueAt(ParamId::vpmRatio, "VPM RATIO", 0, 2);
    p.valueAt(ParamId::vpmIndex, "VPM INDEX", 1, 2);
    p.valueAt(ParamId::vpmToRes, "VPM -> BODY", 0, 3);
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 1, 3);
    return page;
}

// ============================================================================
// 2. RESONATOR PAGE (Dispersive Nonlinear Waveguide & Bidirectional Coupling)
// ============================================================================
std::unique_ptr<Page> resonatorPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "RESONATOR  ·  WAVEGUIDE", [&ctx] { return choiceText(ctx, ParamId::wgModel); });
    Page& p = *page;
    p.setRole("Phase-compensated dispersive waveguide with nonlinear reflection and coupling.");
    p.chooser(ParamId::wgModel, "WAVEGUIDE MODEL");
    p.tokens(ParamId::resRouting, "ROUTING", 11.2f, 12.0f);
    p.leftValue(ParamId::excLevel, "EXCITER LEVEL");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Dispersion · Loop Damp";
        h.x = static_cast<int>(ParamId::wgDispersion);
        h.y = static_cast<int>(ParamId::wgDamp);
        h.place = [&ctx](bool played) {
            const float d = played ? ctx.model.played(static_cast<int>(ParamId::wgDispersion))
                                   : ctx.model.restParams()[ParamId::wgDispersion];
            const float lp =
                played ? ctx.model.played(static_cast<int>(ParamId::wgDamp)) : ctx.model.restParams()[ParamId::wgDamp];
            return visage::Point{std::clamp(d, 0.0f, 1.0f), std::clamp(lp, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::wgDispersion,
                          ctx.model.throughRoutes(ParamId::wgDispersion, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::wgDamp, ctx.model.throughRoutes(ParamId::wgDamp, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::wgModel));
        k.add(ctx.model.get(ParamId::wgDecay));
        k.add(ctx.model.get(ParamId::wgDamp));
        k.add(ctx.model.get(ParamId::wgDispersion));
        k.add(ctx.model.get(ParamId::wgNonlin));
        k.add(ctx.model.get(ParamId::wgCoupling));
        k.add(ctx.model.get(ParamId::resRouting));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const auto wgModel = static_cast<WaveguideModel>(played.choice(ParamId::wgModel));
        const double sr = ctx.model.engineRate();
        const double mSweep = static_cast<double>(std::clamp(played[ParamId::morph], 0.0f, 1.0f)) *
                              static_cast<double>(std::clamp(played[ParamId::morphDepth], 0.0f, 1.0f));
        const double damp = std::clamp(static_cast<double>(played[ParamId::wgDamp]) - 0.12 * mSweep, 0.0, 1.0);
        const double disp = std::clamp(static_cast<double>(played[ParamId::wgDispersion]) + 0.28 * mSweep, 0.0, 1.0);
        const double decay = played[ParamId::wgDecay] * 0.001;
        const auto wt = computeWaveguideTuning(220.0, sr, decay, damp, disp, wgModel);

        char cap[112];
        std::snprintf(cap, sizeof cap, "%s  ·  DISP %.0f%%  ·  DAMP %.0f%%  ·  NONLIN %.0f%%",
                      upper(choices::wgModel[static_cast<std::size_t>(wgModel)]).c_str(), disp * 100.0, damp * 100.0,
                      std::clamp(static_cast<double>(played[ParamId::wgNonlin]) + 0.18 * mSweep, 0.0, 1.0) * 100.0);
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        hline(canvas, px0, py0 + ph, pw, graph.px(1.0f), t.inkA(0.10f));

        // Draw exact waveguide harmonic partial series (1..16): damping decay height + dispersion shift!
        const double baseDelay = wt.invertLoop ? (sr / 440.0) : (sr / 220.0);
        for (int hNum = 1; hNum <= 16; ++hNum) {
            if (wt.invertLoop && ((hNum & 1) == 0))
                continue; // Open Bore & Single Reed emphasize odd harmonics!
            const double fHarm = 220.0 * static_cast<double>(hNum);
            const double w = kTwoPi * std::min(fHarm, 0.45 * sr) / sr;
            const double lpMag = (1.0 - wt.lpPole) /
                                 std::max(1.0e-6, std::hypot(1.0 - wt.lpPole * std::cos(w), wt.lpPole * std::sin(w)));
            const double dDispH = (std::abs(wt.dispCoef) > 1.0e-7)
                                      ? static_cast<double>(wt.dispStages) * allpassPhaseDelay(wt.dispCoef, w)
                                      : 0.0;
            const double dDisp1 =
                (std::abs(wt.dispCoef) > 1.0e-7)
                    ? static_cast<double>(wt.dispStages) * allpassPhaseDelay(wt.dispCoef, kTwoPi * 220.0 / sr)
                    : 0.0;
            const double ratioStretch = baseDelay / std::max(4.0, baseDelay - (dDisp1 - dDispH));
            const float uIdeal = static_cast<float>(hNum - 1) / 15.5f;
            const float uStretched = std::clamp(static_cast<float>((hNum * ratioStretch - 1.0) / 15.5), 0.0f, 1.0f);

            // Faint vertical reference at integer harmonic
            const float xi = px0 + uIdeal * pw;
            vline(canvas, xi, py0 + ph * 0.25f, ph * 0.75f, graph.px(0.75f), t.inkA(0.06f));

            // Actual dispersion-shifted & loop-damped harmonic bar
            const float xs = px0 + uStretched * pw;
            const float amp = std::clamp(static_cast<float>(std::pow(lpMag, 4.0) / std::pow(hNum, 0.45)), 0.08f, 0.96f);
            const float bh = ph * amp;
            const unsigned col =
                hba::ui::colour::lerpArgb(ceriseLight(), amberLight(), static_cast<float>(hNum - 1) / 15.0f);
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.22f));
            canvas.roundedRectangle(xs - graph.px(4.5f), py0 + ph - bh, graph.px(9.0f), bh, graph.px(2.5f));
            canvas.setColor(col);
            canvas.roundedRectangle(xs - graph.px(1.6f), py0 + ph - bh, graph.px(3.2f), bh, graph.px(1.5f));
        }
    };

    constexpr float kSubW = 114.0f;
    constexpr float kSubPitch = 124.5f;
    constexpr float kSubY = 214.0f;
    p.value(ParamId::excNoiseKeyTrk, "NOISE KT", kCentreX, kSubY, kSubW);
    p.value(ParamId::subWarmth, "SUB WARM", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::vpmShape, "VPM FOLD", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::vpmFine, "VPM FINE", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);

    p.valueAt(ParamId::wgDecay, "WG DECAY", 0, 0);
    p.valueAt(ParamId::wgDamp, "WG DAMP", 1, 0);
    p.valueAt(ParamId::wgDispersion, "DISPERSION", 0, 1);
    p.valueAt(ParamId::wgNonlin, "LOOP NONLIN", 1, 1);
    p.valueAt(ParamId::wgCoupling, "COUPLING", 0, 2).setRelevant([&ctx] {
        return static_cast<ResRouting>(choiceOf(ctx, ParamId::resRouting)) == ResRouting::coupled;
    });
    p.valueAt(ParamId::wgLevel, "WG LEVEL", 1, 2);
    p.valueAt(ParamId::bodyLevel, "BODY LEVEL", 0, 3);
    p.valueAt(ParamId::bodyTune, "BODY TUNE", 1, 3);
    return page;
}

// ============================================================================
// 3. BODY & FORMANT PAGE (16-Mode Modal Body, 3-Band Formant Skirt & Filter)
// ============================================================================
std::unique_ptr<Page> bodyFormPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "BODY  ·  FORMANT & FILTER",
                                       [&ctx] { return choiceText(ctx, ParamId::bodyMaterial); });
    Page& p = *page;
    p.setRole("Sixteen-mode physical body, three-band formant skirt, and nonlinear sculpt filter.");
    p.chooser(ParamId::bodyMaterial, "BODY MATERIAL");
    p.chooser(ParamId::filtModel, "SCULPT FILTER");
    auto& driveTape = p.leftValue(ParamId::filtDrive,
                                  static_cast<FilterModel>(choiceOf(ctx, ParamId::filtModel)) == FilterModel::morph12
                                      ? "LP · BP · HP"
                                      : "STAGE DRIVE");
    p.onTick = [&ctx, &driveTape,
                lastMorph12 =
                    static_cast<FilterModel>(choiceOf(ctx, ParamId::filtModel)) == FilterModel::morph12]() mutable {
        const bool isMorph12 = static_cast<FilterModel>(choiceOf(ctx, ParamId::filtModel)) == FilterModel::morph12;
        if (isMorph12 != lastMorph12) {
            lastMorph12 = isMorph12;
            driveTape.setLabel(isMorph12 ? "LP · BP · HP" : "STAGE DRIVE");
            return true;
        }
        return false;
    };

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setInsets(34.0f, 24.0f, 10.0f, 18.0f);
    {
        Graph::Handle fh;
        fh.name = "Formant Vowel · Skirt";
        fh.x = static_cast<int>(ParamId::formantVowel);
        fh.y = static_cast<int>(ParamId::formantSkirt);
        fh.place = [&ctx](bool played) {
            const float vw = played ? ctx.model.played(static_cast<int>(ParamId::formantVowel))
                                    : ctx.model.restParams()[ParamId::formantVowel];
            const float sk = played ? ctx.model.played(static_cast<int>(ParamId::formantSkirt))
                                    : ctx.model.restParams()[ParamId::formantSkirt];
            return visage::Point{std::clamp(vw, 0.0f, 1.0f), std::clamp(sk, 0.0f, 1.0f)};
        };
        fh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::formantVowel,
                          ctx.model.throughRoutes(ParamId::formantVowel, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::formantSkirt,
                          ctx.model.throughRoutes(ParamId::formantSkirt, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(fh));
    }
    {
        Graph::Handle ph;
        ph.name = "Filter Cutoff · Res";
        ph.x = static_cast<int>(ParamId::filtCutoff);
        ph.y = static_cast<int>(ParamId::filtRes);
        ph.shown = [&ctx] {
            return static_cast<FilterModel>(choiceOf(ctx, ParamId::filtModel)) != FilterModel::bypass;
        };
        ph.place = [&ctx](bool played) {
            const float cut = played ? ctx.model.played(static_cast<int>(ParamId::filtCutoff))
                                     : ctx.model.restParams()[ParamId::filtCutoff];
            const float res = played ? ctx.model.played(static_cast<int>(ParamId::filtRes))
                                     : ctx.model.restParams()[ParamId::filtRes];
            return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
        };
        ph.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::filtCutoff,
                          ctx.model.throughRoutes(ParamId::filtCutoff, static_cast<double>(kFreqAxis.value(u.x))));
            ctx.model.set(ParamId::filtRes, ctx.model.throughRoutes(ParamId::filtRes, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(ph));
    }

    const auto traceForm = std::make_shared<Trace>();
    const auto traceFilt = std::make_shared<Trace>();
    const auto traceBoth = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::bodyMaterial));
        k.add(ctx.model.get(ParamId::bodyMorph));
        k.add(ctx.model.get(ParamId::bodyInharm));
        k.add(ctx.model.get(ParamId::formantMix));
        k.add(ctx.model.get(ParamId::formantVowel));
        k.add(ctx.model.get(ParamId::formantShift));
        k.add(ctx.model.get(ParamId::formantSkirt));
        k.add(ctx.model.get(ParamId::filtModel));
        k.add(ctx.model.get(ParamId::filtCutoff));
        k.add(ctx.model.get(ParamId::filtRes));
        k.add(ctx.model.get(ParamId::filtDrive));
        return k.asFloat();
    };
    g.onPaint = [&ctx, traceForm, traceFilt, traceBoth](visage::Canvas& canvas, Graph& graph) {
        const Params played = ctx.model.playedParams();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              upper(choiceText(ctx, ParamId::bodyMaterial)) + "  ·  " +
                                  upper(choiceText(ctx, ParamId::filtModel)));

        constexpr int kN = 128;
        std::array<float, kN> dForm{}, dFilt{}, dBoth{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(kFreqAxis.value(u));
            dForm[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFormantDb(played, hz)), kFloorDb, kCeilingDb);
            dFilt[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilterDb(played, hz)), kFloorDb, kCeilingDb);
            dBoth[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeCombinedPostDb(played, hz)), kFloorDb, kCeilingDb);
        }
        const bool formOn = played[ParamId::formantMix] > 0.005f;
        const bool filtOn = static_cast<FilterModel>(played.choice(ParamId::filtModel)) != FilterModel::bypass;
        if (formOn) {
            traceForm->setTint(tealLight());
            traceForm->set(dForm, kFloorDb, kCeilingDb);
            traceForm->draw(canvas, graph, Look::light, 0.0f, 0.80f);
        }
        if (filtOn) {
            traceFilt->setTint(ceriseLight());
            traceFilt->set(dFilt, kFloorDb, kCeilingDb);
            traceFilt->draw(canvas, graph, Look::light, 0.0f, 0.58f);
        }
        traceBoth->set(dBoth, kFloorDb, kCeilingDb);
        traceBoth->draw(canvas, graph, Look::ink);
    };

    constexpr float kSubW = 114.0f;
    constexpr float kSubPitch = 124.5f;
    constexpr float kSubY = 214.0f;
    p.value(ParamId::filtCutoff, "CUTOFF", kCentreX, kSubY, kSubW);
    p.value(ParamId::filtRes, "FILTER RES", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::filtKeyTrack, "FILT KT", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::filtEnvAmt, "FILT ENV", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);

    p.valueAt(ParamId::bodyMorph, "BODY MORPH", 0, 0);
    p.valueAt(ParamId::bodyInharm, "INHARM", 1, 0);
    p.valueAt(ParamId::bodyDecay, "BODY DECAY", 0, 1);
    p.valueAt(ParamId::bodyTilt, "TILT", 1, 1);
    p.valueAt(ParamId::formantMix, "FORMANT MIX", 0, 2);
    p.valueAt(ParamId::formantVowel, "VOWEL", 1, 2);
    p.valueAt(ParamId::formantShift, "FORM SHIFT", 0, 3);
    p.valueAt(ParamId::formantSkirt, "SKIRT", 1, 3);
    return page;
}

// ============================================================================
// 4. SPACE PAGE (Spatial Acoustic Chamber & Glide Pitch-Shift Diffusion Tank)
// ============================================================================
std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  ·  ACOUSTIC CHAMBER", [] { return std::string("Glide Chamber"); });
    Page& p = *page;
    p.setRole("Stereo early reflections, pitch-gliding diffusion tank, width, and peak limiter.");
    p.toggle(ParamId::limit, "Output Ceiling Limiter");
    p.toggle(ParamId::touchPlay, "Stage Touch Play");
    p.leftValue(ParamId::ceiling, "CEILING").setRelevant([&ctx] { return flagOf(ctx, ParamId::limit); });

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle sh;
        sh.name = "Chamber Size · Tank Decay";
        sh.x = static_cast<int>(ParamId::tankSize);
        sh.y = static_cast<int>(ParamId::tankDecay);
        sh.place = [&ctx](bool played) {
            const float sz = played ? ctx.model.played(static_cast<int>(ParamId::tankSize))
                                    : ctx.model.restParams()[ParamId::tankSize];
            const float dc = played ? ctx.model.played(static_cast<int>(ParamId::tankDecay))
                                    : ctx.model.restParams()[ParamId::tankDecay];
            return visage::Point{std::clamp(sz, 0.0f, 1.0f), std::clamp(dc / 0.96f, 0.0f, 1.0f)};
        };
        sh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::tankSize, ctx.model.throughRoutes(ParamId::tankSize, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::tankDecay,
                          ctx.model.throughRoutes(ParamId::tankDecay, std::clamp(u.y * 0.96f, 0.0f, 0.96f)));
        };
        g.addHandle(std::move(sh));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::roomMix));
        k.add(ctx.model.get(ParamId::tankMix));
        k.add(ctx.model.get(ParamId::tankSize));
        k.add(ctx.model.get(ParamId::tankDecay));
        k.add(ctx.model.get(ParamId::tankGlide));
        k.add(ctx.model.get(ParamId::tankDamp));
        k.add(ctx.model.get(ParamId::tankSpin));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const float rMix = std::clamp(played[ParamId::roomMix], 0.0f, 1.0f);
        const float tMix = std::clamp(played[ParamId::tankMix], 0.0f, 1.0f);
        const float sz = std::clamp(played[ParamId::tankSize], 0.0f, 1.0f);
        const float dc = std::clamp(played[ParamId::tankDecay], 0.0f, 0.96f);
        const float gl = played[ParamId::tankGlide];
        const float dmp = std::clamp(played[ParamId::tankDamp], 0.0f, 1.0f);

        char cap[112];
        std::snprintf(cap, sizeof cap, "ROOM %.0f%%  ·  TANK %.0f%%  ·  GLIDE %+.1f ST  ·  DRAG SIZE / DECAY",
                      static_cast<double>(rMix * 100.0f), static_cast<double>(tMix * 100.0f), static_cast<double>(gl));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        hline(canvas, px0, py0 + ph, pw, graph.px(1.0f), t.inkA(0.08f));

        // 6 Stereo Early-Reflection Tap Pins (left 25% of timeline)
        constexpr std::array<float, 6> kTapPos{0.03f, 0.07f, 0.11f, 0.16f, 0.21f, 0.26f};
        for (int i = 0; i < 6; ++i) {
            const float x = px0 + kTapPos[static_cast<std::size_t>(i)] * (0.65f + 0.55f * sz) * pw;
            const float bh = ph * (0.25f + 0.65f * rMix) * (1.0f - 0.12f * static_cast<float>(i));
            canvas.setColor(hba::ui::colour::withAlpha(ceriseLight(), 0.40f + 0.50f * rMix));
            canvas.roundedRectangle(x - graph.px(1.6f), py0 + ph - bh, graph.px(3.2f), bh, graph.px(1.5f));
        }

        // 16 Diffused Hadamard Tank reflections (tinted Amber/Teal when Tank Glide shifts pitch!)
        const float glideNorm = std::clamp(std::abs(gl) / 12.0f, 0.0f, 1.0f);
        float amp = 0.85f * (0.20f + 0.80f * tMix);
        for (int i = 0; i < 16; ++i) {
            const float u = 0.28f + 0.68f * (static_cast<float>(i) / 15.0f);
            const float x = px0 + u * pw;
            const float bh = ph * amp * (1.0f - 0.28f * dmp * u);
            const unsigned col = hba::ui::colour::lerpArgb(tealLight(), amberLight(), glideNorm * u);
            const float haloW = graph.px(7.0f + 14.0f * sz);
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.14f + 0.12f * tMix));
            canvas.roundedRectangle(x - haloW * 0.5f, py0 + ph - bh * 0.90f, haloW, bh * 0.90f, graph.px(3.0f));
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.45f + 0.50f * tMix));
            canvas.roundedRectangle(x - graph.px(1.6f), py0 + ph - bh, graph.px(3.2f), bh, graph.px(1.5f));
            // Exact match with AcousticChamber feedback gain (0.16 + 0.78 * decay)!
            amp *= std::clamp(0.16f + 0.78f * dc, 0.16f, 0.94f);
        }
    };

    p.value(ParamId::tankSpin, "TANK SPIN", kCentreX, 214.0f, 154.0f);
    p.value(ParamId::tankDamp, "TANK DAMP", kCentreX + 166.0f, 214.0f, 154.0f);
    p.value(ParamId::stereoWidth, "WIDTH", kCentreX + 332.0f, 214.0f, 156.0f);

    p.valueAt(ParamId::roomMix, "MICRO ROOM", 0, 0);
    p.valueAt(ParamId::tankMix, "GLIDE TANK", 1, 0);
    p.valueAt(ParamId::tankSize, "CHAMBER SIZE", 0, 1);
    p.valueAt(ParamId::tankDecay, "TANK DECAY", 1, 1);
    p.valueAt(ParamId::tankGlide, "TANK GLIDE", 0, 2);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 2);
    p.valueAt(ParamId::motion, "MOTION", 0, 3);
    p.valueAt(ParamId::morph, "MORPH", 1, 3);
    return page;
}

// ============================================================================
// 5. VOICING & ENVELOPES PAGE (Canonical Studio Voicing + Dual EnvGraph + Glide)
// ============================================================================
std::unique_ptr<Page> voicingPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "VOICING  ·  ENVELOPES", [&ctx] { return choiceText(ctx, ParamId::voiceMode); });
    Page& p = *page;
    p.setRole("Polyphony, glide, and envelopes.");
    hba::kit::voicingColumn(p, voicing());

    // Two side-by-side interactive ADSR EnvGraphs across kCentreW (488 px = 2 * 238 + 12)
    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& modGraph =
        p.own<hba::kit::EnvGraph>(ctx, ParamId::modEnvAttack, ParamId::modEnvDecay, ParamId::modEnvSustain,
                                  ParamId::modEnvRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.place(ampGraph, kCentreX, 26.0f, 238.0f, 114.0f);
    p.place(modGraph, kCentreX + 250.0f, 26.0f, 238.0f, 114.0f);

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 162.0f, 326.0f, 102.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    // Unison voice count selector right beside glideGraph
    auto& uniTokens = p.own<hba::kit::TokenRow>(ctx, ParamId::unisonVoices, 11.0f, 12.0f);
    p.place(uniTokens, kCentreX + 338.0f, 186.0f, 150.0f, 34.0f);

    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "AMP ENVELOPE", p.px(kCentreX), p.px(11.0f), p.px(11.0f), 0.72f, 8.2f, visage::Font::kLeft,
             0.0f, ceriseLight());
        caps(canvas, ctx, "MOD / FILTER ENVELOPE", p.px(kCentreX + 250.0f), p.px(11.0f), p.px(11.0f), 0.72f, 8.2f,
             visage::Font::kLeft, 0.0f, tealLight());
        caps(canvas, ctx, "UNISON VOICES", p.px(kCentreX + 338.0f), p.px(166.0f), p.px(11.0f), 0.56f, 8.0f);
    };

    p.valueAt(ParamId::ampAttack, "AMP ATTACK", 0, 0);
    p.valueAt(ParamId::ampDecay, "AMP DECAY", 1, 0);
    p.valueAt(ParamId::ampSustain, "AMP SUSTAIN", 0, 1);
    p.valueAt(ParamId::ampRelease, "AMP RELEASE", 1, 1);
    p.valueAt(ParamId::modEnvAttack, "MOD ATTACK", 0, 2);
    p.valueAt(ParamId::modEnvDecay, "MOD DECAY", 1, 2);
    p.valueAt(ParamId::velToExc, "VEL -> EXC", 0, 3);
    p.valueAt(ParamId::velToAmp, "VEL -> AMP", 1, 3);
    return page;
}

// ============================================================================
// 6. MORPH & 4-LANE FREE EG GESTURE LOOPER PAGE
// ============================================================================
class FreeEgCanvas final : public visage::Frame, public Live {
  public:
    explicit FreeEgCanvas(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kSpotNames[4] = {"Free EG Lane 1, Strike Pos", "Free EG Lane 2, Force",
                                                      "Free EG Lane 3, Morph", "Free EG Lane 4, Formant"};
        for (int i = 0; i < 4; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    return std::string(kSpotNames[i]) + (ctx_.freeLane == i ? ", selected" : "");
                },
                [this, i]() {
                    ctx_.freeLane = i;
                    redraw();
                });
            spot->setRow(&pillRow_);
            pillRow_.push_back(spot.get());
            addChild(spot.get());
            pillSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
        auto resetSpot = std::make_unique<hba::kit::Hotspot>(
            ctx_, [] { return std::string("Reset selected Free EG lane"); },
            [this]() {
                ctx_.model.beginFreeEdit();
                ctx_.model.setFreeCurve(ctx_.freeLane, defaultFreeCurves()[static_cast<std::size_t>(ctx_.freeLane)]);
                ctx_.model.endFreeEdit();
                redraw();
            });
        resetSpot->setRow(&pillRow_);
        pillRow_.push_back(resetSpot.get());
        addChild(resetSpot.get());
        pillSpots_[4] = std::move(resetSpot);
    }

    ~FreeEgCanvas() override {
        if (drawing_) {
            drawing_ = false;
            ctx_.model.endFreeEdit();
        }
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        const float lw = ctx_.px(90.0f);
        const float lh = ctx_.px(18.0f);
        for (int i = 0; i < 4; ++i) {
            const float lx = ctx_.px(8.0f) + static_cast<float>(i) * (lw + ctx_.px(4.5f));
            if (pillSpots_[static_cast<std::size_t>(i)])
                pillSpots_[static_cast<std::size_t>(i)]->setBounds(lx, ctx_.px(4.0f), lw, lh);
        }
        if (pillSpots_[4])
            pillSpots_[4]->setBounds(width() - ctx_.px(62.0f), ctx_.px(4.0f), ctx_.px(54.0f), lh);
    }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(static_cast<float>(ctx_.freeLane));
        k.add(ctx_.model.get(ParamId::freeEgMode));
        k.add(ctx_.model.get(ParamId::freeEgLength));
        k.add(ctx_.model.get(ParamId::freeEgRate));
        k.add(ctx_.model.get(ParamId::morph));
        for (int lane = 0; lane < kFreeEgCount; ++lane) {
            const auto c = ctx_.model.freeCurve(lane);
            k.add(static_cast<float>(c.count));
            for (int i = 0; i < c.count; ++i) {
                const auto& pt = c.points[static_cast<std::size_t>(i)];
                k.add(pt.x);
                k.add(pt.y);
                k.add(pt.tension);
                k.add(static_cast<float>(pt.segment));
            }
        }
        if (snap.active)
            k.add(snap.freeEgPhase);
        const float now = k.asFloat();
        if (now != drawnKey_ || snap.active) {
            drawnKey_ = now;
            for (auto& spot : pillSpots_)
                if (spot)
                    spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width();
        const float h = height();
        const float r = ctx_.px(6.0f);
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float topH = ctx_.px(26.0f);
        hline(canvas, 0.0f, topH, w, ctx_.px(1.0f), t.inkA(0.08f));

        // 4 Lane Selector pills (F1 POS, F2 FORCE, F3 MORPH, F4 FORM) + Reset pill
        static constexpr std::array<const char*, 4> kLaneLbl{"F1 · POS", "F2 · FORCE", "F3 · MORPH", "F4 · FORM"};
        const float lw = ctx_.px(90.0f);
        const float lh = ctx_.px(18.0f);
        for (int i = 0; i < 4; ++i) {
            const float lx = ctx_.px(8.0f) + static_cast<float>(i) * (lw + ctx_.px(4.5f));
            const bool active = (ctx_.freeLane == i);
            const unsigned col = (i == 0) ? ceriseLight() : ((i == 1) ? tealLight() : amberLight());
            canvas.setColor(active ? hba::ui::colour::withAlpha(col, 0.22f) : t.inkA(0.04f));
            canvas.roundedRectangle(lx, ctx_.px(4.0f), lw, lh, ctx_.px(3.5f));
            canvas.setColor(active ? hba::ui::colour::withAlpha(col, 0.60f) : t.inkA(0.08f));
            canvas.roundedRectangleBorder(lx, ctx_.px(4.0f), lw, lh, ctx_.px(3.5f), ctx_.px(0.85f));
            caps(canvas, ctx_, kLaneLbl[static_cast<std::size_t>(i)], lx, ctx_.px(8.2f), ctx_.px(10.0f),
                 active ? 0.96f : 0.56f, 6.9f, visage::Font::kCenter, lw, active ? col : t.ink);
        }
        // Reset lane pill on far right
        const float rx = w - ctx_.px(62.0f);
        canvas.setColor(t.inkA(0.06f));
        canvas.roundedRectangle(rx, ctx_.px(4.0f), ctx_.px(54.0f), lh, ctx_.px(3.5f));
        caps(canvas, ctx_, "RESET", rx, ctx_.px(8.2f), ctx_.px(10.0f), 0.72f, 6.9f, visage::Font::kCenter,
             ctx_.px(54.0f), t.ink);

        const float gx = ctx_.px(12.0f);
        const float gy = topH + ctx_.px(10.0f);
        const float gw = std::max(32.0f, w - ctx_.px(24.0f));
        const float gh = std::max(32.0f, h - topH - ctx_.px(20.0f));
        const float midY = gy + gh * 0.5f;

        // Beat grid + zero line
        hline(canvas, gx, midY, gw, ctx_.px(0.9f), t.inkA(0.12f));
        for (int b = 1; b < 8; ++b) {
            const float x = gx + (static_cast<float>(b) / 8.0f) * gw;
            vline(canvas, x, gy, gh, ctx_.px(0.75f), t.inkA(b == 4 ? 0.10f : 0.05f));
        }

        // Draw faint ghost curves for the other 3 Free EG lanes, then luminous active lane!
        const auto feMode = static_cast<FreeEgMode>(choiceOf(ctx_, ParamId::freeEgMode));
        const bool isOneShotEval = (feMode == FreeEgMode::oneShot || feMode == FreeEgMode::pingPong);
        auto drawLane = [&](int lane, unsigned col, float widthPx, float alpha) {
            const auto curve = ctx_.model.freeCurve(lane);
            constexpr int kN = 96;
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(hba::ui::colour::withAlpha(col, alpha));
            for (int i = 0; i < kN; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
                const double ph = static_cast<double>(u) * 0.999;
                const float raw = isOneShotEval ? hba::dsp::evaluateOneShot(curve, ph) : hba::dsp::evaluate(curve, ph);
                const float val = std::clamp(raw, -1.0f, 1.0f);
                const float x = gx + u * gw;
                const float y = midY - val * gh * 0.45f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, ctx_.px(widthPx), true);
                ox = x;
                oy = y;
            }
        };

        for (int l = 0; l < 4; ++l) {
            if (l == ctx_.freeLane)
                continue;
            const unsigned col = (l == 0) ? ceriseLight() : ((l == 1) ? tealLight() : amberLight());
            drawLane(l, col, 1.1f, 0.22f);
        }
        const unsigned activeCol =
            (ctx_.freeLane == 0) ? ceriseLight() : ((ctx_.freeLane == 1) ? tealLight() : amberLight());
        drawLane(ctx_.freeLane, activeCol, 2.2f, 0.96f);

        // Live Free EG playhead when sounding and Free EG enabled
        if (snap.active && choiceOf(ctx_, ParamId::freeEgMode) != 0) {
            const float px = gx + std::clamp(snap.freeEgPhase, 0.0f, 1.0f) * gw;
            vline(canvas, px, gy, gh, ctx_.px(1.4f), hba::ui::colour::withAlpha(t.ink, 0.72f));
        }

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent&) override {
        ctx_.hoverTip(*this, static_cast<int>(ParamId::freeEgMode),
                      "4-Lane Free EG Gesture Looper: click a lane tab and drag across the grid to sculpt its curve.");
    }
    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() || drawing_)
            return;
        ctx_.hideTip();
        const float topH = ctx_.px(26.0f);
        if (e.position.y <= topH) {
            const float lw = ctx_.px(90.0f);
            for (int i = 0; i < 4; ++i) {
                const float lx = ctx_.px(8.0f) + static_cast<float>(i) * (lw + ctx_.px(4.5f));
                if (e.position.x >= lx && e.position.x <= lx + lw) {
                    ctx_.freeLane = i;
                    redraw();
                    return;
                }
            }
            if (e.position.x >= width() - ctx_.px(62.0f)) {
                ctx_.model.beginFreeEdit();
                ctx_.model.setFreeCurve(ctx_.freeLane, defaultFreeCurves()[static_cast<std::size_t>(ctx_.freeLane)]);
                ctx_.model.endFreeEdit();
                redraw();
                return;
            }
            return;
        }
        // Start freehand 24-point sculpt on the selected Free EG lane!
        drawing_ = true;
        ctx_.model.beginFreeEdit();
        const auto cur = ctx_.model.freeCurve(ctx_.freeLane);
        const auto feMode = static_cast<FreeEgMode>(choiceOf(ctx_, ParamId::freeEgMode));
        const bool isOneShotEval = (feMode == FreeEgMode::oneShot || feMode == FreeEgMode::pingPong);
        for (int i = 0; i < kGridPts; ++i) {
            const double ph = (static_cast<double>(i) / static_cast<double>(kGridPts - 1)) * 0.999;
            const float raw = isOneShotEval ? hba::dsp::evaluateOneShot(cur, ph) : hba::dsp::evaluate(cur, ph);
            sculptBuf_[static_cast<std::size_t>(i)] = std::clamp(raw, -1.0f, 1.0f);
        }
        lastCell_ = -1;
        paintAt(e.position.x, e.position.y);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (drawing_)
            paintAt(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!drawing_ || (!e.isLeftButton() && !e.isCancelled()))
            return;
        drawing_ = false;
        ctx_.model.endFreeEdit();
    }

  private:
    static constexpr int kGridPts = 24;

    void paintAt(float px, float py) {
        const float topH = ctx_.px(26.0f);
        const float gx = ctx_.px(12.0f);
        const float gy = topH + ctx_.px(10.0f);
        const float gw = std::max(32.0f, width() - ctx_.px(24.0f));
        const float gh = std::max(32.0f, height() - topH - ctx_.px(20.0f));
        const float midY = gy + gh * 0.5f;
        const float u = std::clamp((px - gx) / gw, 0.0f, 1.0f);
        // Exact match with draw(): y = midY - val * gh * 0.45f!
        const float v = std::clamp((midY - py) / std::max(1.0f, gh * 0.45f), -1.0f, 1.0f);
        const int cell =
            std::clamp(static_cast<int>(std::lround(u * static_cast<float>(kGridPts - 1))), 0, kGridPts - 1);
        if (lastCell_ >= 0 && lastCell_ != cell) {
            const int step = (cell > lastCell_) ? 1 : -1;
            const int span = std::abs(cell - lastCell_);
            const float v0 = sculptBuf_[static_cast<std::size_t>(lastCell_)];
            for (int k = 1; k <= span; ++k) {
                const int idx = lastCell_ + k * step;
                const float frac = static_cast<float>(k) / static_cast<float>(span);
                sculptBuf_[static_cast<std::size_t>(idx)] = v0 + (v - v0) * frac;
            }
        } else {
            sculptBuf_[static_cast<std::size_t>(cell)] = v;
        }
        lastCell_ = cell;

        hba::dsp::Curve c{};
        c.count = kGridPts;
        for (int i = 0; i < kGridPts; ++i) {
            const float x = (static_cast<float>(i) / static_cast<float>(kGridPts - 1)) * 0.999f;
            c.points[static_cast<std::size_t>(i)] = {x, sculptBuf_[static_cast<std::size_t>(i)], 0.0f,
                                                     hba::dsp::Segment::smooth};
        }
        ctx_.model.setFreeCurve(ctx_.freeLane, c);
        redraw();
    }

    Context& ctx_;
    std::array<std::unique_ptr<hba::kit::Hotspot>, 5> pillSpots_{};
    std::vector<hba::kit::Hotspot*> pillRow_{};
    std::array<float, kGridPts> sculptBuf_{};
    int lastCell_ = -1;
    bool drawing_ = false;
    float drawnKey_ = -1.0f;
};

std::unique_ptr<Page> gesturesPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MORPH  ·  FREE EG GESTURES",
                                       [&ctx] { return choiceText(ctx, ParamId::freeEgMode); });
    Page& p = *page;
    p.setRole("One-gesture physical Morph and 4-lane tempo-synced Free EG gesture looper.");
    p.tokens(ParamId::freeEgMode, "FREE EG MODE", 11.0f, 11.0f);
    p.chooser(ParamId::freeEgLength, "GESTURE LENGTH");
    p.leftValue(ParamId::morphDepth, "MORPH DEPTH");

    auto& editor = p.own<FreeEgCanvas>(ctx);
    p.place(editor, kCentreX, kPlotTop, kCentreW, 244.0f);

    p.valueAt(ParamId::morph, "MORPH", 0, 0);
    p.valueAt(ParamId::freeEgRate, "FREE RATE", 1, 0);
    p.valueAt(ParamId::motion, "MOTION", 0, 1);
    p.valueAt(ParamId::unisonDetune, "UNISON DET", 1, 1);
    p.valueAt(ParamId::modEnvSustain, "MOD SUSTAIN", 0, 2);
    p.valueAt(ParamId::modEnvRelease, "MOD RELEASE", 1, 2);
    p.valueAt(ParamId::mod1Speed, "MOD 1 SPD", 0, 3);
    p.valueAt(ParamId::mod2Speed, "MOD 2 SPD", 1, 3);
    return page;
}

// ============================================================================
// 7. SHARED MOTION MODULATOR & MATRIX PAGES
// ============================================================================
std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  ·  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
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
        addPage(exciterPage(ctx));
        addPage(resonatorPage(ctx));
        addPage(bodyFormPage(ctx));
        addPage(spacePage(ctx));
        addPage(voicingPage(ctx));
        addPage(gesturesPage(ctx));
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

} // namespace vt::ui
