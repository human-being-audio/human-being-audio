// SPDX-License-Identifier: AGPL-3.0-or-later
// Conduit Deck (281 px): 6 Force-Field Station Pages (FIELD, PARTING, SUB PHASE, STN & GLUE,
// PEER BUS, MASTER) + 6 unified studio Motion modulators + 32-slot Matrix + Per-Route Responses
// + Preset Library. Every curve picture shares cd::law directly with the DSP engine!
#include "panels.h"

#include "cd/dsp_law.h"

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

namespace cd::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::handle;
using hba::kit::handleX;
using hba::kit::kLeftX;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

constexpr int kCurvePts = 128;

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
int choiceIndex(Context& ctx, ParamId id) { return static_cast<int>(std::lround(ctx.model.get(id))); }
float playedOr(Context& ctx, ParamId id, bool played) { return played ? ctx.model.effective(id) : ctx.model.get(id); }

double barkNormFromHz(double hz) {
    if (hz <= law::kBarkCentersHz.front())
        return 0.0;
    if (hz >= law::kBarkCentersHz.back())
        return 1.0;
    int lo = 0;
    while (lo + 1 < kBarkCount && law::kBarkCentersHz[static_cast<std::size_t>(lo + 1)] < hz)
        ++lo;
    const int hi = std::min(lo + 1, kBarkCount - 1);
    const double f0 = law::kBarkCentersHz[static_cast<std::size_t>(lo)];
    const double f1 = law::kBarkCentersHz[static_cast<std::size_t>(hi)];
    const double frac = (hi > lo) ? std::clamp((hz - f0) / std::max(f1 - f0, 1.0), 0.0, 1.0) : 0.0;
    return (static_cast<double>(lo) + frac) / static_cast<double>(kBarkCount - 1);
}

// ---------------------------------------------------------------------------------------------
// 0. FIELD Page: 24-Band Bark Focus Mask, Key Tilt & Bipolar Repel / Attract Force Core
std::unique_ptr<Page> fieldPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FORCE-FIELD  \xc2\xb7  DETECTOR & POLARITY", [&ctx] {
        const float f = ctx.model.get(ParamId::force);
        return f < -0.02f ? std::string("Repel Carve")
                          : (f > 0.02f ? std::string("Sympathetic Attract") : std::string("Neutral"));
    });
    Page& p = *page;
    p.setRole("Carve space (-Force) or glue harmonics (+Force) where this track meets the Key. Use Self for 1 track.");
    p.tokens(ParamId::triggerSource, "TRIGGER SOURCE", 10.0f, 9.5f);
    p.toggle(ParamId::deltaListen, "Delta Listen (wet - dry)");

    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 14.0f, 20.0f);
    const auto traceMask = std::make_shared<Trace>();
    const auto traceGain = std::make_shared<Trace>();
    const Axis freqAxis{20.0f, 20000.0f, true};
    const Axis dbAxis{-36.0f, 12.0f};

    g.onPaint = [&ctx, traceMask, traceGain, freqAxis, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const float loHz = playedOr(ctx, ParamId::focusLowHz, graph.sounding());
        const float hiHz = playedOr(ctx, ParamId::focusHighHz, graph.sounding());
        const float tilt = playedOr(ctx, ParamId::keyTilt, graph.sounding());
        const float force = playedOr(ctx, ParamId::force, graph.sounding());

        char cap[112];
        std::snprintf(cap, sizeof cap, "FOCUS %.0f Hz .. %.0f Hz  \xc2\xb7  KEY TILT %+.1f dB  \xc2\xb7  FORCE %+.0f%%",
                      loHz, hiHz, tilt, force * 100.0f);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(20.0f, 20000.0f), dbAxis,
                           {{-30.0f, "-30", false},
                            {-18.0f, "-18", false},
                            {-12.0f, "-12", false},
                            {0.0f, "0 dB", true},
                            {6.0f, "+6", false}});

        std::array<float, kCurvePts> maskDb{};
        std::array<float, kCurvePts> liveDb{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const double hz = freqAxis.value(u);
            const double w = law::focusBandMask(hz, loHz, hiHz, v.sampleRate) * law::keyTiltGain(hz, tilt);
            maskDb[static_cast<std::size_t>(i)] = static_cast<float>(20.0 * std::log10(std::max(w, 1.0e-3)));

            // Interpolate live 24-Bark applied gain across frequency axis
            int lo = 0;
            while (lo + 1 < kBarkCount && law::kBarkCentersHz[static_cast<std::size_t>(lo + 1)] < hz)
                ++lo;
            const int hi = std::min(lo + 1, kBarkCount - 1);
            const double f0 = law::kBarkCentersHz[static_cast<std::size_t>(lo)];
            const double f1 = law::kBarkCentersHz[static_cast<std::size_t>(hi)];
            const double frac = (hi > lo) ? std::clamp((hz - f0) / std::max(f1 - f0, 1.0), 0.0, 1.0) : 0.0;
            const float gDb = v.barkGainDb[static_cast<std::size_t>(lo)] +
                              static_cast<float>(frac) * (v.barkGainDb[static_cast<std::size_t>(hi)] -
                                                          v.barkGainDb[static_cast<std::size_t>(lo)]);
            liveDb[static_cast<std::size_t>(i)] = v.sounding ? gDb : 0.0f;
        }
        traceMask->set(maskDb, dbAxis.min, dbAxis.max);
        traceMask->draw(canvas, graph, Look::ghost, 0.0f);
        traceGain->set(liveDb, dbAxis.min, dbAxis.max);
        traceGain->draw(canvas, graph, Look::light, dbAxis.unit(0.0f));
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::focusLowHz) * 0.05f + ctx.model.get(ParamId::focusHighHz) * 0.005f +
               ctx.model.get(ParamId::keyTilt) * 3.0f + ctx.model.get(ParamId::force) * 19.0f +
               (v.sounding ? v.barkGainDb[8] * 2.0f : 0.0f);
    };
    g.describe = [&ctx, freqAxis](visage::Point u) -> std::string {
        const double hz = freqAxis.value(std::clamp(u.x, 0.0f, 1.0f));
        const auto& v = ctx.model.visuals();
        int b = 0;
        while (b + 1 < kBarkCount && law::kBarkCentersHz[static_cast<std::size_t>(b + 1)] < hz)
            ++b;
        char buf[96];
        if (hz >= 1000.0)
            std::snprintf(buf, sizeof buf, "%.1f kHz  \xc2\xb7  Field %+.1f dB", hz * 0.001,
                          v.sounding ? v.barkGainDb[static_cast<std::size_t>(b)] : 0.0f);
        else
            std::snprintf(buf, sizeof buf, "%.0f Hz  \xc2\xb7  Field %+.1f dB", hz,
                          v.sounding ? v.barkGainDb[static_cast<std::size_t>(b)] : 0.0f);
        return buf;
    };

    const auto maskDbAt = [&ctx](double hz, bool played) -> float {
        const auto& v = ctx.model.visuals();
        const float loHz = playedOr(ctx, ParamId::focusLowHz, played);
        const float hiHz = playedOr(ctx, ParamId::focusHighHz, played);
        const float tilt = playedOr(ctx, ParamId::keyTilt, played);
        const double w = law::focusBandMask(hz, loHz, hiHz, v.sampleRate) * law::keyTiltGain(hz, tilt);
        return static_cast<float>(20.0 * std::log10(std::max(w, 1.0e-3)));
    };

    auto hLo = handleX(ctx.model, "Focus Low", ParamId::focusLowHz);
    hLo.place = [&ctx, freqAxis, dbAxis, maskDbAt](bool played) -> visage::Point {
        const float loHz = playedOr(ctx, ParamId::focusLowHz, played);
        return {freqAxis.unit(loHz), std::clamp(dbAxis.unit(maskDbAt(loHz, played)), 0.04f, 0.96f)};
    };
    hLo.pick = [&ctx, freqAxis](visage::Point u) {
        const float maxLo = ctx.model.get(ParamId::focusHighHz) / 1.45f;
        ctx.model.set(ParamId::focusLowHz,
                      clampToRange(spec(ParamId::focusLowHz), std::min(freqAxis.value(u.x), maxLo)));
    };
    g.addHandle(std::move(hLo));

    auto hHi = handleX(ctx.model, "Focus High", ParamId::focusHighHz);
    hHi.place = [&ctx, freqAxis, dbAxis, maskDbAt](bool played) -> visage::Point {
        const float hiHz = playedOr(ctx, ParamId::focusHighHz, played);
        return {freqAxis.unit(hiHz), std::clamp(dbAxis.unit(maskDbAt(hiHz, played)), 0.04f, 0.96f)};
    };
    hHi.pick = [&ctx, freqAxis](visage::Point u) {
        const float minHi = ctx.model.get(ParamId::focusLowHz) * 1.45f;
        ctx.model.set(ParamId::focusHighHz,
                      clampToRange(spec(ParamId::focusHighHz), std::max(freqAxis.value(u.x), minHi)));
    };
    g.addHandle(std::move(hHi));

    p.valueAt(ParamId::force, "FORCE", 0, 0);
    p.valueAt(ParamId::sensitivity, "SENSITIVITY", 1, 0);
    p.valueAt(ParamId::attackMs, "ATTACK", 0, 1);
    p.valueAt(ParamId::releaseMs, "RELEASE", 1, 1);
    p.valueAt(ParamId::spread, "SPREAD", 0, 2);
    p.valueAt(ParamId::keyTilt, "KEY TILT", 1, 2);
    p.valueAt(ParamId::duckFloorDb, "CARVE FLOOR", 0, 3).setRelevant([&ctx] {
        return ctx.model.get(ParamId::force) < -0.001f;
    });
    p.valueAt(ParamId::attractCeilDb, "MAGNET CEIL", 1, 3).setRelevant([&ctx] {
        return ctx.model.get(ParamId::force) > 0.001f;
    });
    return page;
}

// ---------------------------------------------------------------------------------------------
// 1. PARTING Page: Stereo-Azimuth Spectral Parting & Sympathetic Magnet
std::unique_ptr<Page> partingPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "STEREO-AZIMUTH PARTING  \xc2\xb7  MAGNET",
                                       [&ctx] { return choiceOf(ctx, ParamId::partMode); });
    Page& p = *page;
    p.setRole("Push clashing mids out to the left & right edges so centered vocals, leads, and snares stay clear.");
    p.tokens(ParamId::partMode, "PARTING MODE", 10.5f, 10.0f);

    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 14.0f, 20.0f);
    const auto traceProfile = std::make_shared<Trace>();
    const auto traceLive = std::make_shared<Trace>();
    const Axis freqAxis{40.0f, 20000.0f, true};
    const Axis pctAxis{0.0f, 100.0f};

    g.onPaint = [&ctx, traceProfile, traceLive, freqAxis, pctAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const float part = playedOr(ctx, ParamId::parting, graph.sounding());
        const float pFloor = playedOr(ctx, ParamId::partFreqHz, graph.sounding());
        const float pSlope = playedOr(ctx, ParamId::partSlope, graph.sounding());
        const float pWidth = playedOr(ctx, ParamId::partWidth, graph.sounding());

        char cap[112];
        std::snprintf(cap, sizeof cap, "PARTING %.0f%%  \xc2\xb7  FLOOR %.0f Hz  \xc2\xb7  WIDTH %.0f%%", part * 100.0f,
                      pFloor, pWidth * 100.0f);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(
            canvas, graph, freqAxis, hba::kit::frequencyLines(40.0f, 20000.0f), pctAxis,
            {{25.0f, "25%", false}, {50.0f, "50%", true}, {75.0f, "75%", false}, {100.0f, "100%", false}});

        std::array<float, kCurvePts> profPts{};
        std::array<float, kCurvePts> livePts{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const double hz = freqAxis.value(u);
            const double pMask = law::partingFreqMask(hz, pFloor);
            const double slopeW = law::partingSlopeWeight(barkNormFromHz(hz), pSlope);
            profPts[static_cast<std::size_t>(i)] =
                static_cast<float>(std::clamp(part * pMask * slopeW, 0.0, 1.0) * 100.0);

            int lo = 0;
            while (lo + 1 < kBarkCount && law::kBarkCentersHz[static_cast<std::size_t>(lo + 1)] < hz)
                ++lo;
            const int hi = std::min(lo + 1, kBarkCount - 1);
            const double f0 = law::kBarkCentersHz[static_cast<std::size_t>(lo)];
            const double f1 = law::kBarkCentersHz[static_cast<std::size_t>(hi)];
            const double frac = (hi > lo) ? std::clamp((hz - f0) / std::max(f1 - f0, 1.0), 0.0, 1.0) : 0.0;
            const float pv = v.barkPart[static_cast<std::size_t>(lo)] +
                             static_cast<float>(frac) *
                                 (v.barkPart[static_cast<std::size_t>(hi)] - v.barkPart[static_cast<std::size_t>(lo)]);
            livePts[static_cast<std::size_t>(i)] = v.sounding ? pv * 100.0f : 0.0f;
        }
        traceProfile->set(profPts, pctAxis.min, pctAxis.max);
        traceProfile->draw(canvas, graph, Look::ink, 0.0f);
        traceLive->set(livePts, pctAxis.min, pctAxis.max);
        traceLive->draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::parting) * 19.0f + ctx.model.get(ParamId::partFreqHz) * 0.03f +
               ctx.model.get(ParamId::partSlope) * 11.0f + ctx.model.get(ParamId::partWidth) * 7.0f +
               (v.sounding ? v.barkPart[10] * 13.0f : 0.0f);
    };

    auto hPart = handle(ctx.model, "Part Floor / Parting", ParamId::partFreqHz, ParamId::parting);
    hPart.place = [&ctx, freqAxis](bool played) -> visage::Point {
        const float pFloor = playedOr(ctx, ParamId::partFreqHz, played);
        const float part = playedOr(ctx, ParamId::parting, played);
        const float pSlope = playedOr(ctx, ParamId::partSlope, played);
        const double slopeW = law::partingSlopeWeight(barkNormFromHz(pFloor), pSlope);
        const float y = static_cast<float>(std::clamp(0.5 * static_cast<double>(part) * slopeW, 0.0, 1.0));
        return {freqAxis.unit(pFloor), y};
    };
    hPart.pick = [&ctx, freqAxis](visage::Point u) {
        const float newFloor = clampToRange(spec(ParamId::partFreqHz), freqAxis.value(u.x));
        const double slopeW = law::partingSlopeWeight(barkNormFromHz(newFloor), ctx.model.get(ParamId::partSlope));
        const float newPart =
            static_cast<float>(std::clamp(static_cast<double>(u.y) / std::max(0.5 * slopeW, 1.0e-3), 0.0, 1.0));
        ctx.model.set(ParamId::partFreqHz, newFloor);
        ctx.model.set(ParamId::parting, newPart);
    };
    g.addHandle(std::move(hPart));

    p.valueAt(ParamId::parting, "PARTING", 0, 0);
    p.valueAt(ParamId::partWidth, "PART WIDTH", 1, 0).setRelevant([&ctx] {
        return choiceIndex(ctx, ParamId::partMode) != static_cast<int>(PartMode::midOnly);
    });
    p.valueAt(ParamId::partFreqHz, "PART FLOOR", 0, 1);
    p.valueAt(ParamId::partSlope, "PART SLOPE", 1, 1);
    p.valueAt(ParamId::magnetHarm, "MAGNET HARM", 0, 2).setRelevant([&ctx] {
        return ctx.model.get(ParamId::force) > 0.001f;
    });
    p.valueAt(ParamId::magnetGlue, "MAGNET GLUE", 1, 2).setRelevant([&ctx] {
        return ctx.model.get(ParamId::force) > 0.001f;
    });
    p.valueAt(ParamId::stereoLink, "STEREO LINK", 0, 3);
    p.valueAt(ParamId::focusLowHz, "FOCUS LOW", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 2. SUB PHASE Page: 0-Degree Adaptive Kick-Sub Phase Servo & Exact Bilinear LR4 Crossover
std::unique_ptr<Page> subPhasePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SUB PHASE  \xc2\xb7  0\xc2\xb0 ADAPTIVE SERVO", [&ctx] {
        return "Split " + formatValue(spec(ParamId::subFreq), ctx.model.get(ParamId::subFreq));
    });
    Page& p = *page;
    p.setRole(
        "Auto-aligns your sub phase to 0\xc2\xb0 with the Key kick so low end sums solidly instead of cancelling.");
    p.tokens(ParamId::subPolarity, "SUB POLARITY", 10.5f, 10.0f);
    p.toggle(ParamId::subShield, "Mono Sub Shield below split");

    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 14.0f, 20.0f);
    const auto traceLp = std::make_shared<Trace>();
    const auto traceHp = std::make_shared<Trace>();
    const Axis freqAxis{20.0f, 600.0f, true};
    const Axis dbAxis{-30.0f, 6.0f};

    g.onPaint = [&ctx, traceLp, traceHp, freqAxis, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const float splitHz = playedOr(ctx, ParamId::subFreq, graph.sounding());
        const float lock = playedOr(ctx, ParamId::subLock, graph.sounding());
        const float trim = playedOr(ctx, ParamId::subPhaseDeg, graph.sounding());

        char cap[112];
        std::snprintf(
            cap, sizeof cap,
            "LR4 SUB SPLIT %.0f Hz  \xc2\xb7  LOCK %.0f%%  \xc2\xb7  TRIM %+.0f\xc2\xb0  \xc2\xb7  COH %.0f%%", splitHz,
            lock * 100.0f, trim, v.subCoherence * 100.0f);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, freqAxis,
                           {{30.0f, "30", false},
                            {60.0f, "60", false},
                            {100.0f, "100", true},
                            {200.0f, "200", false},
                            {400.0f, "400", false}},
                           dbAxis, {{-24.0f, "-24", false}, {-12.0f, "-12", false}, {0.0f, "0 dB", true}});

        std::array<float, kCurvePts> lpPts{}, hpPts{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const double hz = freqAxis.value(u);
            const double lp = law::lr4LowpassMag(hz, splitHz, v.sampleRate);
            const double hp = law::lr4HighpassMag(hz, splitHz, v.sampleRate);
            lpPts[static_cast<std::size_t>(i)] = static_cast<float>(20.0 * std::log10(std::max(lp, 1.0e-4)));
            hpPts[static_cast<std::size_t>(i)] = static_cast<float>(20.0 * std::log10(std::max(hp, 1.0e-4)));
        }
        traceHp->set(hpPts, dbAxis.min, dbAxis.max);
        traceHp->draw(canvas, graph, Look::ghost, 0.0f);
        traceLp->set(lpPts, dbAxis.min, dbAxis.max);
        traceLp->draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::subFreq) * 0.13f + ctx.model.get(ParamId::subLock) * 19.0f +
               ctx.model.get(ParamId::subPhaseDeg) * 0.05f + v.subCoherence * 7.0f;
    };

    auto hSplit = handleX(ctx.model, "Sub Split", ParamId::subFreq);
    hSplit.place = [&ctx, freqAxis, dbAxis](bool played) -> visage::Point {
        return {freqAxis.unit(playedOr(ctx, ParamId::subFreq, played)), dbAxis.unit(-6.0f)};
    };
    hSplit.pick = [&ctx, freqAxis](visage::Point u) {
        ctx.model.set(ParamId::subFreq, clampToRange(spec(ParamId::subFreq), freqAxis.value(u.x)));
    };
    g.addHandle(std::move(hSplit));

    p.valueAt(ParamId::subLock, "SUB LOCK", 0, 0);
    p.valueAt(ParamId::subFreq, "SUB SPLIT", 1, 0);
    p.valueAt(ParamId::subPhaseDeg, "PHASE TRIM", 0, 1);
    p.valueAt(ParamId::phaseSpeed, "SERVO SPEED", 1, 1).setRelevant([&ctx] {
        return ctx.model.get(ParamId::subLock) > 0.001f;
    });
    p.valueAt(ParamId::phaseConf, "COHERENCE", 0, 2).setRelevant([&ctx] {
        return ctx.model.get(ParamId::subLock) > 0.001f;
    });
    p.valueAt(ParamId::subGain, "SUB GAIN", 1, 2);
    p.valueAt(ParamId::subDuck, "SUB DUCK", 0, 3);
    p.valueAt(ParamId::subDuckRelMs, "SUB RELEASE", 1, 3).setRelevant([&ctx] {
        return ctx.model.get(ParamId::subDuck) > 0.001f;
    });
    return page;
}

// ---------------------------------------------------------------------------------------------
// 3. STN & GLUE Page: 3-Way Fuzzy STN Raised-Cosine Masks + Transient Punch + ADAA2 Drive
std::unique_ptr<Page> stnGluePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "STN WEIGHTING  \xc2\xb7  GLUE & DRIVE", [&ctx] {
        return "STN Focus " + formatValue(spec(ParamId::stnFocus), ctx.model.get(ParamId::stnFocus));
    });
    Page& p = *page;
    p.setRole("Target tonal body & noisy wash while leaving transients crisp, then glue with HIIR ADAA2 drive.");
    p.value(ParamId::stnFocus, "STN FOCUS", kLeftX, 114.0f, 200.0f);
    p.value(ParamId::transPunch, "TRANS PUNCH", kLeftX, 166.0f, 200.0f);
    p.value(ParamId::bodyGlue, "BODY GLUE", kLeftX, 218.0f, 200.0f);

    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 14.0f, 20.0f);
    const auto traceS = std::make_shared<Trace>();
    const auto traceT = std::make_shared<Trace>();
    const auto traceN = std::make_shared<Trace>();
    const Axis ratioAxis{0.0f, 1.0f};
    const Axis maskAxis{0.0f, 1.0f};

    g.onPaint = [&ctx, traceS, traceT, traceN, ratioAxis, maskAxis](visage::Canvas& canvas, Graph& graph) {
        const float focus = playedOr(ctx, ParamId::stnFocus, graph.sounding());
        const float sw = playedOr(ctx, ParamId::sineWeight, graph.sounding());
        const float tw = playedOr(ctx, ParamId::transWeight, graph.sounding());
        const float nw = playedOr(ctx, ParamId::noiseWeight, graph.sounding());

        char cap[112];
        std::snprintf(cap, sizeof cap, "STN FOCUS %.0f%%  \xc2\xb7  mS+mT+mN = 1.000  \xc2\xb7  W %.0f/%.0f/%.0f%%",
                      focus * 100.0f, sw * 100.0f, tw * 100.0f, nw * 100.0f);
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
        traceN->set(nPts, 0.0f, 1.0f);
        traceN->draw(canvas, graph, Look::ghost, 0.0f);
        traceT->set(tPts, 0.0f, 1.0f);
        traceT->draw(canvas, graph, Look::ink, 0.0f);
        traceS->set(sPts, 0.0f, 1.0f);
        traceS->draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::stnFocus) * 19.0f + ctx.model.get(ParamId::sineWeight) * 5.0f +
               ctx.model.get(ParamId::transWeight) * 7.0f + ctx.model.get(ParamId::noiseWeight) * 11.0f;
    };

    auto hFocus = handleX(ctx.model, "STN Focus", ParamId::stnFocus);
    hFocus.place = [&ctx](bool played) -> visage::Point {
        const float f = std::clamp(playedOr(ctx, ParamId::stnFocus, played), 0.0f, 1.0f);
        return {0.73f + 0.11f * f, 0.50f};
    };
    hFocus.pick = [&ctx](visage::Point u) {
        const float f = std::clamp((u.x - 0.73f) / 0.11f, 0.0f, 1.0f);
        ctx.model.set(ParamId::stnFocus, f);
    };
    g.addHandle(std::move(hFocus));

    p.valueAt(ParamId::sineWeight, "SINES WEIGHT", 0, 0);
    p.valueAt(ParamId::sineGain, "SINES TRIM", 1, 0);
    p.valueAt(ParamId::transWeight, "TRANS WEIGHT", 0, 1);
    p.valueAt(ParamId::transGain, "TRANS TRIM", 1, 1);
    p.valueAt(ParamId::noiseWeight, "NOISE WEIGHT", 0, 2);
    p.valueAt(ParamId::noiseGain, "NOISE TRIM", 1, 2);
    p.valueAt(ParamId::drive, "DRIVE", 0, 3);
    p.valueAt(ParamId::driveTone, "DRIVE TONE", 1, 3).setRelevant([&ctx] {
        return ctx.model.get(ParamId::drive) > 0.001f;
    });
    return page;
}

// ---------------------------------------------------------------------------------------------
// 4. PEER BUS Page: Lock-Free Cross-Track Peer Routing & Paired Studio Audition
std::unique_ptr<Page> peerBusPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CROSS-TRACK FIELD BUS  \xc2\xb7  AUDITION", [&ctx] {
        return choiceOf(ctx, ParamId::peerRole) + " \xe2\x86\x92 " + choiceOf(ctx, ParamId::peerSendBus);
    });
    Page& p = *page;
    p.setRole("Step 1: On Key track click SEND P1 + THRU. Step 2: On target track click KEY P1. Or pick a Demo.");
    p.tokens(ParamId::peerSendBus, "SEND TO PEER BUS", 10.2f, 10.0f);
    p.toggle(ParamId::monitorTrigger, "Monitor Key partner in output");

    auto& roleChooser = p.own<hba::kit::Chooser>(ctx, ParamId::peerRole, "TRACK ROLE");
    auto& sceneChooser = p.own<hba::kit::Chooser>(ctx, ParamId::auditionScene, "AUDITION SCENE");
    p.onLayout = [&p, &roleChooser, &sceneChooser] {
        const float y = p.leftBottom() + p.px(4.0f);
        roleChooser.setBounds(p.px(kLeftX), y, p.px(210.0f), p.px(22.0f));
        sceneChooser.setBounds(p.px(kLeftX), y + p.px(30.0f), p.px(210.0f), p.px(22.0f));
    };

    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 14.0f, 20.0f);
    const auto traceMain = std::make_shared<Trace>();
    const auto traceKey = std::make_shared<Trace>();
    const auto traceColl = std::make_shared<Trace>();
    const Axis barkAxis{1.0f, 24.0f};
    const Axis ampAxis{0.0f, 1.0f};

    g.onPaint = [&ctx, traceMain, traceKey, traceColl, barkAxis, ampAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        int activePeers = 0;
        for (bool a : v.peerActive)
            activePeers += a ? 1 : 0;
        char cap[112];
        std::snprintf(cap, sizeof cap,
                      "MAIN vs KEY COLLISION MATRIX  \xc2\xb7  %d ACTIVE PEER%s  \xc2\xb7  PEAK COLL %.0f%%",
                      activePeers, activePeers == 1 ? "" : "S", v.collisionPeak * 100.0f);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, barkAxis,
                           {{1.0f, "B1", false},
                            {6.0f, "B6", false},
                            {12.0f, "B12", true},
                            {18.0f, "B18", false},
                            {24.0f, "B24", false}},
                           ampAxis, {{0.25f, "25%", false}, {0.5f, "50%", true}, {0.75f, "75%", false}});

        std::array<float, kBarkCount> mPts{}, kPts{}, cPts{};
        for (std::size_t b = 0; b < kBarkCount; ++b) {
            mPts[b] = v.sounding ? v.barkMain[b] : 0.0f;
            kPts[b] = v.sounding ? v.barkKey[b] : 0.0f;
            cPts[b] = v.sounding ? v.barkCollision[b] : 0.0f;
        }
        traceMain->set(mPts, 0.0f, 1.0f);
        traceMain->draw(canvas, graph, Look::ghost, 0.0f);
        traceKey->set(kPts, 0.0f, 1.0f);
        traceKey->draw(canvas, graph, Look::ink, 0.0f);
        traceColl->set(cPts, 0.0f, 1.0f);
        traceColl->draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::peerSendBus) * 19.0f + ctx.model.get(ParamId::triggerSource) * 13.0f +
               v.collisionPeak * 23.0f + (v.sounding ? v.barkCollision[8] * 11.0f : 0.0f);
    };

    p.valueAt(ParamId::perfX, "FIELD X", 0, 0);
    p.valueAt(ParamId::perfY, "FIELD Y", 1, 0);
    p.valueAt(ParamId::focusLowHz, "FOCUS LOW", 0, 1);
    p.valueAt(ParamId::focusHighHz, "FOCUS HIGH", 1, 1);
    p.valueAt(ParamId::mix, "MIX", 0, 2);
    p.valueAt(ParamId::motion, "MOTION", 1, 2);
    p.valueAt(ParamId::autoGain, "AUTO MAKEUP", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 5. MASTER Page: Exact Bilinear Post SVF + 1 kHz Tilt + Width + 4x True-Peak Limiter
std::unique_ptr<Page> masterPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MASTER  \xc2\xb7  POST CHAIN & GUARDRAILS",
                                       [&ctx] { return choiceOf(ctx, ParamId::filterMode); });
    Page& p = *page;
    p.setRole("Exact bilinear post SVF, 1 kHz tilt EQ, stereo width, quality oversampling, and 4x true-peak limiter.");
    p.tokens(ParamId::filterMode, "POST FILTER", 10.5f, 10.0f);
    p.tokens(ParamId::quality, "QUALITY & HIIR", 10.2f, 10.0f);
    p.toggle(ParamId::limit, "4x True-Peak Limiter");

    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 14.0f, 20.0f);
    const auto tracePost = std::make_shared<Trace>();
    const Axis freqAxis{25.0f, 20000.0f, true};
    const Axis dbAxis{-24.0f, 18.0f};

    g.onPaint = [&ctx, tracePost, freqAxis, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const auto fm = static_cast<FilterMode>(std::clamp(choiceIndex(ctx, ParamId::filterMode), 0, 3));
        const float hz = playedOr(ctx, ParamId::filterHz, graph.sounding());
        const float res = playedOr(ctx, ParamId::filterRes, graph.sounding());
        const float tilt = playedOr(ctx, ParamId::toneTilt, graph.sounding());

        char cap[112];
        std::snprintf(cap, sizeof cap,
                      "POST SVF %.0f Hz  \xc2\xb7  RES %.0f%%  \xc2\xb7  TILT %+.1f dB  \xc2\xb7  %dx OS", hz,
                      res * 100.0f, tilt, v.osFactor);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(
            canvas, graph, freqAxis, hba::kit::frequencyLines(25.0f, 20000.0f), dbAxis,
            {{-18.0f, "-18", false}, {-12.0f, "-12", false}, {0.0f, "0 dB", true}, {12.0f, "+12", false}});

        std::array<float, kCurvePts> pts{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const double f = freqAxis.value(u);
            pts[static_cast<std::size_t>(i)] =
                static_cast<float>(law::postChainMagDb(f, fm, hz, res, tilt, v.sampleRate));
        }
        tracePost->set(pts, dbAxis.min, dbAxis.max);
        tracePost->draw(canvas, graph, Look::light, dbAxis.unit(0.0f));
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::filterMode) * 19.0f + ctx.model.get(ParamId::filterHz) * 0.01f +
               ctx.model.get(ParamId::filterRes) * 11.0f + ctx.model.get(ParamId::toneTilt) * 3.0f +
               ctx.model.get(ParamId::quality) * 29.0f + static_cast<float>(v.osFactor) * 3.0f;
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

    p.valueAt(ParamId::filterHz, "FILTER", 0, 0);
    p.valueAt(ParamId::filterRes, "RESONANCE", 1, 0);
    p.valueAt(ParamId::toneTilt, "TILT", 0, 1);
    p.valueAt(ParamId::width, "WIDTH", 1, 1);
    p.valueAt(ParamId::autoGain, "AUTO MAKEUP", 0, 2);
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
        const float half = (hba::kit::kLeftW - 16.0f) * 0.5f;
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
        pages_.push_back(fieldPage(ctx));
        pages_.push_back(partingPage(ctx));
        pages_.push_back(subPhasePage(ctx));
        pages_.push_back(stnGluePage(ctx));
        pages_.push_back(peerBusPage(ctx));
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

} // namespace cd::ui
