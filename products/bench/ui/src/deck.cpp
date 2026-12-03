// SPDX-License-Identifier: AGPL-3.0-or-later
// Bench Deck (281 px): 6 Workbench pages (Split, Lane A, Lane B, Lane C, Drawable LUT Lab, Master)
// + 6 unified studio Motion modulators + 32-slot Matrix + Per-Route Responses + Preset Library.
// Every linear response picture (3-Band LR4, LR4 Mono Sub Shield, Post SVF + Bilinear Tilt,
// 14-Pole Z-Plane, and Drawable LUT-ADAA2 transfer curve) shares bn::law with the real engine!
#include "panels.h"

#include "bn/dsp_law.h"
#include "bn/lut_adaa.h"

#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace bn::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::handle;
using hba::kit::handleX;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

constexpr int kCurvePts = 128;

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
int choiceIndex(Context& ctx, ParamId id) { return static_cast<int>(std::lround(ctx.model.get(id))); }
float playedOr(Context& ctx, ParamId id, bool played) { return played ? ctx.model.effective(id) : ctx.model.get(id); }

std::function<float(float)> unitOn(Axis axis) {
    return [axis](float v) { return axis.unit(v); };
}
std::function<float(float)> valueOn(Axis axis) {
    return [axis](float u) { return axis.value(u); };
}

// ---------------------------------------------------------------------------------------------
// 0. Split Page: 4-Mode Phase-Coherent Structural Splitter (exact LR4 / STN raised-cosine masks)
std::unique_ptr<Page> splitPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "WORKBENCH  \xc2\xb7  STRUCTURAL SPLITTER",
                                       [&ctx] { return choiceOf(ctx, ParamId::splitMode); });
    Page& p = *page;
    p.setRole("Phase-coherent 3-way decomposition with exact unity reconstruction across all 4 modes.");
    p.tokens(ParamId::splitMode, "SPLIT MODE", 10.5f, 10.0f);
    p.tokens(ParamId::quality, "QUALITY & OVERSAMPLING", 10.2f, 10.0f);

    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 14.0f, 20.0f);
    const auto traceA = std::make_shared<Trace>();
    const auto traceB = std::make_shared<Trace>();
    const auto traceC = std::make_shared<Trace>();
    const Axis freqAxis{30.0f, 18000.0f, true};
    const Axis dbAxis{-36.0f, 6.0f};

    g.onPaint = [&ctx, traceA, traceB, traceC, freqAxis, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const auto mode = static_cast<SplitMode>(std::clamp(choiceIndex(ctx, ParamId::splitMode), 0, 3));
        const float lowHz = playedOr(ctx, ParamId::splitLowHz, graph.sounding());
        const float highHz = playedOr(ctx, ParamId::splitHighHz, graph.sounding());
        const float focus = playedOr(ctx, ParamId::splitFocus, graph.sounding());

        if (mode == SplitMode::stn) {
            const Axis ratioAxis{0.0f, 1.0f};
            const Axis maskAxis{0.0f, 1.0f};
            char cap[96];
            std::snprintf(cap, sizeof cap,
                          "3-WAY FUZZY STN MASKS  \xc2\xb7  FOCUS %.0f%%  \xc2\xb7  mS + mT + mN = 1.000",
                          focus * 100.0f);
            hba::kit::drawCaption(canvas, graph, cap);
            hba::kit::drawGrid(canvas, graph, ratioAxis,
                               {{0.25f, "0.25", false}, {0.5f, "0.50", true}, {0.75f, "0.75", false}}, maskAxis,
                               {{0.25f, "25%", false}, {0.5f, "50%", true}, {0.75f, "75%", false}});
            std::array<float, kCurvePts> sPts{}, tPts{}, nPts{};
            for (int i = 0; i < kCurvePts; ++i) {
                const float r = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
                const auto m = law::stnFuzzyMasks(r, 1.0f - r, focus);
                sPts[static_cast<std::size_t>(i)] = m[0];
                tPts[static_cast<std::size_t>(i)] = m[1];
                nPts[static_cast<std::size_t>(i)] = m[2];
            }
            traceC->set(nPts, 0.0f, 1.0f);
            traceC->draw(canvas, graph, Look::ghost, 0.0f);
            traceB->set(tPts, 0.0f, 1.0f);
            traceB->draw(canvas, graph, Look::ink, 0.0f);
            traceA->set(sPts, 0.0f, 1.0f);
            traceA->draw(canvas, graph, Look::light, 0.0f);
            return;
        }

        char cap[96];
        if (mode == SplitMode::threeBand)
            std::snprintf(cap, sizeof cap, "EXACT BILINEAR LR4  \xc2\xb7  %.0f Hz / %.0f Hz  \xc2\xb7  SUM 0.00 dB",
                          lowHz, highHz);
        else if (mode == SplitMode::msSub)
            std::snprintf(cap, sizeof cap, "LR4 SUB + MID/SIDE  \xc2\xb7  SUB SPLIT %.0f Hz", lowHz);
        else
            std::snprintf(cap, sizeof cap, "3-BUS PARALLEL  \xc2\xb7  NORMALIZED UNITY SUM (0.00 dB)");
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(30.0f, 18000.0f), dbAxis,
                           {{-24.0f, "-24", false}, {-12.0f, "-12", false}, {0.0f, "0 dB", true}});

        std::array<float, kCurvePts> pA{}, pB{}, pC{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const double hz = freqAxis.value(u);
            if (mode == SplitMode::threeBand) {
                const auto resp = law::threeBandResponses(hz, lowHz, highHz, v.sampleRate);
                pA[static_cast<std::size_t>(i)] =
                    static_cast<float>(20.0 * std::log10(std::max(std::abs(resp[0]), 1.0e-4)));
                pB[static_cast<std::size_t>(i)] =
                    static_cast<float>(20.0 * std::log10(std::max(std::abs(resp[1]), 1.0e-4)));
                pC[static_cast<std::size_t>(i)] =
                    static_cast<float>(20.0 * std::log10(std::max(std::abs(resp[2]), 1.0e-4)));
            } else if (mode == SplitMode::msSub) {
                const double lp = std::abs(law::lr4Lp(hz, law::clampSplitLowHz(lowHz, v.sampleRate), v.sampleRate));
                const double hp = std::abs(law::lr4Hp(hz, law::clampSplitLowHz(lowHz, v.sampleRate), v.sampleRate));
                pA[static_cast<std::size_t>(i)] = static_cast<float>(20.0 * std::log10(std::max(lp, 1.0e-4)));
                pB[static_cast<std::size_t>(i)] = static_cast<float>(20.0 * std::log10(std::max(hp, 1.0e-4)));
                pC[static_cast<std::size_t>(i)] = static_cast<float>(20.0 * std::log10(std::max(hp, 1.0e-4)));
            } else {
                // Normalized 1/3 (-9.54 dB) per bus; all 3 buses sum to exact 0.00 dB unity.
                constexpr float kThirdDb = -9.542425f;
                pA[static_cast<std::size_t>(i)] = kThirdDb;
                pB[static_cast<std::size_t>(i)] = kThirdDb;
                pC[static_cast<std::size_t>(i)] = kThirdDb;
            }
        }
        traceC->set(pC, dbAxis.min, dbAxis.max);
        traceC->draw(canvas, graph, Look::ghost, 0.0f);
        traceB->set(pB, dbAxis.min, dbAxis.max);
        traceB->draw(canvas, graph, Look::ink, 0.0f);
        traceA->set(pA, dbAxis.min, dbAxis.max);
        traceA->draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::splitMode) * 19.0f + ctx.model.get(ParamId::splitLowHz) * 0.05f +
               ctx.model.get(ParamId::splitHighHz) * 0.01f + ctx.model.get(ParamId::splitFocus) * 11.0f;
    };

    auto hFocus = handleX(ctx.model, "Split Focus", ParamId::splitFocus);
    hFocus.place = [&ctx](bool played) -> visage::Point {
        if (choiceIndex(ctx, ParamId::splitMode) != static_cast<int>(SplitMode::stn))
            return {-2.0f, -2.0f};
        const float f = std::clamp(playedOr(ctx, ParamId::splitFocus, played), 0.0f, 1.0f);
        const float midKnee = 0.73f + 0.11f * f;
        return {midKnee, 0.5f};
    };
    hFocus.pick = [&ctx](visage::Point u) {
        const float f = std::clamp((u.x - 0.73f) / 0.11f, 0.0f, 1.0f);
        ctx.model.set(ParamId::splitFocus, f);
    };
    g.addHandle(std::move(hFocus));

    auto hLo = handleX(ctx.model, "Low Split", ParamId::splitLowHz);
    hLo.place = [&ctx, freqAxis, dbAxis](bool played) -> visage::Point {
        const int sm = choiceIndex(ctx, ParamId::splitMode);
        if (sm != static_cast<int>(SplitMode::threeBand) && sm != static_cast<int>(SplitMode::msSub))
            return {-2.0f, -2.0f};
        return {freqAxis.unit(playedOr(ctx, ParamId::splitLowHz, played)), dbAxis.unit(-6.0f)};
    };
    hLo.pick = [&ctx, freqAxis](visage::Point u) {
        ctx.model.set(ParamId::splitLowHz, clampToRange(spec(ParamId::splitLowHz), freqAxis.value(u.x)));
    };
    g.addHandle(std::move(hLo));

    auto hHi = handleX(ctx.model, "High Split", ParamId::splitHighHz);
    hHi.place = [&ctx, freqAxis, dbAxis](bool played) -> visage::Point {
        if (choiceIndex(ctx, ParamId::splitMode) != static_cast<int>(SplitMode::threeBand))
            return {-2.0f, -2.0f};
        return {freqAxis.unit(playedOr(ctx, ParamId::splitHighHz, played)), dbAxis.unit(-6.0f)};
    };
    hHi.pick = [&ctx, freqAxis](visage::Point u) {
        ctx.model.set(ParamId::splitHighHz, clampToRange(spec(ParamId::splitHighHz), freqAxis.value(u.x)));
    };
    g.addHandle(std::move(hHi));

    p.valueAt(ParamId::splitFocus, "SPLIT FOCUS", 0, 0).setRelevant([&ctx] {
        return choiceIndex(ctx, ParamId::splitMode) == static_cast<int>(SplitMode::stn);
    });
    p.valueAt(ParamId::busFeedback, "BUS FEEDBACK", 1, 0);
    p.valueAt(ParamId::splitLowHz, "LOW SPLIT", 0, 1).setRelevant([&ctx] {
        const int sm = choiceIndex(ctx, ParamId::splitMode);
        return sm == static_cast<int>(SplitMode::threeBand) || sm == static_cast<int>(SplitMode::msSub);
    });
    p.valueAt(ParamId::splitHighHz, "HIGH SPLIT", 1, 1).setRelevant([&ctx] {
        return choiceIndex(ctx, ParamId::splitMode) == static_cast<int>(SplitMode::threeBand);
    });
    p.valueAt(ParamId::perfX, "MORPH X", 0, 2);
    p.valueAt(ParamId::perfY, "MORPH Y", 1, 2);
    p.valueAt(ParamId::mix, "MIX", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 1..3. Lane A / Lane B / Lane C Inspector Pages
std::unique_ptr<Page> lanePage(Context& ctx, int lane) {
    const char letter = static_cast<char>('A' + lane);
    const std::string eyebrow = std::string("MODULAR LANE ") + letter;
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, lane] {
        const auto mode = static_cast<SplitMode>(std::clamp(choiceIndex(ctx, ParamId::splitMode), 0, 3));
        return std::string(laneRoleName(mode, lane));
    });
    Page& p = *page;

    const ParamId mod1 = laneModParam(lane, 0);
    const ParamId amt1 = laneAmtParam(lane, 0);
    const ParamId tone1 = laneToneParam(lane, 0);
    const ParamId char1 = laneCharParam(lane, 0);
    const ParamId mod2 = laneModParam(lane, 1);
    const ParamId amt2 = laneAmtParam(lane, 1);
    const ParamId tone2 = laneToneParam(lane, 1);
    const ParamId char2 = laneCharParam(lane, 1);
    const ParamId gain = laneGainParam(lane);
    const ParamId width = laneWidthParam(lane);
    const ParamId mute = laneMuteParam(lane);
    const ParamId solo = laneSoloParam(lane);

    p.chooser(mod1, "SLOT 1 MODULE");
    p.chooser(mod2, "SLOT 2 MODULE");
    p.toggle(mute, "Mute Lane");
    p.toggle(solo, "Solo Lane");

    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 14.0f, 20.0f);
    const auto trace1 = std::make_shared<Trace>();
    const auto trace2 = std::make_shared<Trace>();
    const Axis unitAxis{0.0f, 1.0f};
    const Axis freqAxis{35.0f, 16000.0f, true};
    const Axis dbAxis{-24.0f, 24.0f};

    g.onPaint = [&ctx, lane, mod1, amt1, tone1, char1, mod2, amt2, tone2, char2, trace1, trace2, unitAxis, freqAxis,
                 dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const auto k1 = static_cast<ModuleKind>(std::clamp(choiceIndex(ctx, mod1), 0, 11));
        const auto k2 = static_cast<ModuleKind>(std::clamp(choiceIndex(ctx, mod2), 0, 11));
        const float a1 = playedOr(ctx, amt1, graph.sounding());
        const float t1 = playedOr(ctx, tone1, graph.sounding());
        const float c1 = playedOr(ctx, char1, graph.sounding());
        const float a2 = playedOr(ctx, amt2, graph.sounding());
        const float t2 = playedOr(ctx, tone2, graph.sounding());
        const float c2 = playedOr(ctx, char2, graph.sounding());
        const auto lbl1 = moduleLabels(k1);
        const auto lbl2 = moduleLabels(k2);

        char cap[192];
        if (k2 == ModuleKind::bypass) {
            std::snprintf(cap, sizeof cap, "1: %.*s (%.*s / %.*s / %.*s)  \xe2\x86\x92  2: Bypass",
                          static_cast<int>(kModuleChoices[static_cast<std::size_t>(k1)].size()),
                          kModuleChoices[static_cast<std::size_t>(k1)].data(), static_cast<int>(lbl1.amt.size()),
                          lbl1.amt.data(), static_cast<int>(lbl1.tone.size()), lbl1.tone.data(),
                          static_cast<int>(lbl1.character.size()), lbl1.character.data());
        } else {
            std::snprintf(cap, sizeof cap, "1: %.*s (%.*s/%.*s/%.*s)  \xe2\x86\x92  2: %.*s (%.*s/%.*s/%.*s)",
                          static_cast<int>(kModuleChoices[static_cast<std::size_t>(k1)].size()),
                          kModuleChoices[static_cast<std::size_t>(k1)].data(), static_cast<int>(lbl1.amt.size()),
                          lbl1.amt.data(), static_cast<int>(lbl1.tone.size()), lbl1.tone.data(),
                          static_cast<int>(lbl1.character.size()), lbl1.character.data(),
                          static_cast<int>(kModuleChoices[static_cast<std::size_t>(k2)].size()),
                          kModuleChoices[static_cast<std::size_t>(k2)].data(), static_cast<int>(lbl2.amt.size()),
                          lbl2.amt.data(), static_cast<int>(lbl2.tone.size()), lbl2.tone.data(),
                          static_cast<int>(lbl2.character.size()), lbl2.character.data());
        }
        hba::kit::drawCaption(canvas, graph, cap);

        const double osRate = std::max(8000.0, v.sampleRate) * static_cast<double>(std::max(1, v.osFactor));

        // If Slot 1 (or Slot 2 when Slot 1 bypassed) is LUT-ADAA, draw exact LUT static transfer!
        const bool showLut = (k1 == ModuleKind::lutAdaa) || (k1 == ModuleKind::bypass && k2 == ModuleKind::lutAdaa);
        if (showLut) {
            const Axis biAxis{-1.0f, 1.0f};
            hba::kit::drawGrid(canvas, graph, biAxis,
                               {{-0.5f, "-0.5", false}, {0.0f, "0", true}, {0.5f, "+0.5", false}}, biAxis,
                               {{-0.5f, "-0.5", false}, {0.0f, "0", true}, {0.5f, "+0.5", false}});
            LutAdaa2Table table;
            table.build(ctx.model.lutCurve());
            const float useA = (k1 == ModuleKind::lutAdaa) ? a1 : a2;
            const float useT = (k1 == ModuleKind::lutAdaa) ? t1 : t2;
            const float useC = (k1 == ModuleKind::lutAdaa) ? c1 : c2;
            const float cDrive = playedOr(ctx, ParamId::curveDrive, graph.sounding());
            std::array<float, kCurvePts> linPts{}, lutPts{};
            for (int i = 0; i < kCurvePts; ++i) {
                const double u = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(kCurvePts - 1);
                linPts[static_cast<std::size_t>(i)] = static_cast<float>(u);
                lutPts[static_cast<std::size_t>(i)] =
                    static_cast<float>(law::lutStaticTransfer(table, u, useA, useT, useC, cDrive));
            }
            trace2->set(linPts, -1.0f, 1.0f);
            trace2->draw(canvas, graph, Look::ghost, 0.5f);
            trace1->set(lutPts, -1.0f, 1.0f);
            trace1->draw(canvas, graph, Look::light, 0.5f);
            return;
        }

        // If Z-Plane is in either slot, draw exact 14-pole Z-Plane analytical frequency response at osRate!
        const bool showZPlane = (k1 == ModuleKind::zPlane) || (k2 == ModuleKind::zPlane);
        if (showZPlane) {
            const float zM = (k1 == ModuleKind::zPlane) ? a1 : a2;
            const float zS = (k1 == ModuleKind::zPlane) ? t1 : t2;
            const float zR = (k1 == ModuleKind::zPlane) ? c1 : c2;
            hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(35.0f, 16000.0f), dbAxis,
                               {{-12.0f, "-12", false}, {0.0f, "0 dB", true}, {12.0f, "+12", false}});
            std::array<float, kCurvePts> zPts{};
            for (int i = 0; i < kCurvePts; ++i) {
                const double hz = freqAxis.value(static_cast<float>(i) / static_cast<float>(kCurvePts - 1));
                zPts[static_cast<std::size_t>(i)] = static_cast<float>(law::zPlaneMagDb(hz, zM, zS, zR, osRate));
            }
            trace1->set(zPts, dbAxis.min, dbAxis.max);
            trace1->draw(canvas, graph, Look::light, dbAxis.unit(0.0f));
            return;
        }

        // Exact analytical small-signal responses for Post-P1 Ladder / Talking Bank and 12-Pole Phaser at osRate.
        const bool showPostP1 = (k1 == ModuleKind::postP1) || (k1 == ModuleKind::bypass && k2 == ModuleKind::postP1);
        const bool showPhaser =
            (k1 == ModuleKind::phaser12) || (k1 == ModuleKind::bypass && k2 == ModuleKind::phaser12);
        if (showPostP1 || showPhaser) {
            const float uA = (k1 != ModuleKind::bypass) ? a1 : a2;
            const float uT = (k1 != ModuleKind::bypass) ? t1 : t2;
            const float uC = (k1 != ModuleKind::bypass) ? c1 : c2;
            hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(35.0f, 16000.0f), dbAxis,
                               {{-12.0f, "-12", false}, {0.0f, "0 dB", true}, {12.0f, "+12", false}});
            std::array<float, kCurvePts> rPts{};
            for (int i = 0; i < kCurvePts; ++i) {
                const double hz = freqAxis.value(static_cast<float>(i) / static_cast<float>(kCurvePts - 1));
                rPts[static_cast<std::size_t>(i)] = static_cast<float>(
                    showPostP1 ? law::postP1MagDb(hz, uA, uT, uC, osRate) : law::phaser12MagDb(hz, uA, uT, uC, osRate));
            }
            trace1->set(rPts, dbAxis.min, dbAxis.max);
            trace1->draw(canvas, graph, Look::light, dbAxis.unit(0.0f));
            return;
        }

        // Honest live lane spectrum display for time-domain / nonlinear processors (no decorative mock curves).
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(35.0f, 16000.0f), unitAxis,
                           {{0.25f, "25%", false}, {0.5f, "50%", true}, {0.75f, "75%", false}});
        const auto& laneSpec = (lane == 0) ? v.specA : (lane == 1 ? v.specB : v.specC);
        std::array<float, kCurvePts> specPts{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const int idx =
                std::clamp(static_cast<int>(u * static_cast<float>(kSpectrumBins - 1)), 0, kSpectrumBins - 1);
            specPts[static_cast<std::size_t>(i)] = laneSpec[static_cast<std::size_t>(idx)];
        }
        trace1->set(specPts, 0.0f, 1.0f);
        trace1->draw(canvas, graph, Look::light, 0.0f);
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx, mod1, mod2, amt1, tone1, char1, amt2, tone2, char2] {
        return ctx.model.get(mod1) * 19.0f + ctx.model.get(mod2) * 23.0f + ctx.model.get(amt1) * 3.0f +
               ctx.model.get(tone1) * 5.0f + ctx.model.get(char1) * 7.0f + ctx.model.get(amt2) * 11.0f +
               ctx.model.get(tone2) * 13.0f + ctx.model.get(char2) * 17.0f + ctx.model.get(ParamId::quality) * 29.0f +
               ctx.model.get(ParamId::curveDrive) * 31.0f + static_cast<float>(ctx.model.lutRevision()) * 2.0f;
    };

    auto h = handle(ctx.model, "Slot 1 Tone / Amt", tone1, amt1);
    h.xUnit = unitOn(unitAxis);
    h.xValue = valueOn(unitAxis);
    h.yUnit = unitOn(unitAxis);
    h.yValue = valueOn(unitAxis);
    g.addHandle(std::move(h));

    const auto slot1Active = [&ctx, mod1] { return choiceIndex(ctx, mod1) != 0; };
    const auto slot2Active = [&ctx, mod2] { return choiceIndex(ctx, mod2) != 0; };

    p.valueAt(amt1, "SLOT 1 AMT", 0, 0).setRelevant(slot1Active);
    p.valueAt(amt2, "SLOT 2 AMT", 1, 0).setRelevant(slot2Active);
    p.valueAt(tone1, "SLOT 1 TONE", 0, 1).setRelevant(slot1Active);
    p.valueAt(tone2, "SLOT 2 TONE", 1, 1).setRelevant(slot2Active);
    p.valueAt(char1, "SLOT 1 CHAR", 0, 2).setRelevant(slot1Active);
    p.valueAt(char2, "SLOT 2 CHAR", 1, 2).setRelevant(slot2Active);
    p.valueAt(gain, "LANE GAIN", 0, 3);
    p.valueAt(width, "LANE WIDTH", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 4. Interactive Drawable Poly-ADAA2 Transfer Curve Canvas for the LUT Lab Page
class LutLabCanvas final : public Panel {
  public:
    explicit LutLabCanvas(Context& ctx) : Panel(ctx) {}

    void tick() override {
        const auto& v = context_.model.visuals();
        const float key = static_cast<float>(context_.model.lutRevision()) * 17.0f +
                          context_.model.get(ParamId::curveDrive) * 7.0f +
                          (v.sounding ? (v.lutProbeIn * 31.0f + v.lutProbeOut * 29.0f) : 0.0f);
        if (std::abs(key - lastKey_) > 1.0e-4f || v.sounding != lastSounding_) {
            lastKey_ = key;
            lastSounding_ = v.sounding;
            redraw();
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int hit = hitPoint(e.position.x, e.position.y);
        if (hit != hoverPt_) {
            hoverPt_ = hit;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverPt_ = -1;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragPt_ >= 0)
            return;
        auto curve = context_.model.lutCurve();
        if (curve.empty())
            curve = straightMap(true);
        const int hit = hitPoint(e.position.x, e.position.y);

        if (e.isRightButton()) {
            // Right-click cycles segment mode (smooth -> line -> hold) on nearest segment.
            const float nx = toNormX(e.position.x);
            int segIdx = 0;
            for (int i = 0; i < curve.count - 1; ++i)
                if (curve.points[static_cast<std::size_t>(i)].x <= nx)
                    segIdx = i;
            if (segIdx >= 0 && segIdx < curve.count) {
                context_.model.beginLutEdit();
                auto& s = curve.points[static_cast<std::size_t>(segIdx)].segment;
                s = (s == Segment::smooth) ? Segment::line : (s == Segment::line ? Segment::hold : Segment::smooth);
                context_.model.setLutCurve(curve);
                context_.model.endLutEdit();
                redraw();
            }
            return;
        }
        if (!e.isLeftButton())
            return;

        if (e.repeat_click_count >= 2) {
            if (hit > 0 && hit < curve.count - 1 && curve.count > 2) {
                // Double-click interior point removes it.
                context_.model.beginLutEdit();
                for (int i = hit; i < curve.count - 1; ++i)
                    curve.points[static_cast<std::size_t>(i)] = curve.points[static_cast<std::size_t>(i + 1)];
                --curve.count;
                context_.model.setLutCurve(curve);
                context_.model.endLutEdit();
                dragPt_ = -1;
                hoverPt_ = -1;
                redraw();
                return;
            }
            if (hit < 0 && curve.count < kMaxMapPoints) {
                // Double-click empty plot inserts a smooth breakpoint at cursor.
                dragStartCurve_ = curve;
                context_.model.beginLutEdit();
                const int added =
                    addMapPoint(curve, CurvePoint{toNormX(e.position.x), toBiY(e.position.y), 0.0f, Segment::smooth});
                context_.model.setLutCurve(curve);
                dragPt_ = added;
                hoverPt_ = added;
                redraw();
                return;
            }
        }

        if (hit >= 0) {
            dragStartCurve_ = curve;
            context_.model.beginLutEdit();
            dragPt_ = hit;
            hoverPt_ = hit;
            redraw();
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragPt_ < 0)
            return;
        auto curve = context_.model.lutCurve();
        if (dragPt_ >= curve.count)
            return;
        const auto idx = static_cast<std::size_t>(dragPt_);
        const float y = toBiY(e.position.y);
        if (dragPt_ == 0) {
            curve.points[0].x = 0.0f;
            curve.points[0].y = y;
        } else if (dragPt_ == curve.count - 1) {
            curve.points[idx].x = 1.0f;
            curve.points[idx].y = y;
        } else {
            const float lo = curve.points[idx - 1].x + 0.015f;
            const float hi = curve.points[idx + 1].x - 0.015f;
            curve.points[idx].x = std::clamp(toNormX(e.position.x), lo, std::max(lo, hi));
            curve.points[idx].y = y;
        }
        context_.model.setLutCurve(curve);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (dragPt_ < 0)
            return;
        if (e.isCancelled() && !dragStartCurve_.empty())
            context_.model.setLutCurve(dragStartCurve_);
        context_.model.endLutEdit();
        dragPt_ = -1;
        redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float w = width();
        const float h = height();
        const float r = context_.px(5.0f);

        canvas.setColor(0xff0b0b0eu);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, 1.0f);

        const float padL = context_.px(34.0f);
        const float padR = context_.px(16.0f);
        const float padT = context_.px(24.0f);
        const float padB = context_.px(22.0f);
        const float pw = std::max(10.0f, w - padL - padR);
        const float ph = std::max(10.0f, h - padT - padB);

        const auto mapX = [&](float nx) { return padL + std::clamp(nx, 0.0f, 1.0f) * pw; };
        const auto mapY = [&](float by) { return padT + (0.5f - 0.5f * std::clamp(by, -1.0f, 1.0f)) * ph; };

        const auto curve = context_.model.lutCurve();
        char cap[112];
        std::snprintf(cap, sizeof cap, "POLY-ADAA2 LUT  \xc2\xb7  %d POINTS  \xc2\xb7  EXACT F1/F2 ANTIDERIVATIVE",
                      curve.count);
        caps(canvas, context_, cap, padL, context_.px(7.0f), context_.px(10.0f), 0.62f, 8.8f);

        // Grid at -0.5, 0, +0.5 on both axes
        for (float g : {-0.5f, 0.0f, 0.5f}) {
            const bool zero = std::abs(g) < 1e-3f;
            const float gx = mapX(0.5f + 0.5f * g);
            const float gy = mapY(g);
            vline(canvas, gx, padT, ph, 1.0f, t.inkA(zero ? 0.16f : 0.055f));
            hline(canvas, padL, gy, pw, 1.0f, t.inkA(zero ? 0.16f : 0.055f));
        }
        caps(canvas, context_, "+1", context_.px(8.0f), padT - context_.px(4.0f), context_.px(9.5f), 0.34f, 8.2f);
        caps(canvas, context_, "0", context_.px(12.0f), mapY(0.0f) - context_.px(5.0f), context_.px(9.5f), 0.42f, 8.2f);
        caps(canvas, context_, "-1", context_.px(8.0f), padT + ph - context_.px(8.0f), context_.px(9.5f), 0.34f, 8.2f);
        caps(canvas, context_, "-1.0 IN", padL, padT + ph + context_.px(5.0f), context_.px(9.5f), 0.34f, 8.2f);
        caps(canvas, context_, "+1.0 IN", padL + pw - context_.px(44.0f), padT + ph + context_.px(5.0f),
             context_.px(9.5f), 0.34f, 8.2f);

        // Identity y = x reference diagonal
        visage::Path diag;
        diag.moveTo(mapX(0.0f), mapY(-1.0f));
        diag.lineTo(mapX(1.0f), mapY(1.0f));
        canvas.setColor(t.inkA(0.14f));
        canvas.stroke(diag, 0.0f, 0.0f, w, h, 1.0f);

        // Exact compiled LutAdaa2Table curve
        LutAdaa2Table table;
        table.build(curve);
        visage::Path path;
        for (int i = 0; i <= 128; ++i) {
            const float nx = static_cast<float>(i) / 128.0f;
            const double u = 2.0 * static_cast<double>(nx) - 1.0;
            const float py = mapY(static_cast<float>(table.eval(u)));
            if (i == 0)
                path.moveTo(mapX(nx), py);
            else
                path.lineTo(mapX(nx), py);
        }
        canvas.setColor(t.accentA(0.96f));
        canvas.stroke(path, 0.0f, 0.0f, w, h, context_.px(2.1f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);

        // Live audio signal probe riding along the transfer curve
        if (v.sounding) {
            const float sx = mapX(0.5f + 0.5f * std::clamp(v.lutProbeIn, -1.0f, 1.0f));
            const float sy = mapY(static_cast<float>(table.eval(static_cast<double>(v.lutProbeIn))));
            const float pr = context_.px(6.5f);
            canvas.setColor(t.accentA(0.32f));
            canvas.circle(sx - pr * 1.6f, sy - pr * 1.6f, pr * 3.2f);
            canvas.setColor(t.inkA(0.96f));
            canvas.circle(sx - pr * 0.65f, sy - pr * 0.65f, pr * 1.3f);
        }

        // Draggable breakpoints
        for (int i = 0; i < curve.count; ++i) {
            const auto& pt = curve.points[static_cast<std::size_t>(i)];
            const float bx = mapX(pt.x);
            const float by = mapY(pt.y);
            const bool active = (i == hoverPt_ || i == dragPt_);
            const float br = context_.px(active ? 5.5f : 4.2f);
            canvas.setColor(0xff0b0b0eu);
            canvas.circle(bx - br, by - br, br * 2.0f);
            canvas.setColor(active ? t.inkA(0.98f) : t.accentA(0.95f));
            canvas.ring(bx - br, by - br, br * 2.0f, context_.px(1.8f));
        }
    }

  private:
    float toNormX(float pxPos) const {
        const float padL = context_.px(34.0f);
        const float padR = context_.px(16.0f);
        const float pw = std::max(10.0f, width() - padL - padR);
        return std::clamp((pxPos - padL) / pw, 0.0f, 1.0f);
    }
    float toBiY(float pyPos) const {
        const float padT = context_.px(24.0f);
        const float padB = context_.px(22.0f);
        const float ph = std::max(10.0f, height() - padT - padB);
        return std::clamp(1.0f - 2.0f * (pyPos - padT) / ph, -1.0f, 1.0f);
    }
    int hitPoint(float pxPos, float pyPos) const {
        const auto curve = context_.model.lutCurve();
        const float padL = context_.px(34.0f);
        const float padR = context_.px(16.0f);
        const float padT = context_.px(24.0f);
        const float padB = context_.px(22.0f);
        const float pw = std::max(10.0f, width() - padL - padR);
        const float ph = std::max(10.0f, height() - padT - padB);
        const float radius = context_.px(12.0f);
        int best = -1;
        float bestD2 = radius * radius;
        for (int i = 0; i < curve.count; ++i) {
            const auto& pt = curve.points[static_cast<std::size_t>(i)];
            const float bx = padL + pt.x * pw;
            const float by = padT + (0.5f - 0.5f * pt.y) * ph;
            const float dx = pxPos - bx;
            const float dy = pyPos - by;
            const float d2 = dx * dx + dy * dy;
            if (d2 < bestD2) {
                bestD2 = d2;
                best = i;
            }
        }
        return best;
    }

    int hoverPt_ = -1;
    int dragPt_ = -1;
    float lastKey_ = -1.0f;
    bool lastSounding_ = false;
    MapCurve dragStartCurve_{};
};

std::unique_ptr<Page> lutLabPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "DAFX 2025/26  \xc2\xb7  DRAWABLE LUT LAB",
                                       [] { return std::string("Poly-ADAA2"); });
    Page& p = *page;
    p.setRole("Drag points, double-click to add/delete, right-click to cycle Smooth/Line/Hold.");

    p.choices(
        [] {
            std::vector<std::string> items;
            for (const auto& name : kLutShapePresetNames)
                items.emplace_back(name);
            return items;
        },
        [&ctx] {
            const auto cur = ctx.model.lutCurve();
            for (int i = 0; i < static_cast<int>(LutShapePreset::count); ++i)
                if (cur == lutPresetCurve(static_cast<LutShapePreset>(i)))
                    return i;
            return -1;
        },
        [&ctx](int index) {
            if (index >= 0 && index < static_cast<int>(LutShapePreset::count)) {
                const auto target = lutPresetCurve(static_cast<LutShapePreset>(index));
                if (ctx.model.lutCurve() == target)
                    return;
                ctx.model.beginLutEdit();
                ctx.model.setLutCurve(target);
                ctx.model.endLutEdit();
            }
        },
        "SHAPER PRESETS", 10.5f, 10.0f);

    auto& editor = p.own<LutLabCanvas>(ctx);
    p.place(editor, kCentreX, kPlotTop, kCentreW, kPlotH);

    p.valueAt(ParamId::curveDrive, "LUT DRIVE", 0, 0);
    p.valueAt(ParamId::laneAAmt1, "LANE A AMT 1", 1, 0);
    p.valueAt(ParamId::laneATone1, "LANE A TONE 1", 0, 1);
    p.valueAt(ParamId::laneAChar1, "LANE A CHAR 1", 1, 1);
    p.valueAt(ParamId::perfX, "MORPH X", 0, 2);
    p.valueAt(ParamId::perfY, "MORPH Y", 1, 2);
    p.valueAt(ParamId::mix, "MIX", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 5. Master Page: Exact Bilinear Post-SVF + 1 kHz Tilt + LR4 Mono Sub Shield + Limiter
std::unique_ptr<Page> masterPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT BUS  \xc2\xb7  MASTER & GUARD",
                                       [&ctx] { return choiceOf(ctx, ParamId::filterMode); });
    Page& p = *page;
    p.tokens(ParamId::filterMode, "POST FILTER", 10.5f, 10.0f);
    p.toggle(ParamId::subShield, "LR4 Mono Sub Shield");
    p.toggle(ParamId::limit, "4\xc3\x97 True-Peak Limiter");
    p.tokens(ParamId::quality, "QUALITY", 10.2f, 10.0f);

    auto& g = p.display();
    g.setInsets(32.0f, 22.0f, 14.0f, 20.0f);
    const auto traceFilter = std::make_shared<Trace>();
    const auto traceSub = std::make_shared<Trace>();
    const Axis freqAxis{30.0f, 18000.0f, true};
    const Axis dbAxis{-24.0f, 18.0f};

    g.onPaint = [&ctx, traceFilter, traceSub, freqAxis, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const auto fm = static_cast<FilterMode>(std::clamp(choiceIndex(ctx, ParamId::filterMode), 0, 3));
        const float hz = playedOr(ctx, ParamId::filterHz, graph.sounding());
        const float res = playedOr(ctx, ParamId::filterRes, graph.sounding());
        const float tilt = playedOr(ctx, ParamId::toneTilt, graph.sounding());
        const float subHz = playedOr(ctx, ParamId::subSplit, graph.sounding());
        const bool subOn = ctx.model.get(ParamId::subShield) >= 0.5f;

        char cap[112];
        std::snprintf(cap, sizeof cap, "POST SVF + TILT  \xc2\xb7  %s  \xc2\xb7  %+.1f dB  \xc2\xb7  SUB %s",
                      formatValue(spec(ParamId::filterHz), hz).c_str(), tilt,
                      subOn ? formatValue(spec(ParamId::subSplit), subHz).c_str() : "OFF");
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(30.0f, 18000.0f), dbAxis,
                           {{-18.0f, "-18", false}, {-6.0f, "-6", false}, {0.0f, "0 dB", true}, {12.0f, "+12", false}});

        std::array<float, kCurvePts> fPts{}, sPts{};
        for (int i = 0; i < kCurvePts; ++i) {
            const double f = freqAxis.value(static_cast<float>(i) / static_cast<float>(kCurvePts - 1));
            fPts[static_cast<std::size_t>(i)] =
                static_cast<float>(law::postChainMagDb(f, fm, hz, res, tilt, v.sampleRate));
            sPts[static_cast<std::size_t>(i)] =
                static_cast<float>(20.0 * std::log10(std::max(law::lr4LowpassMag(f, subHz, v.sampleRate), 1.0e-4)));
        }
        if (subOn) {
            traceSub->set(sPts, dbAxis.min, dbAxis.max);
            traceSub->draw(canvas, graph, Look::ghost, 0.0f);
        }
        traceFilter->set(fPts, dbAxis.min, dbAxis.max);
        traceFilter->draw(canvas, graph, Look::light, dbAxis.unit(0.0f));
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::filterMode) * 19.0f + ctx.model.get(ParamId::toneTilt) * 3.0f +
               ctx.model.get(ParamId::subShield) * 11.0f + ctx.model.get(ParamId::subSplit) * 0.07f;
    };

    auto hFlt = handle(ctx.model, "Filter / Resonance", ParamId::filterHz, ParamId::filterRes);
    hFlt.follow = false;
    hFlt.place = [&ctx, freqAxis, dbAxis](bool played) -> visage::Point {
        const auto& v = ctx.model.visuals();
        const auto fm = static_cast<FilterMode>(std::clamp(choiceIndex(ctx, ParamId::filterMode), 0, 3));
        const float hz = playedOr(ctx, ParamId::filterHz, played);
        const float res = playedOr(ctx, ParamId::filterRes, played);
        const float tilt = playedOr(ctx, ParamId::toneTilt, played);
        const float db = static_cast<float>(law::postChainMagDb(hz, fm, hz, res, tilt, v.sampleRate));
        return {freqAxis.unit(hz), std::clamp(dbAxis.unit(db), 0.04f, 0.96f)};
    };
    g.addHandle(std::move(hFlt));

    auto hSub = handleX(ctx.model, "Mono Below", ParamId::subSplit);
    hSub.place = [&ctx, freqAxis, dbAxis](bool played) -> visage::Point {
        if (ctx.model.get(ParamId::subShield) < 0.5f)
            return {-2.0f, -2.0f};
        return {freqAxis.unit(playedOr(ctx, ParamId::subSplit, played)), dbAxis.unit(-6.0f)};
    };
    hSub.pick = [&ctx, freqAxis](visage::Point u) {
        ctx.model.set(ParamId::subSplit, clampToRange(spec(ParamId::subSplit), freqAxis.value(u.x)));
    };
    g.addHandle(std::move(hSub));

    p.valueAt(ParamId::filterHz, "FILTER", 0, 0);
    p.valueAt(ParamId::filterRes, "RESONANCE", 1, 0);
    p.valueAt(ParamId::toneTilt, "TILT", 0, 1);
    p.valueAt(ParamId::subSplit, "MONO BELOW", 1, 1).setRelevant([&ctx] {
        return ctx.model.get(ParamId::subShield) >= 0.5f;
    });
    p.valueAt(ParamId::width, "WIDTH", 0, 2);
    p.valueAt(ParamId::ceiling, "CEILING", 1, 2).setRelevant([&ctx] { return ctx.model.get(ParamId::limit) >= 0.5f; });
    p.valueAt(ParamId::mix, "MIX", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Motion: 6 unified modulators + 32-slot Matrix + Per-Route Responses
std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceOf(ctx, field(ModField::shape));
    });
    Page& p = *page;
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
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

std::unique_ptr<Page> responsesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  RESPONSES", [&ctx] { return hba::kit::mappingTitle(ctx); });
    Page& p = *page;
    auto* editor = p.adopt(hba::kit::makeMappingEditor(ctx));
    p.onLayout = [&p, editor] { editor->setBounds(0.0f, 0.0f, p.width(), p.height()); };
    return page;
}

class Deck final : public Panel {
  public:
    explicit Deck(Context& ctx) : Panel(ctx) {
        pages_.push_back(splitPage(ctx));
        pages_.push_back(lanePage(ctx, 0));
        pages_.push_back(lanePage(ctx, 1));
        pages_.push_back(lanePage(ctx, 2));
        pages_.push_back(lutLabPage(ctx));
        pages_.push_back(masterPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            pages_.push_back(modPage(ctx, m));
        pages_.push_back(matrixPage(ctx));
        pages_.push_back(responsesPage(ctx));
        pages_.push_back(makeLibrary(ctx));
        for (auto& page : pages_) {
            addChild(page.get());
            page->setVisible(false);
        }
        current_ = wanted();
        pages_[current_]->setVisible(true);
        reveal_.snap(1.0f);
    }

    void resized() override { place(); }

    void tick() override {
        const std::size_t want = wanted();
        if (want != current_) {
            pages_[current_]->setVisible(false);
            pages_[current_]->setAlphaTransparency(1.0f);
            current_ = want;
            pages_[current_]->setVisible(true);
            reveal_.snap(0.0f);
            reveal_.target = 1.0f;
            place();
        }
        if (reveal_.step(context_.dt, 0.07f)) {
            place();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const {
        switch (context_.focus) {
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pages_.size() - 1;
        default:
            return static_cast<std::size_t>(context_.focus);
        }
    }

    void place() {
        const float t = smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_;
    std::size_t current_ = 0;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace bn::ui
