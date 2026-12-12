// SPDX-License-Identifier: AGPL-3.0-or-later
// Halide's Deck: 6 tactile station pages (Osc A, Osc B & Strike, Filter 1 & Drive, Filter 2 & Routing,
// Envelopes & Voicing, Space & Output), followed by 4 Motion curve modulators, 32-slot Matrix,
// Route Responses, and Preset Library.
#include "panels.h"

#include "hl/filter_law.h"
#include "hl/shaper_law.h"
#include "hl/wavetables.h"

#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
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

namespace hl::ui {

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

std::string filterShapeLabel(FilterModel m) {
    switch (m) {
    case FilterModel::sineLp24:
        return "SINE FB";
    case FilterModel::compLp24:
        return "SATURATION";
    case FilterModel::edgeLp24:
        return "EDGE SHELF";
    case FilterModel::morph12:
        return "LP·NOTCH·HP";
    case FilterModel::diode18:
        return "DIODE BIAS";
    case FilterModel::phaseWarp:
        return "PHASER MIX";
    case FilterModel::combPos:
    case FilterModel::combNeg:
        return "COMB DAMP";
    case FilterModel::bp24:
    case FilterModel::hp24:
    case FilterModel::bypass:
    case FilterModel::count:
    default:
        return "SHAPE";
    }
}

// ============================================================================
// 1. OSC A PAGE (Band-Limited Wavetable, Hardware Modifiers, Stereo Unison)
// ============================================================================
std::unique_ptr<Page> oscAPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "OSC A  ·  WAVETABLE", [&ctx] { return choiceText(ctx, ParamId::oscATable); });
    Page& p = *page;
    p.setRole("32 mip-mapped wavetables with phase/amplitude modifiers and equal-power unison.");
    p.tokens(ParamId::oscABank, "BANK", 11.5f, 14.0f);
    p.chooser(ParamId::oscATable, "WAVETABLE");
    p.chooser(ParamId::oscAModMode, "MODIFIER");
    p.tokens(ParamId::unisonVoices, "UNISON VOICES", 11.5f, 14.0f);

    auto& g = p.display();
    g.setInsets(16.0f, 24.0f, 16.0f, 20.0f);
    Graph::Handle h;
    h.name = "Wave Pos · Warp";
    h.x = static_cast<int>(ParamId::oscAPos);
    h.y = static_cast<int>(ParamId::oscAWarp);
    h.place = [&ctx](bool played) {
        const float pos =
            played ? ctx.model.played(static_cast<int>(ParamId::oscAPos)) : ctx.model.restParams()[ParamId::oscAPos];
        const float wrp =
            played ? ctx.model.played(static_cast<int>(ParamId::oscAWarp)) : ctx.model.restParams()[ParamId::oscAWarp];
        return visage::Point{std::clamp(pos, 0.0f, 1.0f), std::clamp(0.5f * (wrp + 1.0f), 0.0f, 1.0f)};
    };
    h.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::oscAPos, std::clamp(u.x, 0.0f, 1.0f));
        ctx.model.set(ParamId::oscAWarp, std::clamp(u.y * 2.0f - 1.0f, -1.0f, 1.0f));
    };
    g.addHandle(std::move(h));
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::oscABank));
        k.add(ctx.model.get(ParamId::oscATable));
        k.add(ctx.model.get(ParamId::oscAPos));
        k.add(ctx.model.get(ParamId::oscAModMode));
        k.add(ctx.model.get(ParamId::oscAWarp));
        k.add(ctx.model.get(ParamId::unisonVoices));
        k.add(ctx.model.get(ParamId::unisonDetune));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const int tableIdx = played.wavetableIndex();
        const auto modMode = static_cast<OscModMode>(played.choice(ParamId::oscAModMode));
        const float pos = std::clamp(played[ParamId::oscAPos], 0.0f, 1.0f);
        const float warp = std::clamp(played[ParamId::oscAWarp], -1.0f, 1.0f);
        const int uniCount = kUnisonCounts[static_cast<std::size_t>(played.choice(ParamId::unisonVoices))];

        char cap[96];
        std::snprintf(cap, sizeof cap, "%s  ·  POS %.0f%%  ·  %s  ·  DRAG POS / WARP",
                      upper(choices::wavetable[static_cast<std::size_t>(tableIdx % kTablesPerBank)]).c_str(),
                      static_cast<double>(pos * 100.0f),
                      upper(choices::oscModMode[static_cast<std::size_t>(modMode)]).c_str());
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;

        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.08f));
        vline(canvas, px0 + pw * 0.5f, py0, ph, graph.px(0.85f), t.inkA(0.05f));

        // Ghost unison strands behind primary waveform
        const auto& bank = wavetableBank();
        constexpr int kN = 128;
        if (uniCount > 1) {
            const float det = played[ParamId::unisonDetune];
            for (int u = 0; u < uniCount; ++u) {
                const float phOff =
                    (static_cast<float>(u) - 0.5f * static_cast<float>(uniCount - 1)) * 0.035f * (0.4f + det);
                float ox = 0.0f, oy = 0.0f;
                canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.22f));
                for (int i = 0; i < kN; ++i) {
                    const double p01 = static_cast<double>(i) / static_cast<double>(kN - 1);
                    const double mp = applyOscPhaseMod(modMode, wrapPhase01(p01 + static_cast<double>(phOff)), warp);
                    double s = readWavetable(bank, tableIdx, pos, mp, 1);
                    s = applyOscAmpMod(modMode, s, mp, warp);
                    const float x = px0 + static_cast<float>(p01) * pw;
                    const float y = midY - static_cast<float>(std::clamp(s, -1.15, 1.15)) * ph * 0.40f;
                    if (i > 0)
                        canvas.segment(ox, oy, x, y, graph.px(1.1f), true);
                    ox = x;
                    oy = y;
                }
            }
        }

        // Primary Osc A modified wavetable cycle
        float ox = 0.0f, oy = 0.0f;
        canvas.setColor(prismLight());
        for (int i = 0; i < kN; ++i) {
            const double p01 = static_cast<double>(i) / static_cast<double>(kN - 1);
            const double mp = applyOscPhaseMod(modMode, p01, warp);
            double s = readWavetable(bank, tableIdx, pos, mp, 1);
            s = applyOscAmpMod(modMode, s, mp, warp);
            const float x = px0 + static_cast<float>(p01) * pw;
            const float y = midY - static_cast<float>(std::clamp(s, -1.15, 1.15)) * ph * 0.42f;
            if (i > 0)
                canvas.segment(ox, oy, x, y, graph.px(2.1f), true);
            ox = x;
            oy = y;
        }
    };

    p.valueAt(ParamId::oscAPos, "WAVE POS", 0, 0);
    p.valueAt(ParamId::oscAWarp, "WARP", 1, 0);
    p.valueAt(ParamId::oscALevel, "OSC A LEVEL", 0, 1);
    p.valueAt(ParamId::oscAPan, "OSC A PAN", 1, 1);
    p.valueAt(ParamId::unisonDetune, "DETUNE", 0, 2);
    p.valueAt(ParamId::oscAOctave, "OCTAVE", 1, 2);
    return page;
}

// ============================================================================
// 2. OSC B & STRIKE PAGE (Thru-Zero Linear FM, Ring Mod, Transient Exciter)
// ============================================================================
std::unique_ptr<Page> oscBPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "OSC B  ·  THRU-ZERO FM", [&ctx] { return choiceText(ctx, ParamId::oscBShape); });
    Page& p = *page;
    p.setRole("Phase-preserving thru-zero linear FM modulator, ring mod, and Strike exciter.");
    p.chooser(ParamId::oscBShape, "OSC B SHAPE");
    p.toggle(ParamId::oscBRatioMode, "Harmonic Ratio Quantize");
    p.chooser(ParamId::strikeMode, "STRIKE EXCITER");
    p.leftValue(ParamId::strikeDecay, "STRIKE DECAY");

    auto& g = p.display();
    g.setInsets(16.0f, 24.0f, 16.0f, 20.0f);
    Graph::Handle h;
    h.name = "FM Depth · Feedback";
    h.x = static_cast<int>(ParamId::oscBFmAmt);
    h.y = static_cast<int>(ParamId::oscBFeedback);
    h.place = [&ctx](bool played) {
        const float fm = played ? ctx.model.played(static_cast<int>(ParamId::oscBFmAmt))
                                : ctx.model.restParams()[ParamId::oscBFmAmt];
        const float fb = played ? ctx.model.played(static_cast<int>(ParamId::oscBFeedback))
                                : ctx.model.restParams()[ParamId::oscBFeedback];
        return visage::Point{std::clamp(fm, 0.0f, 1.0f), std::clamp(fb, 0.0f, 1.0f)};
    };
    h.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::oscBFmAmt, std::clamp(u.x, 0.0f, 1.0f));
        ctx.model.set(ParamId::oscBFeedback, std::clamp(u.y, 0.0f, 1.0f));
    };
    g.addHandle(std::move(h));
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::oscABank));
        k.add(ctx.model.get(ParamId::oscATable));
        k.add(ctx.model.get(ParamId::oscAPos));
        k.add(ctx.model.get(ParamId::oscAWarp));
        k.add(ctx.model.get(ParamId::oscAModMode));
        k.add(ctx.model.get(ParamId::oscBShape));
        k.add(ctx.model.get(ParamId::oscBPitch));
        k.add(ctx.model.get(ParamId::oscBFine));
        k.add(ctx.model.get(ParamId::oscBRatioMode));
        k.add(ctx.model.get(ParamId::oscBFmAmt));
        k.add(ctx.model.get(ParamId::oscBRingAmt));
        k.add(ctx.model.get(ParamId::oscBFeedback));
        k.add(ctx.model.get(ParamId::strikeMode));
        k.add(ctx.model.get(ParamId::strikeLevel));
        k.add(ctx.model.get(ParamId::strikeTone));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const auto shape = static_cast<OscBShape>(played.choice(ParamId::oscBShape));
        const bool ratioMode = played.on(ParamId::oscBRatioMode);
        const double mult = oscBFreqMultiplier(played[ParamId::oscBPitch], played[ParamId::oscBFine], ratioMode);
        const float fm = std::clamp(played[ParamId::oscBFmAmt], 0.0f, 1.0f);
        const float fb = std::clamp(played[ParamId::oscBFeedback], 0.0f, 1.0f);
        const float ring = std::clamp(played[ParamId::oscBRingAmt], 0.0f, 1.0f);
        const float stLvl = std::clamp(played[ParamId::strikeLevel], 0.0f, 1.0f);

        char cap[96];
        std::snprintf(cap, sizeof cap, "RATIO %.2f×  ·  TZ-FM %.0f%%  ·  RING %.0f%%  ·  DRAG FM / FB", mult,
                      static_cast<double>(fm * 100.0f), static_cast<double>(ring * 100.0f));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;

        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.08f));

        // Modulator Osc B waveform in cyan
        constexpr int kN = 128;
        const double visRatio = std::clamp(mult, 0.5, 6.0);
        {
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.72f));
            for (int i = 0; i < kN; ++i) {
                const double u = static_cast<double>(i) / static_cast<double>(kN - 1);
                const double b = evalOscBShape(shape, u * visRatio, static_cast<double>(fb));
                const float x = px0 + static_cast<float>(u) * pw;
                const float y = midY - static_cast<float>(std::clamp(b, -1.1, 1.1)) * ph * 0.34f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(1.5f), true);
                ox = x;
                oy = y;
            }
        }

        // Resulting Thru-Zero FM modulated carrier in amethyst-white
        {
            std::array<float, kN> wave{};
            sampleOscDisplayWave(wave, played.wavetableIndex(), played[ParamId::oscAPos],
                                 static_cast<OscModMode>(played.choice(ParamId::oscAModMode)),
                                 played[ParamId::oscAWarp], shape, fm, ring, visRatio, fb);
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(hba::ui::colour::lerpArgb(prismLight(), t.ink, 0.35f));
            for (int i = 0; i < kN; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
                const float x = px0 + u * pw;
                const float y = midY - wave[static_cast<std::size_t>(i)] * ph * 0.40f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(2.0f), true);
                ox = x;
                oy = y;
            }
        }

        // Subtle Strike transient burst preview at left edge when Strike > 0
        if (stLvl > 0.01f) {
            const float tone = std::clamp(played[ParamId::strikeTone], 0.0f, 1.0f);
            float ox = 0.0f, oy = midY;
            canvas.setColor(hba::ui::colour::withAlpha(goldLight(), 0.30f + 0.60f * stLvl));
            for (int i = 0; i < 40; ++i) {
                const float u = static_cast<float>(i) / 39.0f;
                const float env = std::exp(-u * 4.5f) * stLvl;
                const float osc = std::sin(u * (12.0f + 36.0f * tone));
                const float x = px0 + u * pw * 0.32f;
                const float y = midY - env * osc * ph * 0.42f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(1.5f), true);
                ox = x;
                oy = y;
            }
        }
    };

    auto& pitchTape = p.valueAt(ParamId::oscBPitch, "PITCH / RATIO", 0, 0);
    p.valueAt(ParamId::oscBFine, "FINE", 1, 0);
    p.valueAt(ParamId::oscBFmAmt, "TZ-FM DEPTH", 0, 1);
    p.valueAt(ParamId::oscBRingAmt, "RING MOD", 1, 1);
    p.valueAt(ParamId::oscBLevel, "OSC B LEVEL", 0, 2);
    p.valueAt(ParamId::oscBFeedback, "FEEDBACK", 1, 2);
    p.valueAt(ParamId::strikeLevel, "STRIKE LVL", 0, 3);
    p.valueAt(ParamId::strikeTone, "STRIKE TONE", 1, 3);

    p.onTick = [&ctx, &pitchTape, lastMode = -1, lastPitch = -999.0f]() mutable {
        const int ratioOn = flagOf(ctx, ParamId::oscBRatioMode) ? 1 : 0;
        const float pitch = ctx.model.get(ParamId::oscBPitch);
        if (ratioOn == lastMode && std::abs(pitch - lastPitch) < 1.0e-3f)
            return false;
        lastMode = ratioOn;
        lastPitch = pitch;
        if (ratioOn != 0) {
            const double mult = oscBFreqMultiplier(pitch, 0.0, true);
            char lbl[32];
            std::snprintf(lbl, sizeof lbl, "RATIO %.2f×", mult);
            pitchTape.setLabel(lbl);
        } else {
            pitchTape.setLabel("PITCH");
        }
        return true;
    };
    return page;
}

// ============================================================================
// 3. FILTER 1 & DRIVE PAGE (10 Nonlinear Topologies + Inter-Stage ADAA1 Shaper)
// ============================================================================
std::unique_ptr<Page> filter1Page(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FILTER 1  ·  DRIVE", [&ctx] { return choiceText(ctx, ParamId::filt1Model); });
    Page& p = *page;
    p.setRole("Ten nonlinear filter topologies with audio-rate FM and inter-stage ADAA1 shaper.");
    p.chooser(ParamId::filt1Model, "FILTER 1 MODEL");
    p.tokens(ParamId::driveMode, "INTER-STAGE SHAPER", 11.0f, 11.0f);
    p.toggle(ParamId::filtGainComp, "Quadratic Bass Gain Comp");

    auto& g = p.display();
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    Graph::Handle fh;
    fh.name = "Filter 1 Cutoff · Res";
    fh.x = static_cast<int>(ParamId::filt1Cutoff);
    fh.y = static_cast<int>(ParamId::filt1Res);
    fh.place = [&ctx](bool played) {
        const float cut = played ? ctx.model.played(static_cast<int>(ParamId::filt1Cutoff))
                                 : ctx.model.restParams()[ParamId::filt1Cutoff];
        const float res =
            played ? ctx.model.played(static_cast<int>(ParamId::filt1Res)) : ctx.model.restParams()[ParamId::filt1Res];
        return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
    };
    fh.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::filt1Cutoff,
                      ctx.model.throughRoutes(ParamId::filt1Cutoff, static_cast<double>(kFreqAxis.value(u.x))));
        ctx.model.set(ParamId::filt1Res, std::clamp(u.y, 0.0f, 1.0f));
    };
    g.addHandle(std::move(fh));

    const auto trace = std::make_shared<Trace>();
    const auto restTrace = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::filt1Model));
        k.add(ctx.model.get(ParamId::filt1Cutoff));
        k.add(ctx.model.get(ParamId::filt1Res));
        k.add(ctx.model.get(ParamId::filt1Shape));
        k.add(ctx.model.get(ParamId::filtGainComp));
        k.add(ctx.model.get(ParamId::driveMode));
        k.add(ctx.model.get(ParamId::driveAmt));
        return k.asFloat();
    };
    g.onPaint = [&ctx, trace, restTrace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const Params played = ctx.model.playedParams();

        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              upper(choiceText(ctx, ParamId::filt1Model)) + "  ·  " +
                                  upper(choiceText(ctx, ParamId::driveMode)) + " SHAPER");

        if (snap.active) {
            constexpr float kSpecLoHz = 24.0f;
            constexpr float kSpecHiHz = 18000.0f;
            constexpr float kHalfStep = 0.5f / static_cast<float>(kTelemetrySpecBins - 1);
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float bh = lvl * graph.plotH() * 0.85f;
                const float tBin = static_cast<float>(b) / static_cast<float>(kTelemetrySpecBins - 1);
                const float loHz = kSpecLoHz * std::pow(kSpecHiHz / kSpecLoHz, tBin - kHalfStep);
                const float hiHz = kSpecLoHz * std::pow(kSpecHiHz / kSpecLoHz, tBin + kHalfStep);
                const float x0 = graph.plotX() + kFreqAxis.unit(loHz) * graph.plotW();
                const float x1 = graph.plotX() + kFreqAxis.unit(hiHz) * graph.plotW();
                canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.14f + 0.14f * lvl));
                canvas.rectangle(x0, graph.plotY() + graph.plotH() - bh, std::max(1.0f, x1 - x0 - 1.2f), bh);
            }
        }

        constexpr int kN = 128;
        std::array<float, kN> curveDb{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(kFreqAxis.value(u));
            curveDb[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter1Db(played, hz)), kFloorDb, kCeilingDb);
        }
        if (snap.active) {
            const Params& rest = ctx.model.restParams();
            std::array<float, kN> rDb{};
            for (int i = 0; i < kN; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
                rDb[static_cast<std::size_t>(i)] = std::clamp(
                    static_cast<float>(ctx.model.probeFilter1Db(rest, static_cast<double>(kFreqAxis.value(u)))),
                    kFloorDb, kCeilingDb);
            }
            restTrace->set(rDb, kFloorDb, kCeilingDb);
            restTrace->draw(canvas, graph, Look::ghost);
        }
        trace->setTint(prismLight());
        trace->set(curveDb, kFloorDb, kCeilingDb);
        trace->draw(canvas, graph, Look::light, 0.0f, 1.0f);
    };

    p.valueAt(ParamId::filt1Cutoff, "F1 CUTOFF", 0, 0);
    p.valueAt(ParamId::filt1Res, "F1 RES", 1, 0);
    auto& shp1Tape = p.valueAt(ParamId::filt1Shape, "SINE FB", 0, 1);
    p.valueAt(ParamId::filt1EnvAmt, "F1 ENV AMT", 1, 1);
    p.valueAt(ParamId::filt1FmAmt, "F1 AUDIO FM", 0, 2);
    p.valueAt(ParamId::filt1KeyTrack, "F1 KEY TRK", 1, 2);
    p.valueAt(ParamId::driveAmt, "SHAPER DRIVE", 0, 3);
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 1, 3);

    p.onTick = [&ctx, &shp1Tape, last = -1]() mutable {
        const int m = choiceOf(ctx, ParamId::filt1Model);
        if (m == last)
            return false;
        last = m;
        shp1Tape.setLabel(filterShapeLabel(filt1ModelAt(m)));
        return true;
    };
    return page;
}

// ============================================================================
// 4. FILTER 2 & DUAL ROUTING PAGE (Composite Dual-Filter Response + Sub Anchor)
// ============================================================================
std::unique_ptr<Page> filter2Page(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FILTER 2  ·  ROUTING", [&ctx] { return choiceText(ctx, ParamId::filt2Model); });
    Page& p = *page;
    p.setRole("Secondary resonant filter in Series, Parallel, Oscillator-Split, or Cross-Feedback.");
    auto f2On = [&ctx] { return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass; };
    p.chooser(ParamId::filt2Model, "FILTER 2 MODEL");
    auto& routeTokens = p.tokens(ParamId::filtRouting, "DUAL ROUTING", 11.2f, 12.0f);
    routeTokens.setRelevant(f2On);
    p.toggle(ParamId::filtGainComp, "Quadratic Bass Gain Comp");

    auto& g = p.display();
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    Graph::Handle fh;
    fh.name = "Filter 2 Cutoff · Res";
    fh.x = static_cast<int>(ParamId::filt2Cutoff);
    fh.y = static_cast<int>(ParamId::filt2Res);
    fh.shown = [&ctx] { return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass; };
    fh.place = [&ctx](bool played) {
        const float cut = played ? ctx.model.played(static_cast<int>(ParamId::filt2Cutoff))
                                 : ctx.model.restParams()[ParamId::filt2Cutoff];
        const float res =
            played ? ctx.model.played(static_cast<int>(ParamId::filt2Res)) : ctx.model.restParams()[ParamId::filt2Res];
        return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
    };
    fh.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::filt2Cutoff,
                      ctx.model.throughRoutes(ParamId::filt2Cutoff, static_cast<double>(kFreqAxis.value(u.x))));
        ctx.model.set(ParamId::filt2Res, std::clamp(u.y, 0.0f, 1.0f));
    };
    g.addHandle(std::move(fh));

    const auto trace1 = std::make_shared<Trace>();
    const auto trace2 = std::make_shared<Trace>();
    const auto traceDual = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::filt1Model));
        k.add(ctx.model.get(ParamId::filt1Cutoff));
        k.add(ctx.model.get(ParamId::filt1Res));
        k.add(ctx.model.get(ParamId::filt1Shape));
        k.add(ctx.model.get(ParamId::filt2Model));
        k.add(ctx.model.get(ParamId::filt2Cutoff));
        k.add(ctx.model.get(ParamId::filt2Res));
        k.add(ctx.model.get(ParamId::filt2Shape));
        k.add(ctx.model.get(ParamId::filtRouting));
        k.add(ctx.model.get(ParamId::filtBalance));
        k.add(ctx.model.get(ParamId::filtGainComp));
        return k.asFloat();
    };
    g.onPaint = [&ctx, trace1, trace2, traceDual](visage::Canvas& canvas, Graph& graph) {
        const Params played = ctx.model.playedParams();
        const bool f2Active = (filt2ModelAt(played.choice(ParamId::filt2Model)) != FilterModel::bypass);

        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              f2Active ? (upper(choiceText(ctx, ParamId::filtRouting)) + "  ·  " +
                                          upper(choiceText(ctx, ParamId::filt2Model)))
                                       : std::string("BYPASS  ·  SELECT A FILTER 2 MODEL TO ENGAGE"));

        constexpr int kN = 128;
        std::array<float, kN> d1{}, d2{}, dBoth{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(kFreqAxis.value(u));
            d1[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter1Db(played, hz)), kFloorDb, kCeilingDb);
            d2[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter2Db(played, hz)), kFloorDb, kCeilingDb);
            dBoth[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeDualFilterDb(played, hz)), kFloorDb, kCeilingDb);
        }
        trace1->setTint(prismLight());
        trace1->set(d1, kFloorDb, kCeilingDb);
        trace1->draw(canvas, graph, Look::ghost);
        if (f2Active) {
            trace2->setTint(cyanLight());
            trace2->set(d2, kFloorDb, kCeilingDb);
            trace2->draw(canvas, graph, Look::light, 0.0f, 0.85f);
        }
        traceDual->set(dBoth, kFloorDb, kCeilingDb);
        traceDual->draw(canvas, graph, Look::ink);
    };

    p.valueAt(ParamId::filt2Cutoff, "F2 CUTOFF", 0, 0).setRelevant(f2On);
    p.valueAt(ParamId::filt2Res, "F2 RES", 1, 0).setRelevant(f2On);
    auto& shp2Tape = p.valueAt(ParamId::filt2Shape, "SHAPE", 0, 1);
    shp2Tape.setRelevant(f2On);
    p.valueAt(ParamId::filt2EnvAmt, "F2 ENV AMT", 1, 1).setRelevant(f2On);
    p.valueAt(ParamId::filt2KeyTrack, "F2 KEY TRK", 0, 2).setRelevant(f2On);
    p.valueAt(ParamId::filtBalance, "F1 / F2 BAL", 1, 2).setRelevant(f2On);
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 0, 3);
    p.valueAt(ParamId::driveAmt, "SHAPER DRIVE", 1, 3);

    p.onTick = [&ctx, &shp2Tape, last = -1]() mutable {
        const int m = choiceOf(ctx, ParamId::filt2Model);
        if (m == last)
            return false;
        last = m;
        shp2Tape.setLabel(filterShapeLabel(filt2ModelAt(m)));
        return true;
    };
    return page;
}

// ============================================================================
// 5. ENVELOPES & VOICING PAGE (Canonical Voicing + Triple EnvGraph + GlideGraph)
// ============================================================================
std::unique_ptr<Page> envelopesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "ENVELOPES  ·  VOICING", [&ctx] { return choiceText(ctx, ParamId::voiceMode); });
    Page& p = *page;
    hba::kit::voicingColumn(p, voicing());

    // Three side-by-side interactive ADSR EnvGraphs across kCentreW (488 px = 3 * 156 + 2 * 10)
    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& fltGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::fltAttack, ParamId::fltDecay, ParamId::fltSustain,
                                               ParamId::fltRelease, [&ctx] { return ctx.model.visuals().fltEnvPeak; });
    auto& modGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::modAttack, ParamId::modDecay, ParamId::modSustain,
                                               ParamId::modRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.place(ampGraph, kCentreX, 28.0f, 156.0f, 114.0f);
    p.place(fltGraph, kCentreX + 166.0f, 28.0f, 156.0f, 114.0f);
    p.place(modGraph, kCentreX + 332.0f, 28.0f, 156.0f, 114.0f);

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 166.0f, kCentreW, 98.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "AMP ENVELOPE", p.px(kCentreX), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f);
        caps(canvas, ctx, "FILTER ENVELOPE", p.px(kCentreX + 166.0f), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f,
             visage::Font::kLeft, 0.0f, prismLight());
        caps(canvas, ctx, "MOD ENVELOPE", p.px(kCentreX + 332.0f), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f,
             visage::Font::kLeft, 0.0f, cyanLight());
    };

    p.valueAt(ParamId::ampAttack, "AMP ATTACK", 0, 0);
    p.valueAt(ParamId::ampRelease, "AMP RELEASE", 1, 0);
    p.valueAt(ParamId::fltAttack, "FLT ATTACK", 0, 1);
    p.valueAt(ParamId::fltDecay, "FLT DECAY", 1, 1);
    p.valueAt(ParamId::modDecay, "MOD DECAY", 0, 2);
    p.valueAt(ParamId::modRelease, "MOD RELEASE", 1, 2);
    p.valueAt(ParamId::velToAmp, "VEL -> AMP", 0, 3);
    p.valueAt(ParamId::velToFilt, "VEL -> FILT", 1, 3);
    return page;
}

// ============================================================================
// 6. SPACE & OUTPUT PAGE (Symphonic Ensemble, 6-Stage Phaser, Hadamard Crystal Echo)
// ============================================================================
std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  ·  OUTPUT", [] { return std::string("Crystal Space"); });
    Page& p = *page;
    p.setRole("Three-phase ensemble, 6-stage stereo phaser, and 8-tap Hadamard crystal echo.");
    p.toggle(ParamId::echoSync, "Sync Echo to Tempo");
    auto& divChooser = p.chooser(ParamId::echoDiv, "ECHO DIVISION");
    divChooser.setRelevant([&ctx] { return flagOf(ctx, ParamId::echoSync); });
    p.toggle(ParamId::limit, "Output Ceiling Limiter");
    p.toggle(ParamId::touchPlay, "Stage Touch Play");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle eh;
        eh.name = "Echo Time · Feedback";
        eh.x = static_cast<int>(ParamId::echoTime);
        eh.y = static_cast<int>(ParamId::echoFeedback);
        eh.shown = [&ctx] { return !flagOf(ctx, ParamId::echoSync); };
        eh.place = [&ctx](bool played) {
            const float tm = played ? ctx.model.played(static_cast<int>(ParamId::echoTime))
                                    : ctx.model.restParams()[ParamId::echoTime];
            const float fb = played ? ctx.model.played(static_cast<int>(ParamId::echoFeedback))
                                    : ctx.model.restParams()[ParamId::echoFeedback];
            return visage::Point{toNormalized(spec(ParamId::echoTime), tm), std::clamp(fb / 0.92f, 0.0f, 1.0f)};
        };
        eh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::echoTime, fromNormalized(spec(ParamId::echoTime), std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::echoFeedback, std::clamp(u.y * 0.92f, 0.0f, 0.92f));
        };
        g.addHandle(std::move(eh));
    }
    {
        Graph::Handle sh;
        sh.name = "Diffusion · Feedback";
        sh.x = static_cast<int>(ParamId::echoDiffusion);
        sh.y = static_cast<int>(ParamId::echoFeedback);
        sh.shown = [&ctx] { return flagOf(ctx, ParamId::echoSync); };
        sh.place = [&ctx](bool played) {
            const float diff = played ? ctx.model.played(static_cast<int>(ParamId::echoDiffusion))
                                      : ctx.model.restParams()[ParamId::echoDiffusion];
            const float fb = played ? ctx.model.played(static_cast<int>(ParamId::echoFeedback))
                                    : ctx.model.restParams()[ParamId::echoFeedback];
            return visage::Point{std::clamp(diff, 0.0f, 1.0f), std::clamp(fb / 0.92f, 0.0f, 1.0f)};
        };
        sh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::echoDiffusion, std::clamp(u.x, 0.0f, 1.0f));
            ctx.model.set(ParamId::echoFeedback, std::clamp(u.y * 0.92f, 0.0f, 0.92f));
        };
        g.addHandle(std::move(sh));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::chorusMix));
        k.add(ctx.model.get(ParamId::chorusDepth));
        k.add(ctx.model.get(ParamId::phaserMix));
        k.add(ctx.model.get(ParamId::phaserRate));
        k.add(ctx.model.get(ParamId::echoMix));
        k.add(ctx.model.get(ParamId::echoTime));
        k.add(ctx.model.get(ParamId::echoFeedback));
        k.add(ctx.model.get(ParamId::echoDiffusion));
        k.add(ctx.model.get(ParamId::echoDamp));
        k.add(ctx.model.get(ParamId::echoSync));
        k.add(ctx.model.get(ParamId::echoDiv));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const float cMix = std::clamp(played[ParamId::chorusMix], 0.0f, 1.0f);
        const float pMix = std::clamp(played[ParamId::phaserMix], 0.0f, 1.0f);
        const float eMix = std::clamp(played[ParamId::echoMix], 0.0f, 1.0f);
        const float eFb = std::clamp(played[ParamId::echoFeedback], 0.0f, 0.92f);
        const float eDiff = std::clamp(played[ParamId::echoDiffusion], 0.0f, 1.0f);
        const float eDamp = std::clamp(played[ParamId::echoDamp], 0.0f, 1.0f);
        const bool synced = played.on(ParamId::echoSync);
        const int divIdx = played.choice(ParamId::echoDiv);

        char cap[112];
        if (synced) {
            std::snprintf(cap, sizeof cap, "ENS %.0f%%  ·  PHS %.0f%%  ·  ECHO %s %.0f%%  ·  DRAG DIFF / FB",
                          static_cast<double>(cMix * 100.0f), static_cast<double>(pMix * 100.0f),
                          upper(choices::echoDiv[static_cast<std::size_t>(divIdx)]).c_str(),
                          static_cast<double>(eMix * 100.0f));
        } else {
            std::snprintf(cap, sizeof cap, "ENS %.0f%%  ·  PHS %.0f%%  ·  ECHO %.0fms %.0f%%  ·  DRAG TIME / FB",
                          static_cast<double>(cMix * 100.0f), static_cast<double>(pMix * 100.0f),
                          static_cast<double>(played[ParamId::echoTime]), static_cast<double>(eMix * 100.0f));
        }
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        hline(canvas, px0, py0 + ph, pw, graph.px(1.0f), t.inkA(0.10f));

        // Visualize 3-phase ensemble & phaser shimmer ribbons across the backdrop
        if (cMix > 0.01f || pMix > 0.01f) {
            constexpr int kW = 72;
            for (int phIdx = 0; phIdx < 3; ++phIdx) {
                float ox = 0.0f, oy = 0.0f;
                const float off = static_cast<float>(phIdx) * 2.094395f;
                canvas.setColor(hba::ui::colour::withAlpha(phIdx == 1 ? cyanLight() : prismLight(),
                                                           0.10f + 0.28f * std::max(cMix, pMix)));
                for (int i = 0; i < kW; ++i) {
                    const float u = static_cast<float>(i) / static_cast<float>(kW - 1);
                    const float wave = 0.5f + 0.35f * std::sin(u * 12.566f + off);
                    const float x = px0 + u * pw;
                    const float y = py0 + ph * (0.18f + 0.62f * wave);
                    if (i > 0)
                        canvas.segment(ox, oy, x, y, graph.px(1.1f), true);
                    ox = x;
                    oy = y;
                }
            }
        }

        // Visualize 8 Hadamard echo taps & sculpted diffusion shimmer envelope
        const double divQ = kEchoDivQuarters[static_cast<std::size_t>(divIdx)];
        const float syncNorm =
            0.24f + 0.52f * std::clamp(static_cast<float>(std::log2(std::max(0.25, divQ) / 0.25) / 4.0), 0.0f, 1.0f);
        const float baseSpacing =
            synced ? syncNorm
                   : std::clamp(toNormalized(spec(ParamId::echoTime), played[ParamId::echoTime]), 0.22f, 0.82f);
        float amp = std::max(0.28f, 0.25f + 0.75f * eMix);
        float envPrevX = 0.0f, envPrevY = 0.0f;
        for (int tap = 0; tap < 12; ++tap) {
            const float x = px0 + (0.05f + static_cast<float>(tap) * baseSpacing * 0.15f) * pw;
            if (x > px0 + pw - graph.px(6.0f))
                break;
            const float visAmp = std::pow(std::clamp(amp, 0.02f, 1.0f), 0.72f);
            const float hBar =
                std::clamp(visAmp * (1.0f - 0.28f * eDamp * (static_cast<float>(tap) / 12.0f)), 0.06f, 0.94f) * ph *
                0.86f;
            const float topY = py0 + ph - hBar;
            const unsigned col = hba::ui::colour::lerpArgb(prismLight(), cyanLight(),
                                                           std::clamp(static_cast<float>(tap) / 9.0f, 0.0f, 1.0f));
            if (tap > 0) {
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.28f + 0.34f * eDiff));
                canvas.segment(envPrevX, envPrevY, x, topY, graph.px(1.35f), true);
            }
            envPrevX = x;
            envPrevY = topY;
            if (eDiff > 0.04f) {
                const float haloW = graph.px(6.0f + 18.0f * eDiff);
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.14f + 0.12f * eDiff));
                canvas.roundedRectangle(x - haloW * 0.5f, py0 + ph - hBar * 0.88f, haloW, hBar * 0.88f, graph.px(3.5f));
            }
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.42f + 0.54f * visAmp));
            canvas.roundedRectangle(x - graph.px(1.8f), topY, graph.px(3.6f), hBar, graph.px(1.8f));
            amp *= std::clamp(0.46f + 0.50f * eFb, 0.46f, 0.92f);
        }
    };

    // 5 clean compact Space & Output detail tapes right beneath the Space Graph (across kCentreW = 488 px)
    constexpr float kSubW = 91.0f;
    constexpr float kSubPitch = 99.2f;
    constexpr float kSubY = 214.0f;
    p.value(ParamId::chorusRate, "ENS RATE", kCentreX, kSubY, kSubW);
    p.value(ParamId::phaserFeedback, "PHS FB", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::echoDiffusion, "DIFFUSE", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::echoDamp, "DAMP", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::ceiling, "CEILING", kCentreX + 4.0f * kSubPitch, kSubY, kSubW).setRelevant([&ctx] {
        return flagOf(ctx, ParamId::limit);
    });

    p.valueAt(ParamId::chorusMix, "ENSEMBLE", 0, 0);
    p.valueAt(ParamId::chorusDepth, "ENS DEPTH", 1, 0);
    p.valueAt(ParamId::phaserMix, "PHASER", 0, 1);
    p.valueAt(ParamId::phaserRate, "PHASER RATE", 1, 1);
    p.valueAt(ParamId::echoMix, "ECHO MIX", 0, 2);
    auto& echoTimeTape = p.valueAt(ParamId::echoTime, "ECHO TIME", 1, 2);
    echoTimeTape.setRelevant([&ctx] { return !flagOf(ctx, ParamId::echoSync); });
    p.valueAt(ParamId::echoFeedback, "ECHO FB", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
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
        addPage(oscAPage(ctx));
        addPage(oscBPage(ctx));
        addPage(filter1Page(ctx));
        addPage(filter2Page(ctx));
        addPage(envelopesPage(ctx));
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

} // namespace hl::ui
