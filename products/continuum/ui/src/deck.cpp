// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum Deck (281 px): 5 interactive Graph-driven pages (Transport, Corpus, Sculpt, Guard, Filter)
// + 6 unified studio Motion modulators + 32-slot Matrix + Per-Route Responses + Preset Library.
// Every linear response picture (LR4 Mono Sub Shield, Post SVF + Bilinear Tilt) uses cn::law formulas
// verified to < 0.05 dB against the real engine filter objects in PictureTruthTests.cpp!
#include "panels.h"

#include "cn/dsp_law.h"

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

namespace cn::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::GridLine;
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

std::function<float(float)> unitOn(Axis axis) {
    return [axis](float v) { return axis.unit(v); };
}
std::function<float(float)> valueOn(Axis axis) {
    return [axis](float u) { return axis.value(u); };
}

// ---------------------------------------------------------------------------------------------
// 0. Transport: Reassigned 1D Wasserstein Optimal Transport
std::unique_ptr<Page> transportPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ENGINE A  \xc2\xb7  OPTIMAL TRANSPORT",
                                       [&ctx] { return choiceOf(ctx, ParamId::targetBank); });
    Page& p = *page;
    p.setRole("Partials physically glide in pitch along the 1D Wasserstein geodesic from live input A to target B.");
    p.tokens(ParamId::targetSource, "TARGET SOURCE", 10.5f, 10.0f);
    auto& bank = p.own<hba::kit::Chooser>(ctx, ParamId::targetBank, "TARGET BANK");
    bank.setRelevant([&ctx] { return choiceIndex(ctx, ParamId::targetSource) == 0; });
    p.onLayout = [&p, &bank] {
        bank.setBounds(p.px(kLeftX), p.leftBottom() + p.px(2.0f), p.px(hba::kit::kLeftW), p.px(22.0f));
    };

    auto& g = p.display();
    g.setInsets(26.0f, 22.0f, 14.0f, 20.0f);
    const auto traceIn = std::make_shared<Trace>();
    const auto traceOut = std::make_shared<Trace>();
    const Axis morphAxis{0.0f, 1.0f};
    const Axis shiftAxis{-24.0f, 24.0f};

    g.onPaint = [&ctx, traceIn, traceOut, morphAxis, shiftAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const float morph = playedOr(ctx, ParamId::morph, graph.sounding());
        const float sharp = playedOr(ctx, ParamId::otSharpness, graph.sounding());
        char cap[96];
        std::snprintf(cap, sizeof cap, "W1 GEODESIC  \xc2\xb7  MORPH %.0f%%  \xc2\xb7  FOCUS %.0f%%", morph * 100.0f,
                      sharp * 100.0f);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, morphAxis,
                           {{0.25f, "25%", false}, {0.5f, "50%", true}, {0.75f, "75%", false}}, shiftAxis,
                           {{-12.0f, "-12", false}, {0.0f, "0 st", true}, {12.0f, "+12", false}});

        std::array<float, kCurvePts> aPts{}, oPts{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const int idx = std::clamp(static_cast<int>(u * static_cast<float>(TelemetrySnapshot::kSpecBins - 1)), 0,
                                       TelemetrySnapshot::kSpecBins - 1);
            aPts[static_cast<std::size_t>(i)] = v.specTarget[static_cast<std::size_t>(idx)];
            oPts[static_cast<std::size_t>(i)] = v.specOut[static_cast<std::size_t>(idx)];
        }
        traceIn->set(aPts, 0.0f, 1.0f);
        traceIn->draw(canvas, graph, Look::ghost, 0.0f);
        traceOut->set(oPts, 0.0f, 1.0f);
        traceOut->draw(canvas, graph, Look::light, 0.0f);
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    auto h = handle(ctx.model, "Morph / Shift", ParamId::morph, ParamId::transportShift);
    h.xUnit = unitOn(morphAxis);
    h.xValue = valueOn(morphAxis);
    h.yUnit = unitOn(shiftAxis);
    h.yValue = valueOn(shiftAxis);
    g.addHandle(std::move(h));

    p.valueAt(ParamId::morph, "MORPH", 0, 0);
    p.valueAt(ParamId::transportShift, "PITCH SHIFT", 1, 0);
    p.valueAt(ParamId::phaseCoherence, "COHERENCE", 0, 1);
    p.valueAt(ParamId::otSharpness, "FOCUS", 1, 1);
    p.valueAt(ParamId::ampLock, "AMP LOCK", 0, 2);
    p.valueAt(ParamId::otFormant, "FORMANT", 1, 2);
    p.valueAt(ParamId::feedback, "BLOOM", 0, 3);
    p.valueAt(ParamId::cascadeBalance, "CASCADE", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 1. Corpus: Concatenation-Driven Live UPOLS Convolution (DAFx 2026 Paper 01)
std::unique_ptr<Page> corpusPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ENGINE B  \xc2\xb7  CONCATENATIVE CORPUS",
                                       [&ctx] { return ctx.model.corpusLabel(); });
    Page& p = *page;
    p.setRole("Real-time 6\xc3\x97"
              "6 minimum-phase convolution corpus navigated by input features or your cursor.");
    p.tokens(ParamId::corpusWorld, "CORPUS WORLD", 10.2f, 9.5f);
    auto& clearBtn = p.own<hba::kit::TextButton>(ctx, "Use Built-in", [&ctx] { ctx.model.clearUserCorpus(); });
    p.onLayout = [&p, &clearBtn, &ctx] {
        clearBtn.setVisible(ctx.model.hasUserCorpus());
        clearBtn.setBounds(p.px(kLeftX), p.leftBottom() + p.px(4.0f), p.px(110.0f), p.px(22.0f));
    };

    auto& g = p.display();
    g.setInsets(26.0f, 22.0f, 14.0f, 20.0f);
    const auto traceEnv = std::make_shared<Trace>();
    const auto traceMag = std::make_shared<Trace>();
    const Axis lenAxis{8.0f, 240.0f, true};
    const Axis dampAxis{0.0f, 1.0f};

    g.onPaint = [&ctx, traceEnv, traceMag, lenAxis, dampAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const float lenMs = playedOr(ctx, ParamId::kernelLen, graph.sounding());
        const float damp = playedOr(ctx, ParamId::corpusDamp, graph.sounding());
        char cap[96];
        std::snprintf(cap, sizeof cap, "UPOLS DECAY  \xc2\xb7  %.0f ms  \xc2\xb7  DAMP %.0f%%", lenMs, damp * 100.0f);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(
            canvas, graph, lenAxis,
            {{16.0f, "16ms", false}, {48.0f, "48", true}, {120.0f, "120", false}, {240.0f, "240", false}}, dampAxis,
            {{0.25f, "25%", false}, {0.5f, "50%", true}, {0.75f, "75%", false}});

        std::array<float, kCurvePts> envPts{}, magPts{};
        const float tau = std::max(4.0f, lenMs * 0.55f);
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const float tMs = lenAxis.value(u);
            envPts[static_cast<std::size_t>(i)] = std::exp(-tMs / tau) * (1.0f - 0.35f * damp * u);
            const int idx = std::clamp(static_cast<int>(u * static_cast<float>(TelemetrySnapshot::kSpecBins - 1)), 0,
                                       TelemetrySnapshot::kSpecBins - 1);
            magPts[static_cast<std::size_t>(i)] = v.kernelMag[static_cast<std::size_t>(idx)];
        }
        traceMag->set(magPts, 0.0f, 1.0f);
        traceMag->draw(canvas, graph, Look::ghost, 0.0f);
        traceEnv->set(envPts, 0.0f, 1.0f);
        traceEnv->draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx, &clearBtn] {
        const bool hasUser = ctx.model.hasUserCorpus();
        if (clearBtn.isVisible() != hasUser)
            clearBtn.setVisible(hasUser);
        return ctx.model.get(ParamId::corpusX) * 13.0f + ctx.model.get(ParamId::corpusY) * 7.0f +
               ctx.model.get(ParamId::corpusWorld) * 3.0f + (hasUser ? 29.0f : 0.0f);
    };
    auto h = handle(ctx.model, "Kernel Len / Damping", ParamId::kernelLen, ParamId::corpusDamp);
    h.xUnit = unitOn(lenAxis);
    h.xValue = valueOn(lenAxis);
    h.yUnit = unitOn(dampAxis);
    h.yValue = valueOn(dampAxis);
    g.addHandle(std::move(h));

    p.valueAt(ParamId::corpusX, "BRIGHTNESS", 0, 0);
    p.valueAt(ParamId::corpusY, "ROUGHNESS", 1, 0);
    p.valueAt(ParamId::corpusFollow, "AUTO-TRACK", 0, 1);
    p.valueAt(ParamId::kernelLen, "KERNEL LEN", 1, 1);
    p.valueAt(ParamId::corpusDamp, "DAMPING", 0, 2);
    p.valueAt(ParamId::stereoDecor, "DECORRELATE", 1, 2);
    p.valueAt(ParamId::cascadeBalance, "CASCADE", 0, 3);
    p.valueAt(ParamId::mix, "MIX", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 2. Sculpt: Giant-FFT Time Sculpture & Group-Delay Reordering (DAFx 2025 + 2026)
std::unique_ptr<Page> sculptPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ENGINE C  \xc2\xb7  GIANT-FFT SCULPT",
                                       [&ctx] { return choiceOf(ctx, ParamId::sculptMode); });
    Page& p = *page;
    p.setRole("Single full-phrase FFT shifts spectral peaks in time, mirrors transients, or freezes harmonic clouds.");
    p.tokens(ParamId::sculptMode, "SCULPT MODE", 10.5f, 10.0f);
    p.tokens(ParamId::captureBars, "CAPTURE LEN", 10.5f, 10.0f);
    p.toggle(ParamId::sculptSync, "Bar-locked playback");

    auto& g = p.display();
    g.setInsets(32.0f, 22.0f, 14.0f, 20.0f);
    const auto traceDelay = std::make_shared<Trace>();
    const Axis freqAxis{40.0f, 16000.0f, true};
    const Axis warpAxis{-1.0f, 1.0f};
    const Axis spreadAxis{0.0f, 1.0f};

    g.onPaint = [&ctx, traceDelay, freqAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const auto sm = static_cast<SculptMode>(std::clamp(choiceIndex(ctx, ParamId::sculptMode), 0, 3));
        const float warp = playedOr(ctx, ParamId::delayWarp, graph.sounding());
        const float rate = playedOr(ctx, ParamId::echoRate, graph.sounding());
        const float spread = playedOr(ctx, ParamId::sculptSpread, graph.sounding());
        const double phraseMs = std::max(250.0, static_cast<double>(v.phraseMs));
        const float maxSpanMs = static_cast<float>(std::max(50.0, 0.35 * phraseMs));
        const Axis delayAxis{-maxSpanMs, maxSpanMs};

        char cap[96];
        std::snprintf(cap, sizeof cap, "GROUP DELAY \xce\x94t(f)  \xc2\xb7  WARP %+.0f%%  \xc2\xb7  %.0f ms",
                      warp * 100.0f, phraseMs);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(40.0f, 16000.0f), delayAxis,
                           {{-maxSpanMs * 0.5f, "-", false}, {0.0f, "0 ms", true}, {maxSpanMs * 0.5f, "+", false}});

        std::array<float, kCurvePts> pts{};
        for (int i = 0; i < kCurvePts; ++i) {
            const double u = static_cast<double>(i) / static_cast<double>(kCurvePts - 1);
            const double hz = freqAxis.value(static_cast<float>(u));
            pts[static_cast<std::size_t>(i)] =
                static_cast<float>(law::sculptFrequencyDelayMs(hz, sm, warp, rate, spread, phraseMs));
        }
        traceDelay->set(pts, -maxSpanMs, maxSpanMs);
        traceDelay->draw(canvas, graph, Look::light, 0.5f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::sculptMode) * 19.0f + ctx.model.get(ParamId::echoRate) * 3.0f +
               ctx.model.get(ParamId::captureBars) * 7.0f;
    };
    auto h = handle(ctx.model, "Time Warp / Dispersion", ParamId::delayWarp, ParamId::sculptSpread);
    h.xUnit = unitOn(warpAxis);
    h.xValue = valueOn(warpAxis);
    h.yUnit = unitOn(spreadAxis);
    h.yValue = valueOn(spreadAxis);
    g.addHandle(std::move(h));

    p.valueAt(ParamId::delayWarp, "TIME WARP", 0, 0);
    p.valueAt(ParamId::echoRate, "ECHO DIV", 1, 0);
    p.valueAt(ParamId::sculptSpread, "DISPERSION", 0, 1);
    p.valueAt(ParamId::sculptAmpWeight, "PEAK BIAS", 1, 1);
    p.valueAt(ParamId::sculptPos, "SCRUB", 0, 2);
    p.valueAt(ParamId::morph, "MORPH", 1, 2);
    p.valueAt(ParamId::mix, "MIX", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 3. Guard: Exact Measured LR4 Mono Sub Shield + Unity-Sum Transient Bypass + Quality
std::unique_ptr<Page> guardPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "GUARDRAILS  \xc2\xb7  SUB & TRANSIENTS", [&ctx] {
        return ctx.model.get(ParamId::subShield) >= 0.5f
                   ? ("Mono < " + formatValue(spec(ParamId::subSplit), ctx.model.get(ParamId::subSplit)))
                   : std::string("Sub shield off");
    });
    Page& p = *page;
    p.setRole("Phase-matched LR4 mono sub anchor and unity-sum transient bypass keep drums and sub club-ready.");
    p.toggle(ParamId::subShield, "LR4 Mono Sub Shield");
    p.toggle(ParamId::limit, "True-Peak Safety Limiter");
    p.tokens(ParamId::quality, "FFT RESOLUTION", 10.5f, 10.0f);

    auto& g = p.display();
    g.setInsets(32.0f, 22.0f, 14.0f, 20.0f);
    const auto traceLp = std::make_shared<Trace>();
    const auto traceHp = std::make_shared<Trace>();
    const Axis freqAxis{20.0f, 2000.0f, true};
    const Axis dbAxis{-36.0f, 6.0f};

    g.onPaint = [&ctx, traceLp, traceHp, freqAxis, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const double sr = std::max(v.sampleRate, 8000.0);
        const float split = playedOr(ctx, ParamId::subSplit, graph.sounding());
        const bool subOn = ctx.model.get(ParamId::subShield) >= 0.5f;

        char cap[112];
        std::snprintf(cap, sizeof cap, "LR4 CROSSOVER (EXACT BILINEAR)  \xc2\xb7  %.0f Hz  \xc2\xb7  SUB CORR %+.2f",
                      split, v.subCorr);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(20.0f, 2000.0f), dbAxis,
                           {{-24.0f, "-24", false}, {-12.0f, "-12", false}, {0.0f, "0 dB", true}});

        std::array<float, kCurvePts> lpDb{}, hpDb{};
        for (int i = 0; i < kCurvePts; ++i) {
            const double hz = freqAxis.value(static_cast<float>(i) / static_cast<float>(kCurvePts - 1));
            lpDb[static_cast<std::size_t>(i)] =
                static_cast<float>(20.0 * std::log10(std::max(law::lr4LowpassMag(hz, split, sr), 1.0e-5)));
            hpDb[static_cast<std::size_t>(i)] =
                static_cast<float>(20.0 * std::log10(std::max(law::lr4HighpassMag(hz, split, sr), 1.0e-5)));
        }
        traceHp->set(hpDb, -36.0f, 6.0f);
        traceHp->draw(canvas, graph, Look::ghost, 0.0f);
        traceLp->set(lpDb, -36.0f, 6.0f);
        traceLp->draw(canvas, graph, subOn ? Look::light : Look::ghost, 0.0f);
    };
    g.watch = [&ctx] { return ctx.model.get(ParamId::subShield) * 11.0f; };
    auto h = handleX(ctx.model, "Mono Below", ParamId::subSplit);
    h.xUnit = unitOn(freqAxis);
    h.xValue = valueOn(freqAxis);
    h.fixedY = dbAxis.unit(-6.0f); // LR4 exact -6 dB crossover point!
    g.addHandle(std::move(h));

    p.valueAt(ParamId::subSplit, "MONO BELOW", 0, 0);
    p.valueAt(ParamId::transientBypass, "TRANS BYPASS", 1, 0);
    p.valueAt(ParamId::transientSens, "TRANS SENS", 0, 1);
    p.valueAt(ParamId::width, "WIDTH", 1, 1);
    p.valueAt(ParamId::ceiling, "CEILING", 0, 2);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 2);
    p.valueAt(ParamId::mix, "MIX", 0, 3);
    p.valueAt(ParamId::motion, "MOTION", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 4. Filter: Exact Measured Post-Sculpt TPT SVF + Exact Bilinear Tilt Shelf (< 0.05 dB truth!)
std::unique_ptr<Page> filterPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "POST POLISH  \xc2\xb7  SVF & BILINEAR TILT",
                                       [&ctx] { return choiceOf(ctx, ParamId::filterMode); });
    Page& p = *page;
    p.setRole("Zero-delay feedback SVF and 1 kHz pivoted bilinear tilt finish the upper band above the mono sub.");
    p.tokens(ParamId::filterMode, "FILTER TOPOLOGY", 10.5f, 10.0f);

    auto& g = p.display();
    g.setInsets(32.0f, 22.0f, 14.0f, 20.0f);
    const auto traceSpec = std::make_shared<Trace>();
    const auto traceResp = std::make_shared<Trace>();
    const Axis freqAxis{30.0f, 18000.0f, true};
    const Axis dbAxis{-36.0f, 18.0f};
    const Axis resAxis{0.0f, 0.90f};

    g.onPaint = [&ctx, traceSpec, traceResp, freqAxis, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const double sr = std::max(v.sampleRate, 8000.0);
        const auto mode = static_cast<FilterMode>(std::clamp(choiceIndex(ctx, ParamId::filterMode), 0, 3));
        const float fc = playedOr(ctx, ParamId::filterHz, graph.sounding());
        const float res = playedOr(ctx, ParamId::filterRes, graph.sounding());
        const float tilt = playedOr(ctx, ParamId::toneTilt, graph.sounding());

        char cap[112];
        std::snprintf(cap, sizeof cap, "%s  \xc2\xb7  %s  \xc2\xb7  TILT %+.1f dB",
                      kFilterModeChoices[static_cast<std::size_t>(mode)].data(),
                      formatValue(spec(ParamId::filterHz), fc).c_str(), tilt);
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(
            canvas, graph, freqAxis, hba::kit::frequencyLines(30.0f, 18000.0f), dbAxis,
            {{-24.0f, "-24", false}, {-12.0f, "-12", false}, {0.0f, "0 dB", true}, {12.0f, "+12", false}});

        std::array<float, kCurvePts> specPts{}, respDb{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const double hz = freqAxis.value(u);
            const int idx = std::clamp(static_cast<int>(u * static_cast<float>(TelemetrySnapshot::kSpecBins - 1)), 0,
                                       TelemetrySnapshot::kSpecBins - 1);
            specPts[static_cast<std::size_t>(i)] = -36.0f + 44.0f * v.specOut[static_cast<std::size_t>(idx)];
            respDb[static_cast<std::size_t>(i)] = static_cast<float>(law::postChainMagDb(hz, mode, fc, res, tilt, sr));
        }
        traceSpec->set(specPts, -36.0f, 18.0f);
        traceSpec->draw(canvas, graph, Look::shade, 0.0f);
        traceResp->set(respDb, -36.0f, 18.0f);
        traceResp->draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::filterMode) * 19.0f + ctx.model.effective(ParamId::toneTilt) * 3.0f;
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    auto h = handle(ctx.model, "Cutoff / Resonance", ParamId::filterHz, ParamId::filterRes);
    h.xUnit = unitOn(freqAxis);
    h.xValue = valueOn(freqAxis);
    // Sit right on the 0 dB passband knee at Q=0 and rise into +18 dB peak as resonance climbs
    h.yUnit = [dbAxis, resAxis](float res) { return dbAxis.unit(resAxis.unit(res) * 18.0f); };
    h.yValue = [dbAxis, resAxis](float u) { return resAxis.value(std::clamp(dbAxis.value(u) / 18.0f, 0.0f, 1.0f)); };
    g.addHandle(std::move(h));

    p.valueAt(ParamId::filterHz, "FILTER", 0, 0);
    p.valueAt(ParamId::filterRes, "RESONANCE", 1, 0);
    p.valueAt(ParamId::toneTilt, "TILT", 0, 1);
    p.valueAt(ParamId::width, "WIDTH", 1, 1);
    p.valueAt(ParamId::stereoDecor, "DECORRELATE", 0, 2);
    p.valueAt(ParamId::feedback, "BLOOM", 1, 2);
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
        pages_.push_back(transportPage(ctx));
        pages_.push_back(corpusPage(ctx));
        pages_.push_back(sculptPage(ctx));
        pages_.push_back(guardPage(ctx));
        pages_.push_back(filterPage(ctx));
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

} // namespace cn::ui
