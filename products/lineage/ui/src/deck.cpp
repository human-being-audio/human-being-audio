// SPDX-License-Identifier: AGPL-3.0-or-later
// Lineage 2.0 Deck (281 px): 8 interactive Graph-driven station pages + 6 PR #135 Modulator pages
// + 32-slot Matrix + Responses + Preset Library.
#include "graph_curves.h"
#include "panels.h"

#include <hba/core/note_name.h>
#include <hba/kit/field.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ln::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::handle;
using hba::kit::handleX;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kPlotTop;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
int choiceIndex(Context& ctx, ParamId id) { return static_cast<int>(std::lround(ctx.model.get(id))); }
float playedOr(Context& ctx, ParamId id, bool played) { return played ? ctx.model.effective(id) : ctx.model.get(id); }
bool moved(Context& ctx, ParamId id) {
    return ctx.model.sounding() && std::abs(ctx.model.effective(id) - ctx.model.get(id)) > 1.0e-4f;
}

std::function<float(float)> unitOn(Axis axis) {
    return [axis](float v) { return axis.unit(v); };
}
std::function<float(float)> valueOn(Axis axis) {
    return [axis](float u) { return axis.value(u); };
}

float spectrumAt(const Visuals& v, float hz) {
    if (hz < 20.0f || hz > 20000.0f)
        return -120.0f;
    const float pos = std::clamp(std::log(hz / 20.0f) / std::log(1000.0f), 0.0f, 1.0f) *
                      static_cast<float>(Visuals::kSpectrumBands - 1);
    const auto i = static_cast<std::size_t>(pos);
    const std::size_t j = std::min(i + 1, static_cast<std::size_t>(Visuals::kSpectrumBands - 1));
    return lerp(v.spectrumDb[i], v.spectrumDb[j], pos - static_cast<float>(i));
}

void drawSpectrum(visage::Canvas& canvas, Graph& g, Trace& trace, const Visuals& v, const Axis& axis) {
    if (!v.gate || axis.max < 30.0f)
        return;
    std::array<float, kCurvePoints> db{};
    for (std::size_t i = 0; i < db.size(); ++i) {
        const float x = axis.value(static_cast<float>(i) / static_cast<float>(db.size() - 1));
        db[i] = spectrumAt(v, x);
    }
    trace.set(db, -84.0f, 0.0f);
    trace.draw(canvas, g, Look::shade, 0.0f);
}

// ---------------------------------------------------------------------------------------------
// 0. Play: voicing column, live glide graph, amp ADSR envelope zone, drone key & velocity.

std::unique_ptr<Page> playPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PLAY", [&ctx] { return choiceOf(ctx, ParamId::playMode); });
    Page& p = *page;
    hba::kit::voicingColumn(p, voicing());
    hba::kit::envelopeZone(
        p, "AMP", ParamId::attack, ParamId::decay, ParamId::sustain, ParamId::release, [] { return 0.0f; }, 40.0f,
        150.0f);

    hba::kit::glideGraph(p, voicing(), kCentreX, kPlotTop, kCentreW, 134.0f);

    p.value(ParamId::glide, "GLIDE", kCentreX, 162.0f, 152.0f);
    p.value(ParamId::ampVelocity, "VELOCITY", kCentreX + 168.0f, 162.0f, 152.0f);
    p.value(ParamId::motion, "MOTION", kCentreX + 336.0f, 162.0f, 152.0f);

    auto& droneKey = p.own<hba::kit::Chooser>(ctx, ParamId::droneNote, "DRONE KEY");
    auto& droneHold = p.own<hba::kit::Toggle>(ctx, ParamId::padHold, "Drone hold");
    p.place(droneKey, kCentreX, 224.0f, 152.0f, 22.0f);
    p.place(droneHold, kCentreX + 168.0f, 226.0f, 152.0f, 20.0f);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 1. Core: 7-voice Reese/Virus oscillator bank, fanned unison stack preview, drag for Detune & Tone.

std::unique_ptr<Page> corePage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "CORE  \xc2\xb7  7 VOICES", [&ctx] { return choiceOf(ctx, ParamId::coreMode); });
    Page& p = *page;
    p.tokens(ParamId::coreMode, nullptr, 11.2f, 11.0f);
    p.tokens(ParamId::padProgram, "XY WORLD", 10.6f, 10.0f);

    auto& g = p.display();
    g.setInsets(12.0f, 22.0f, 12.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 8>>();
    const Axis detAxis{0.0f, 80.0f}, toneAxis{0.0f, 1.0f};
    g.onPaint = [&ctx, traces](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        const auto cm = static_cast<CoreMode>(
            std::clamp(choiceIndex(ctx, ParamId::coreMode), 0, static_cast<int>(choices::coreMode.size()) - 1));
        hba::kit::drawCaption(canvas, graph, std::string("GEN 0  \xc2\xb7  ") + choiceOf(ctx, ParamId::coreMode));
        const float line = std::max(1.0f, graph.px(0.8f));
        hline(canvas, graph.plotX(), graph.toY(0.5f), graph.plotW(), line, t.inkA(0.12f));
        for (int k = 1; k < 4; ++k)
            vline(canvas, graph.toX(static_cast<float>(k) / 4.0f), graph.plotY(), graph.plotH(), line,
                  t.inkA(k == 2 ? 0.08f : 0.04f));

        const float tone = playedOr(ctx, ParamId::tone, played);
        const float det = playedOr(ctx, ParamId::detune, played);
        const float uni = playedOr(ctx, ParamId::unison, played);
        const int rings = uni > 0.35f ? 3 : (uni > 0.15f ? 2 : 1);
        for (int r = rings; r >= 1; --r) {
            const float phOff = static_cast<float>(r) * (0.045f + 0.0018f * det);
            const auto wL = coreWaveCurve(cm, tone, phOff);
            const auto wR = coreWaveCurve(cm, tone, -phOff);
            (*traces)[static_cast<std::size_t>(r * 2 - 1)].set(wL, -1.25f, 1.25f);
            (*traces)[static_cast<std::size_t>(r * 2 - 1)].draw(canvas, graph, Look::ghost, -1.0f, 0.55f);
            (*traces)[static_cast<std::size_t>(r * 2)].set(wR, -1.25f, 1.25f);
            (*traces)[static_cast<std::size_t>(r * 2)].draw(canvas, graph, Look::ghost, -1.0f, 0.55f);
        }
        if (played && moved(ctx, ParamId::tone)) {
            const auto rest = coreWaveCurve(cm, ctx.model.get(ParamId::tone), 0.0f);
            (*traces)[7].set(rest, -1.25f, 1.25f);
            (*traces)[7].draw(canvas, graph, Look::ghost);
        }
        const auto mainW = coreWaveCurve(cm, tone, 0.0f);
        (*traces)[0].set(mainW, -1.25f, 1.25f);
        (*traces)[0].draw(canvas, graph, Look::light, 0.5f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::coreMode) * 17.0f + ctx.model.get(ParamId::unison) * 5.0f +
               ctx.model.get(ParamId::detune) * 0.23f + ctx.model.get(ParamId::tone) * 3.7f;
    };
    auto hCore = handle(ctx.model, "Detune / Tone", ParamId::detune, ParamId::tone);
    hCore.xUnit = unitOn(detAxis);
    hCore.xValue = valueOn(detAxis);
    hCore.yUnit = unitOn(toneAxis);
    hCore.yValue = valueOn(toneAxis);
    g.addHandle(std::move(hCore));

    p.valueAt(ParamId::tone, "CORE TONE", 0, 0);
    p.valueAt(ParamId::unison, "UNISON", 1, 0);
    p.valueAt(ParamId::detune, "DETUNE", 0, 1);
    p.valueAt(ParamId::motion, "MOTION", 1, 1);
    p.valueAt(ParamId::width, "WIDTH", 0, 2);
    p.valueAt(ParamId::glide, "GLIDE", 1, 2);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 2. Filter 1: 9-mode Virus/Neuro filter drawn with exact bilinear transfer laws + live spectrum.

std::unique_ptr<Page> filt1Page(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FILTER 1  \xc2\xb7  PRE-DRIVE",
                                       [&ctx] { return choiceOf(ctx, ParamId::filt1Mode); });
    Page& p = *page;
    p.tokens(ParamId::filt1Mode, nullptr, 11.0f, 10.0f);

    const Axis freqAxis{kFreqMinHz, kFreqMaxHz, true};
    const Axis dbAxis{kFilterFloorDb, kFilterCeilingDb, false};
    const Axis resAxis{0.0f, 0.96f, false};

    auto& g = p.display();
    g.setInsets(26.0f, 20.0f, 10.0f, 18.0f);
    auto liveT = std::make_shared<Trace>(), restT = std::make_shared<Trace>(), specT = std::make_shared<Trace>();
    g.onPaint = [&ctx, freqAxis, dbAxis, liveT, restT, specT](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const bool played = graph.sounding();
        const double osRate = v.sampleRate * static_cast<double>(std::max(1, v.oversampling));
        const auto fm = static_cast<Filt1Mode>(
            std::clamp(choiceIndex(ctx, ParamId::filt1Mode), 0, static_cast<int>(choices::filt1Mode.size()) - 1));

        std::string caption = choiceOf(ctx, ParamId::filt1Mode) + "  RESPONSE";
        if (fm == Filt1Mode::freqShift) {
            char buf[64];
            const double shiftHz = law::freqShiftHz(static_cast<double>(playedOr(ctx, ParamId::filt1Hz, played)));
            std::snprintf(buf, sizeof buf, "FREQSHIFT  %+.1f Hz  \xc2\xb7  ALLPASS 0 dB", shiftHz);
            caption = buf;
        }
        hba::kit::drawCaption(canvas, graph, caption);
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(kFreqMinHz, kFreqMaxHz), dbAxis,
                           {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB", true}, {12.0f, "+12"}});
        drawSpectrum(canvas, graph, *specT, v, freqAxis);

        if (played && (moved(ctx, ParamId::filt1Hz) || moved(ctx, ParamId::filt1Res) ||
                       (fm == Filt1Mode::variSlope && moved(ctx, ParamId::tone)))) {
            const auto rCurve = filt1DbCurve(fm, ctx.model.get(ParamId::filt1Hz), ctx.model.get(ParamId::filt1Res),
                                             ctx.model.get(ParamId::tone), osRate);
            restT->set(rCurve, dbAxis.min, dbAxis.max);
            restT->draw(canvas, graph, Look::ghost);
        }
        const auto lCurve =
            filt1DbCurve(fm, playedOr(ctx, ParamId::filt1Hz, played), playedOr(ctx, ParamId::filt1Res, played),
                         playedOr(ctx, ParamId::tone, played), osRate);
        liveT->set(lCurve, dbAxis.min, dbAxis.max);
        liveT->draw(canvas, graph, Look::light, dbAxis.unit(0.0f));
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::filt1Mode) * 19.0f + ctx.model.get(ParamId::tone) * 3.1f +
               static_cast<float>(v.oversampling) * 0.41f + static_cast<float>(v.sampleRate) * 1.0e-4f;
    };
    auto hF1 = handle(ctx.model, "Filter 1", ParamId::filt1Hz, ParamId::filt1Res);
    hF1.xUnit = unitOn(freqAxis);
    hF1.xValue = valueOn(freqAxis);
    hF1.yUnit = unitOn(resAxis);
    hF1.yValue = valueOn(resAxis);
    g.addHandle(std::move(hF1));

    p.valueAt(ParamId::filt1Hz, "CUTOFF", 0, 0);
    p.valueAt(ParamId::filt1Res, "RESONANCE", 1, 0);
    p.valueAt(ParamId::filt1Keytrack, "KEYTRACK", 0, 1);
    p.valueAt(ParamId::tone, "SLOPE / TONE", 1, 1);
    p.valueAt(ParamId::drive, "DRIVE", 0, 2);
    p.valueAt(ParamId::subSplit, "SUB SPLIT", 1, 2);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 3. Drive: 14-mode ADAA2 / Spice / Rate+Follow transfer function graph.

std::unique_ptr<Page> drivePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "DRIVE  \xc2\xb7  ADAA2 SHAPER",
                                       [&ctx] { return choiceOf(ctx, ParamId::driveType); });
    Page& p = *page;
    p.tokens(ParamId::driveType, nullptr, 10.4f, 8.5f);

    const Axis xAxis{-1.0f, 1.0f}, yAxis{-1.25f, 1.25f}, drvAxis{0.0f, 1.0f};
    auto& g = p.display();
    g.setInsets(22.0f, 20.0f, 10.0f, 18.0f);
    auto liveT = std::make_shared<Trace>(), restT = std::make_shared<Trace>(), linT = std::make_shared<Trace>();
    {
        std::array<float, kCurvePoints> diag{};
        for (std::size_t i = 0; i < diag.size(); ++i)
            diag[i] = -1.0f + 2.0f * static_cast<float>(i) / static_cast<float>(diag.size() - 1);
        linT->set(diag, yAxis.min, yAxis.max);
    }
    g.onPaint = [&ctx, xAxis, yAxis, liveT, restT, linT](visage::Canvas& canvas, Graph& graph) {
        const bool played = graph.sounding();
        const auto dt = static_cast<DriveType>(
            std::clamp(choiceIndex(ctx, ParamId::driveType), 0, static_cast<int>(choices::driveType.size()) - 1));
        hba::kit::drawCaption(canvas, graph, choiceOf(ctx, ParamId::driveType) + "  TRANSFER");
        hba::kit::drawGrid(canvas, graph, xAxis, {{-1.0f, "-1"}, {0.0f, "0", true}, {1.0f, "+1"}}, yAxis,
                           {{-1.0f, "-1"}, {0.0f, "0", true}, {1.0f, "+1"}});

        linT->draw(canvas, graph, Look::ghost, -1.0f, 0.35f);

        if (played && (moved(ctx, ParamId::drive) || moved(ctx, ParamId::asym))) {
            const auto rC = shaperTransferCurve(dt, ctx.model.get(ParamId::drive), ctx.model.get(ParamId::asym));
            restT->set(rC, yAxis.min, yAxis.max);
            restT->draw(canvas, graph, Look::ghost);
        }
        const auto lC =
            shaperTransferCurve(dt, playedOr(ctx, ParamId::drive, played), playedOr(ctx, ParamId::asym, played));
        liveT->set(lC, yAxis.min, yAxis.max);
        liveT->draw(canvas, graph, Look::light, yAxis.unit(0.0f));
    };
    g.watch = [&ctx] { return ctx.model.get(ParamId::driveType) * 23.0f; };
    auto hDrv = handle(ctx.model, "Asym / Drive", ParamId::asym, ParamId::drive);
    hDrv.xUnit = unitOn(xAxis);
    hDrv.xValue = valueOn(xAxis);
    hDrv.yUnit = unitOn(drvAxis);
    hDrv.yValue = valueOn(drvAxis);
    g.addHandle(std::move(hDrv));

    p.valueAt(ParamId::drive, "DRIVE", 0, 0);
    p.valueAt(ParamId::asym, "ASYMMETRY", 1, 0);
    p.valueAt(ParamId::postDrive, "POST DRIVE", 0, 1);
    p.valueAt(ParamId::postTone, "POST TONE", 1, 1);
    p.valueAt(ParamId::outputGain, "OUTPUT", 0, 2);
    p.valueAt(ParamId::ceiling, "CEILING", 1, 2);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 4. Filter 2: Stereo Dual Notch / 12-Pole Phaser / Peak response (draws BOTH Left & Right!).

std::unique_ptr<Page> filt2Page(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FILTER 2  \xc2\xb7  POST-DRIVE",
                                       [&ctx] { return choiceOf(ctx, ParamId::filt2Mode); });
    Page& p = *page;
    p.tokens(ParamId::filt2Mode, nullptr, 11.2f, 11.0f);

    const Axis freqAxis{kFreqMinHz, kFreqMaxHz, true};
    const Axis dbAxis{kFilterFloorDb, kFilterCeilingDb, false};
    const Axis resAxis{0.0f, 0.95f, false};

    auto& g = p.display();
    g.setInsets(26.0f, 20.0f, 10.0f, 18.0f);
    auto leftT = std::make_shared<Trace>(), rightT = std::make_shared<Trace>(), specT = std::make_shared<Trace>();
    g.onPaint = [&ctx, freqAxis, dbAxis, leftT, rightT, specT](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const bool played = graph.sounding();
        const double osRate = v.sampleRate * static_cast<double>(std::max(1, v.oversampling));
        const auto fm = static_cast<Filt2Mode>(
            std::clamp(choiceIndex(ctx, ParamId::filt2Mode), 0, static_cast<int>(choices::filt2Mode.size()) - 1));

        hba::kit::drawCaption(canvas, graph, choiceOf(ctx, ParamId::filt2Mode) + "  STEREO L/R");
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(kFreqMinHz, kFreqMaxHz), dbAxis,
                           {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB", true}, {12.0f, "+12"}});
        drawSpectrum(canvas, graph, *specT, v, freqAxis);

        const float fc = playedOr(ctx, ParamId::filt2Hz, played);
        const float res = playedOr(ctx, ParamId::filt2Res, played);
        const float w = playedOr(ctx, ParamId::width, played);
        const auto cR = filt2DbCurve(fm, fc, res, w, true, osRate);
        rightT->set(cR, dbAxis.min, dbAxis.max);
        rightT->draw(canvas, graph, Look::ink, -1.0f, 0.55f);

        const auto cL = filt2DbCurve(fm, fc, res, w, false, osRate);
        leftT->set(cL, dbAxis.min, dbAxis.max);
        leftT->draw(canvas, graph, Look::light, dbAxis.unit(0.0f));
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::filt2Mode) * 19.0f + ctx.model.get(ParamId::width) * 5.3f +
               static_cast<float>(v.oversampling) * 0.41f + static_cast<float>(v.sampleRate) * 1.0e-4f;
    };
    auto hF2 = handle(ctx.model, "Filter 2", ParamId::filt2Hz, ParamId::filt2Res);
    hF2.xUnit = unitOn(freqAxis);
    hF2.xValue = valueOn(freqAxis);
    hF2.yUnit = unitOn(resAxis);
    hF2.yValue = valueOn(resAxis);
    g.addHandle(std::move(hF2));

    p.valueAt(ParamId::filt2Hz, "CUTOFF", 0, 0);
    p.valueAt(ParamId::filt2Res, "RESONANCE", 1, 0);
    p.valueAt(ParamId::width, "STEREO WIDTH", 0, 1);
    p.valueAt(ParamId::density, "DENSITY", 1, 1);
    p.valueAt(ParamId::disperse, "DISPERSE", 0, 2);
    p.valueAt(ParamId::genMix, "GEN MIX", 1, 2);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 5. Strata: Non-destructive multi-generation resampling deck & 16-grain Freeze synthesizer.
//    STRATA / GRAIN tabs auto-follow Freeze mode while keeping both tabs one click away!

std::unique_ptr<Page> strataPage(Context& ctx) {
    const auto isFreezeMode = [&ctx] {
        return choiceIndex(ctx, ParamId::strataDir) == static_cast<int>(StrataDir::freeze);
    };
    auto strataTab = std::make_shared<int>(isFreezeMode() ? 1 : 0);
    auto appliedTab = std::make_shared<int>(-1);
    auto syncTabNow = std::make_shared<std::function<void()>>();

    auto page = std::make_unique<Page>(ctx, "STRATA  \xc2\xb7  RESAMPLING",
                                       [&ctx] { return choiceOf(ctx, ParamId::strataDir); });
    Page& p = *page;
    p.setTabs(
        {"STRATA", "GRAIN"}, [strataTab] { return *strataTab; },
        [&p, strataTab, syncTabNow](int i) {
            *strataTab = i;
            if (*syncTabNow)
                (*syncTabNow)();
            p.redraw();
        });
    p.tokens(ParamId::strataDir, nullptr, 10.8f, 9.5f);
    p.tokens(ParamId::strataBlend, "CROSSOVER", 10.6f, 10.0f);
    p.tokens(ParamId::strataRoute, "ROUTING", 10.6f, 10.0f);
    p.chooser(ParamId::printBars, "PRINT LENGTH");

    auto& keytrackToggle = p.own<hba::kit::Toggle>(ctx, ParamId::strataKeytrack, "Keytrack");
    auto& grainSyncToggle = p.own<hba::kit::Toggle>(ctx, ParamId::grainSync, "Grain sync");

    const auto paintStrataWave = [&ctx, isFreezeMode](visage::Canvas& canvas, Graph& graph, bool showInset) {
        const auto& t = ctx.theme;
        const auto& v = ctx.model.visuals();
        const bool played = graph.sounding();
        const bool freeze = isFreezeMode();
        const float px0 = graph.plotX(), py0 = graph.plotY(), pw = graph.plotW(), ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;

        const std::string label = ctx.model.printLabel();
        std::string cap;
        if (v.hasPrint && (freeze || showInset)) {
            const bool sync = ctx.model.get(ParamId::grainSync) >= 0.5f;
            const float gLen = playedOr(ctx, ParamId::grainLen, played);
            const float gOvl = playedOr(ctx, ParamId::grainOverlap, played);
            const float gStr = playedOr(ctx, ParamId::grainStretch, played);
            const std::string lenStr =
                sync ? std::string(law::kGrainSyncDivs[static_cast<std::size_t>(law::grainSyncIndex(gLen))].label)
                     : ctx.model.format(ParamId::grainLen, gLen);
            cap = label + "  \xc2\xb7  " + lenStr + "  \xc2\xb7  " + ctx.model.format(ParamId::grainOverlap, gOvl) +
                  "  \xc2\xb7  " + ctx.model.format(ParamId::grainStretch, gStr);
        } else {
            cap = v.hasPrint
                      ? (label + "  \xc2\xb7  ROOT " + hba::core::midiNoteName(v.printRootMidi, false))
                      : (label != "GEN 1 LIVE" ? label : std::string("STRATA BUFFER  \xc2\xb7  CLICK PRINT ON STAGE"));
        }
        hba::kit::drawCaption(canvas, graph, cap);
        hline(canvas, px0, midY, pw, 1.0f, t.inkA(0.10f));

        // Active loop or Freeze scan aperture
        const float lx0 = px0 + v.loopStartNorm * pw;
        const float lx1 = px0 + v.loopEndNorm * pw;
        if (v.hasPrint) {
            canvas.setColor(hba::ui::colour::withAlpha(worldColour::strata, 0.14f));
            canvas.rectangle(lx0, py0, std::max(graph.px(2.0f), lx1 - lx0), ph);
            canvas.setColor(hba::ui::colour::withAlpha(worldColour::strata, 0.65f));
            canvas.rectangle(lx0, py0, graph.px(1.4f), ph);
            canvas.rectangle(lx1 - graph.px(1.4f), py0, graph.px(1.4f), ph);
        }

        // 192-point waveform canyon
        const auto peaks = ctx.model.printPeaks();
        constexpr int kN = PrintBuffer::kWaveformPoints;
        const float barW = std::max(graph.px(1.2f), pw / static_cast<float>(kN) * 0.72f);
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const float pk =
                v.hasPrint ? peaks[static_cast<std::size_t>(i)] : (0.10f + 0.08f * std::abs(std::sin(u * 18.0f)));
            const bool inside = !v.hasPrint || (u >= v.loopStartNorm && u <= v.loopEndNorm);
            const float bh = std::max(graph.px(1.5f), pk * ph * 0.44f);
            canvas.setColor(v.hasPrint ? (inside ? hba::ui::colour::lerpArgb(worldColour::strata, t.accent, pk * 0.4f)
                                                 : hba::ui::colour::withAlpha(worldColour::strata, 0.25f))
                                       : t.inkA(0.20f));
            canvas.rectangle(px0 + u * pw, midY - bh, barW, bh * 2.0f);
        }

        // Live active granular capsules in Freeze mode (emerald forward, violet reverse, vertical offset = L/R pan)
        if (v.hasPrint && freeze && v.activeGrainCount > 0) {
            const int cnt = std::clamp(v.activeGrainCount, 0, TelemetrySnapshot::kMaxVisualGrains);
            const float gSec = static_cast<float>(law::grainDurationSec(
                playedOr(ctx, ParamId::grainLen, played), ctx.model.get(ParamId::grainSync) >= 0.5f, v.bpm));
            const float gw = std::max(graph.px(2.6f), pw * std::clamp(gSec / 2.8f, 0.006f, 0.055f));
            for (int gi = 0; gi < cnt; ++gi) {
                const auto& gv = v.grains[static_cast<std::size_t>(gi)];
                if (gv.env <= 0.01f)
                    continue;
                const float gx = px0 + std::clamp(gv.posNorm, 0.0f, 1.0f) * pw;
                const float gy = midY - gv.pan * ph * 0.24f;
                const float gh = ph * (0.14f + 0.36f * gv.env);
                const unsigned gCol = gv.dir < 0.0f ? worldColour::abyss : t.accent;
                canvas.setColor(hba::ui::colour::withAlpha(gCol, 0.16f * gv.env));
                canvas.roundedRectangle(gx - gw * 0.5f, gy - gh * 0.5f, gw, gh, graph.px(2.0f));
                canvas.setColor(hba::ui::colour::withAlpha(gCol, 0.85f * gv.env));
                canvas.rectangle(gx - graph.px(0.9f), gy - gh * 0.5f, graph.px(1.8f), gh);
                const float dot = graph.px(3.5f + 2.5f * gv.env);
                canvas.setColor(hba::ui::colour::withAlpha(0xffffffffu, 0.85f * gv.env));
                canvas.circle(gx - dot * 0.5f, gy - dot * 0.5f, dot);
            }
        }

        if (v.hasPrint) {
            const float phX = px0 + v.playheadNorm * pw;
            canvas.setColor(hba::ui::colour::withAlpha(worldColour::strata, 0.30f));
            canvas.rectangle(phX - graph.px(3.0f), py0, graph.px(6.0f), ph);
            canvas.setColor(0xffffffffu);
            canvas.rectangle(phX - graph.px(0.8f), py0, graph.px(1.6f), ph);
        }

        // Exact Grain Window & Overlap cadence preview inset (drawn from ln::law::grainWindow!)
        if (freeze || showInset) {
            const float shape = playedOr(ctx, ParamId::grainShape, played);
            const float ovl = std::clamp(playedOr(ctx, ParamId::grainOverlap, played), 0.25f, 8.0f);
            const float boxW = graph.px(112.0f), boxH = graph.px(38.0f);
            const float bx = px0 + graph.px(8.0f), by = py0 + ph - boxH - graph.px(6.0f);
            canvas.setColor(0xd009090bu);
            canvas.roundedRectangle(bx, by, boxW, boxH, graph.px(4.0f));
            canvas.setColor(t.inkA(freeze ? 0.22f : 0.10f));
            canvas.roundedRectangleBorder(bx, by, boxW, boxH, graph.px(4.0f), 1.0f);

            caps(canvas, ctx, "WINDOW", bx + graph.px(6.0f), by + graph.px(3.0f), graph.px(10.0f),
                 freeze ? 0.50f : 0.28f, 7.2f);
            text(canvas, ctx, ctx.model.format(ParamId::grainOverlap, ovl), bx + boxW - graph.px(44.0f),
                 by + graph.px(2.0f), graph.px(38.0f), graph.px(11.0f), 7.5f, freeze ? 0.72f : 0.35f, Weight::medium,
                 visage::Font::kRight);

            const float wx0 = bx + graph.px(6.0f), wy0 = by + graph.px(15.0f);
            const float ww = boxW - graph.px(12.0f), wh = boxH - graph.px(19.0f);
            const float grainFrac =
                0.24f; // Center grain takes 24% of inset width: sparse gaps & 8x overlap both clear!
            const float hopFrac = grainFrac / ovl;
            const float centerStart = 0.5f - grainFrac * 0.5f;

            canvas.saveState();
            canvas.trimClampBounds(wx0, wy0 - graph.px(1.0f), ww, wh + graph.px(2.0f));
            hline(canvas, wx0, wy0 + wh, ww, 1.0f, t.inkA(0.10f));

            const auto strokeWindowAt = [&](float startFrac, unsigned col, float strokePx) {
                if (startFrac + grainFrac < -0.05f || startFrac > 1.05f)
                    return;
                visage::Path wp;
                constexpr int kPts = 28;
                for (int k = 0; k <= kPts; ++k) {
                    const float u = static_cast<float>(k) / static_cast<float>(kPts);
                    const float env = static_cast<float>(law::grainWindow(u, shape));
                    const float sx = wx0 + (startFrac + u * grainFrac) * ww;
                    const float sy = wy0 + (1.0f - env) * wh;
                    if (k == 0)
                        wp.moveTo(sx, sy);
                    else
                        wp.lineTo(sx, sy);
                }
                canvas.setColor(col);
                canvas.stroke(wp, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(strokePx));
            };

            const int maxNeighbors = std::clamp(static_cast<int>(std::ceil(ovl)), 1, 4);
            for (int k = -maxNeighbors; k <= maxNeighbors; ++k) {
                if (k == 0)
                    continue;
                strokeWindowAt(centerStart + static_cast<float>(k) * hopFrac, t.inkA(freeze ? 0.28f : 0.14f), 1.0f);
            }
            strokeWindowAt(centerStart, freeze ? t.accent : t.inkA(0.45f), 1.6f);
            canvas.restoreState();
        }
    };

    const auto watchStrata = [&ctx] {
        const auto& v = ctx.model.visuals();
        return (v.hasPrint ? 1000.0f : 0.0f) + static_cast<float>(v.generation) * 7.0f +
               static_cast<float>(v.printRootMidi) * 0.13f +
               static_cast<float>(ctx.model.printRevision() & 0xffffu) * 0.29f + v.loopStartNorm * 13.7f +
               v.loopEndNorm * 17.3f + v.playheadNorm * 23.1f + static_cast<float>(v.activeGrainCount) * 3.7f +
               ctx.model.get(ParamId::strataDir) * 31.0f + ctx.model.get(ParamId::grainLen) * 0.071f +
               ctx.model.get(ParamId::grainOverlap) * 5.3f + ctx.model.get(ParamId::grainStretch) * 7.9f +
               ctx.model.get(ParamId::grainShape) * 11.1f + ctx.model.get(ParamId::grainSync) * 53.0f +
               static_cast<float>(v.bpm) * 0.019f;
    };

    const Axis posAxis{0.0f, 1.0f}, spanAxis{0.05f, 1.0f};
    const Axis lenAxis{spec(ParamId::grainLen).min, spec(ParamId::grainLen).max, true};

    auto& gStrata = p.display();
    gStrata.setInsets(12.0f, 22.0f, 12.0f, 18.0f);
    gStrata.onPaint = [paintStrataWave](visage::Canvas& canvas, Graph& graph) {
        paintStrataWave(canvas, graph, false);
    };
    gStrata.watch = watchStrata;
    auto hStrata = handle(ctx.model, "Pos / Span", ParamId::strataPos, ParamId::strataSpan);
    hStrata.xUnit = unitOn(posAxis);
    hStrata.xValue = valueOn(posAxis);
    hStrata.yUnit = unitOn(spanAxis);
    hStrata.yValue = valueOn(spanAxis);
    gStrata.addHandle(std::move(hStrata));

    auto& gGrain = p.display();
    gGrain.setInsets(12.0f, 22.0f, 12.0f, 18.0f);
    gGrain.onPaint = [paintStrataWave](visage::Canvas& canvas, Graph& graph) { paintStrataWave(canvas, graph, true); };
    gGrain.watch = watchStrata;
    auto hGrain = handle(ctx.model, "Pos / Length", ParamId::strataPos, ParamId::grainLen);
    hGrain.xUnit = unitOn(posAxis);
    hGrain.xValue = valueOn(posAxis);
    hGrain.yUnit = unitOn(lenAxis);
    hGrain.yValue = valueOn(lenAxis);
    gGrain.addHandle(std::move(hGrain));

    // Tab 0 (STRATA): classic 8 playback, pitch, crossover & post-sculpt controls
    auto& tGenMix = p.valueAt(ParamId::genMix, "GEN MIX", 0, 0);
    auto& tPosStrata = p.valueAt(ParamId::strataPos, "START POS", 1, 0);
    auto& tSpan = p.valueAt(ParamId::strataSpan, "LOOP SPAN", 0, 1);
    auto& tPitch = p.valueAt(ParamId::strataPitch, "PITCH", 1, 1);
    auto& tFine = p.valueAt(ParamId::strataFine, "FINE TUNE", 0, 2);
    auto& tFade = p.valueAt(ParamId::strataFade, "LOOP XFADE", 1, 2);
    tFade.setRelevant([isFreezeMode] { return !isFreezeMode(); });
    auto& tSplit = p.valueAt(ParamId::strataSplit, "BAND SPLIT", 0, 3);
    tSplit.setRelevant(
        [&ctx] { return choiceIndex(ctx, ParamId::strataBlend) != static_cast<int>(StrataBlend::full); });
    auto& tPostDrive = p.valueAt(ParamId::postDrive, "POST DRIVE", 1, 3);
    std::array<hba::kit::Tape*, 8> strataTapes{&tGenMix, &tPosStrata, &tSpan,  &tPitch,
                                               &tFine,   &tFade,      &tSplit, &tPostDrive};

    // Tab 1 (GRAIN): modern granular Freeze controls (all 8 automatable & modulatable!)
    auto& tPosGrain = p.valueAt(ParamId::strataPos, "START POS", 0, 0);
    auto& tStretch = p.valueAt(ParamId::grainStretch, "STRETCH", 1, 0);
    auto& tLength = p.valueAt(ParamId::grainLen, "LENGTH", 0, 1);
    tLength.setText([&ctx](float real) {
        if (ctx.model.get(ParamId::grainSync) >= 0.5f)
            return std::string(law::kGrainSyncDivs[static_cast<std::size_t>(law::grainSyncIndex(real))].label);
        return ctx.model.format(ParamId::grainLen, real);
    });
    tLength.setGrid([&ctx] {
        std::vector<hba::kit::Tape::GridTick> ticks;
        if (ctx.model.get(ParamId::grainSync) >= 0.5f) {
            for (std::size_t i = 0; i < law::kGrainSyncDivs.size(); ++i)
                ticks.push_back(
                    {law::grainSyncParamMs(static_cast<int>(i)), std::string(law::kGrainSyncDivs[i].label)});
        }
        return ticks;
    });
    auto& tOverlap = p.valueAt(ParamId::grainOverlap, "OVERLAP", 1, 1);
    tOverlap.setGrid([] {
        static constexpr std::array<float, 11> kSteps{0.25f, 0.33f, 0.5f, 0.75f, 1.0f, 1.5f,
                                                      2.0f,  3.0f,  4.0f, 6.0f,  8.0f};
        std::vector<hba::kit::Tape::GridTick> ticks;
        for (float v : kSteps)
            ticks.push_back({v, formatValue(spec(ParamId::grainOverlap), v)});
        return ticks;
    });
    auto& tWindow = p.valueAt(ParamId::grainShape, "WINDOW", 0, 2);
    auto& tSpray = p.valueAt(ParamId::grainSpray, "SPRAY", 1, 2);
    auto& tReverse = p.valueAt(ParamId::grainReverse, "REVERSE", 0, 3);
    auto& tSpread = p.valueAt(ParamId::grainSpread, "GRAIN PAN", 1, 3);
    for (auto* tp : {&tStretch, &tLength, &tOverlap, &tWindow, &tSpray, &tReverse, &tSpread})
        tp->setRelevant(isFreezeMode);
    std::array<hba::kit::Tape*, 8> grainTapes{&tPosGrain, &tStretch, &tLength,  &tOverlap,
                                              &tWindow,   &tSpray,   &tReverse, &tSpread};

    // Place Keytrack + Grain sync toggles side-by-side cleanly beneath Print Length
    auto beforeLayout = std::move(p.onLayout);
    p.onLayout = [&p, &keytrackToggle, &grainSyncToggle, beforeLayout = std::move(beforeLayout)] {
        if (beforeLayout)
            beforeLayout();
        const float y = p.leftBottom() + p.px(2.0f);
        keytrackToggle.setBounds(p.px(kLeftX), y, p.px(136.0f), p.px(20.0f));
        grainSyncToggle.setBounds(p.px(kLeftX + 144.0f), y, p.px(140.0f), p.px(20.0f));
    };

    const auto hideTape = [&ctx](hba::kit::Tape* tp) {
        if (!tp->isVisible())
            return;
        for (auto* child : tp->children()) {
            if (auto* field = dynamic_cast<hba::kit::EditField*>(child); field != nullptr && field->isOpen())
                field->finish(false);
        }
        ctx.settle(tp->id());
        tp->mouseExit({});
        tp->setVisible(false);
    };
    const auto hideGraph = [](Graph& g) {
        if (!g.isVisible())
            return;
        g.mouseExit({});
        g.setVisible(false);
    };

    const auto applyTab = [strataTapes, grainTapes, &gStrata, &gGrain, &grainSyncToggle, appliedTab, hideTape,
                           hideGraph](bool showGrain, bool freeze) {
        if (showGrain) {
            hideGraph(gStrata);
            gGrain.setVisible(true);
            for (auto* tp : strataTapes)
                hideTape(tp);
            for (auto* tp : grainTapes)
                tp->setVisible(true);
        } else {
            hideGraph(gGrain);
            gStrata.setVisible(true);
            for (auto* tp : grainTapes)
                hideTape(tp);
            for (auto* tp : strataTapes)
                tp->setVisible(true);
        }
        grainSyncToggle.setVisible(freeze || showGrain);
        *appliedTab = showGrain ? 1 : 0;
    };
    *syncTabNow = [applyTab, strataTab, isFreezeMode] { applyTab(*strataTab == 1, isFreezeMode()); };
    (*syncTabNow)();

    p.onTick = [&ctx, isFreezeMode, strataTab, appliedTab, applyTab, &tLength, wasFreeze = isFreezeMode(),
                wasSync = (ctx.model.get(ParamId::grainSync) >= 0.5f)]() mutable {
        const bool freeze = isFreezeMode();
        const bool freezeChanged = (freeze != wasFreeze);
        if (freezeChanged) {
            wasFreeze = freeze;
            *strataTab = freeze ? 1 : 0;
        }
        const bool sync = ctx.model.get(ParamId::grainSync) >= 0.5f;
        const bool syncChanged = (sync != wasSync);
        if (syncChanged) {
            wasSync = sync;
            tLength.redraw();
        }
        const int tab = *strataTab;
        const bool tabChanged = (tab != *appliedTab);
        if (tabChanged || syncChanged || freezeChanged) {
            applyTab(tab == 1, freeze);
            return true;
        }
        return false;
    };
    return page;
}

// ---------------------------------------------------------------------------------------------
// 6. Sub: Phase-locked mono sub waveform + LR4 sub-split crossover + 360° phase rotator.

std::unique_ptr<Page> subPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SUB  \xc2\xb7  PHASE-LOCKED MONO", [&ctx] {
        return ctx.model.format(ParamId::subSplit, ctx.model.get(ParamId::subSplit));
    });
    Page& p = *page;
    p.chooser(ParamId::droneNote, "DRONE KEY");
    p.tokens(ParamId::octave, "OCTAVE", 11.0f, 10.0f);
    p.toggle(ParamId::padHold, "Drone hold");
    p.setNote("Sub stays 100% mono below\nthe LR4 Sub Split even at\n100% Width & pitched Strata.");

    // Top plot: phase-locked sub waveform (2 periods) with warmth harmonics & 360° phase shift
    // Bottom plot: exact LR4 Sub Split crossover (Sub LP + Gen 1/2 HP)
    const Axis phAxis{0.0f, 360.0f}, lvlAxis{0.0f, 1.0f};
    auto& waveG = p.display(kCentreX, kPlotTop, kCentreW, 120.0f);
    waveG.setInsets(12.0f, 20.0f, 12.0f, 10.0f);
    auto subT = std::make_shared<Trace>(), fundT = std::make_shared<Trace>();
    waveG.onPaint = [&ctx, subT, fundT](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, "PHASE-LOCKED SUB  \xc2\xb7  2ND/3RD WARMTH");
        hline(canvas, graph.plotX(), graph.toY(0.5f), graph.plotW(), 1.0f, t.inkA(0.12f));
        const float lvl = playedOr(ctx, ParamId::subLevel, played);
        const float warm = playedOr(ctx, ParamId::subWarmth, played);
        const float ph = playedOr(ctx, ParamId::subPhase, played);
        const auto pure = subWaveCurve(lvl, 0.0f, ph);
        fundT->set(pure, -1.15f, 1.15f);
        fundT->draw(canvas, graph, Look::ghost);
        const auto shaped = subWaveCurve(lvl, warm, ph);
        subT->set(shaped, -1.15f, 1.15f);
        subT->draw(canvas, graph, Look::light, 0.5f);
    };
    waveG.watch = [&ctx] { return ctx.model.get(ParamId::subLevel); };
    auto hSubWave = handle(ctx.model, "Phase / Warmth", ParamId::subPhase, ParamId::subWarmth);
    hSubWave.xUnit = unitOn(phAxis);
    hSubWave.xValue = valueOn(phAxis);
    hSubWave.yUnit = unitOn(lvlAxis);
    hSubWave.yValue = valueOn(lvlAxis);
    waveG.addHandle(std::move(hSubWave));

    const Axis freqAxis{20.0f, 1000.0f, true};
    const Axis dbAxis{-36.0f, 6.0f, false};
    auto& xoverG = p.display(kCentreX, kPlotTop + 132.0f, kCentreW, 124.0f);
    xoverG.setInsets(26.0f, 20.0f, 10.0f, 18.0f);
    auto lpT = std::make_shared<Trace>(), hpT = std::make_shared<Trace>();
    xoverG.onPaint = [&ctx, freqAxis, dbAxis, lpT, hpT](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const bool played = graph.sounding();
        const float split = playedOr(ctx, ParamId::subSplit, played);
        hba::kit::drawCaption(canvas, graph, "LR4 SUB SPLIT CROSSOVER");
        hba::kit::drawGrid(canvas, graph, freqAxis,
                           {{30.0f, "30"}, {60.0f, "60"}, {100.0f, "100 Hz", true}, {200.0f, "200"}, {500.0f, "500"}},
                           dbAxis, {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB", true}});
        std::array<float, kCurvePoints> lp{}, hp{};
        for (std::size_t i = 0; i < kCurvePoints; ++i) {
            const double hz =
                static_cast<double>(freqAxis.value(static_cast<float>(i) / static_cast<float>(kCurvePoints - 1)));
            lp[i] = static_cast<float>(std::clamp(law::toDb(law::lr4LowpassMag(hz, split, v.sampleRate)), -42.0, 6.0));
            hp[i] = static_cast<float>(std::clamp(law::toDb(law::lr4HighpassMag(hz, split, v.sampleRate)), -42.0, 6.0));
        }
        hpT->set(hp, dbAxis.min, dbAxis.max);
        hpT->draw(canvas, graph, Look::ink, -1.0f, 0.55f);
        lpT->set(lp, dbAxis.min, dbAxis.max);
        lpT->draw(canvas, graph, Look::light, dbAxis.unit(-36.0f));
    };
    xoverG.watch = [&ctx] { return static_cast<float>(ctx.model.visuals().sampleRate) * 1.0e-4f; };
    auto hSplit = handleX(ctx.model, "Sub Split", ParamId::subSplit);
    hSplit.fixedY = dbAxis.unit(-6.0f);
    hSplit.xUnit = unitOn(freqAxis);
    hSplit.xValue = valueOn(freqAxis);
    xoverG.addHandle(std::move(hSplit));

    p.valueAt(ParamId::subLevel, "SUB LEVEL", 0, 0);
    p.valueAt(ParamId::subWarmth, "SUB WARMTH", 1, 0);
    p.valueAt(ParamId::subSplit, "SUB SPLIT", 0, 1);
    p.valueAt(ParamId::subPhase, "SUB PHASE", 1, 1);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 7. Space & Output: 6-stage allpass Dispersion phase response, 3-band Density, Width,
//    phase goniometer, stereo correlation, Output Gain & true-peak safety Limiter!

std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  \xc2\xb7  OUTPUT", [&ctx] {
        return ctx.model.format(ParamId::outputGain, ctx.model.get(ParamId::outputGain));
    });
    Page& p = *page;
    p.toggle(ParamId::limit, "True-peak limiter");

    const Axis freqAxis{kFreqMinHz, kFreqMaxHz, true};
    const Axis phNorm{0.0f, 1.0f};
    auto& g = p.display();
    g.setInsets(26.0f, 20.0f, 10.0f, 18.0f);
    auto dispL = std::make_shared<Trace>(), dispR = std::make_shared<Trace>();
    g.onPaint = [&ctx, freqAxis, phNorm, dispL, dispR](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, "6-STAGE ALLPASS DISPERSION  \xc2\xb7  L/R PHASE");
        hba::kit::drawGrid(canvas, graph, freqAxis, hba::kit::frequencyLines(kFreqMinHz, kFreqMaxHz), phNorm,
                           {{0.0f, "-12\xcf\x80"}, {0.5f, "-6\xcf\x80"}, {1.0f, "0\xc2\xb0", true}});
        const float f1 = playedOr(ctx, ParamId::filt1Hz, played);
        const float disp = playedOr(ctx, ParamId::disperse, played);
        const float w = playedOr(ctx, ParamId::width, played);
        const auto rC = dispersePhaseNormCurve(f1, disp, w, true, v.sampleRate);
        dispR->set(rC, 0.0f, 1.0f);
        dispR->draw(canvas, graph, Look::ink, -1.0f, 0.55f);
        const auto lC = dispersePhaseNormCurve(f1, disp, w, false, v.sampleRate);
        dispL->set(lC, 0.0f, 1.0f);
        dispL->draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::filt1Hz) * 0.01f + ctx.model.get(ParamId::width) * 7.0f +
               static_cast<float>(v.sampleRate) * 1.0e-4f;
    };
    auto hSpace = handle(ctx.model, "Disperse / Density", ParamId::disperse, ParamId::density);
    g.addHandle(std::move(hSpace));

    // Phase goniometer & correlation inside left column below Limit toggle
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto& t = ctx.theme;
        const auto& v = ctx.model.visuals();
        const float gx = p.px(kLeftX), gy = p.px(138.0f), size = p.px(116.0f);
        const float cx = gx + size * 0.5f, cy = gy + size * 0.5f;
        canvas.saveState();
        canvas.trimClampBounds(gx, gy, size, size);
        hline(canvas, gx, cy, size, 1.0f, t.inkA(0.08f));
        vline(canvas, cx, gy, size, 1.0f, t.inkA(0.12f));
        const float dot = p.px(2.0f);
        canvas.setColor(t.accentA(v.gate ? 0.65f : 0.22f));
        for (std::size_t i = 0; i < v.gonioLeft.size(); ++i) {
            const float l = v.gonioLeft[i], r = v.gonioRight[i];
            const float x = cx + (r - l) * 0.7071f * size * 0.35f;
            const float y = cy - (l + r) * 0.7071f * size * 0.35f;
            canvas.circle(x - dot * 0.5f, y - dot * 0.5f, dot);
        }
        canvas.restoreState();

        const float bx = gx + size + p.px(18.0f), bw = p.px(kLeftX + 284.0f) - bx, by = gy + p.px(32.0f);
        caps(canvas, ctx, "CORRELATION", bx, gy + p.px(4.0f), p.px(12.0f), 0.48f);
        hline(canvas, bx, by, bw, 1.0f, t.inkA(0.16f));
        vline(canvas, bx + bw * 0.5f, by - p.px(4.0f), p.px(8.0f), 1.0f, t.inkA(0.35f));
        const float c = std::clamp(v.correlation, -1.0f, 1.0f);
        canvas.setColor(c < 0.0f ? t.alert : t.accent);
        canvas.rectangle(bx + bw * (0.5f + 0.5f * c) - p.px(1.0f), by - p.px(6.0f), p.px(2.0f), p.px(12.0f));
        char buf[32];
        std::snprintf(buf, sizeof buf, "%+.2f", static_cast<double>(c));
        text(canvas, ctx, buf, bx, by + p.px(10.0f), bw, p.px(16.0f), 11.0f, 0.84f, Weight::medium,
             visage::Font::kCenter);

        const double gr = std::max(0.0, static_cast<double>(-v.gainReductionDb));
        std::snprintf(buf, sizeof buf, "GR %.1f dB", gr < 0.05 ? 0.0 : gr);
        text(canvas, ctx, buf, bx, gy + p.px(74.0f), bw, p.px(16.0f), 10.5f, 0.62f, Weight::regular,
             visage::Font::kCenter);
    };
    p.onTick = [&ctx, last = -1.0e30f]() mutable {
        const auto& v = ctx.model.visuals();
        const float key = (v.gate ? 1000.0f : 0.0f) + v.correlation * 13.0f + v.gainReductionDb * 7.0f +
                          v.peakDbLeft * 0.31f + v.peakDbRight * 0.47f;
        const bool dirty = v.gate || key != last;
        last = key;
        return dirty;
    };

    p.valueAt(ParamId::disperse, "DISPERSE", 0, 0);
    p.valueAt(ParamId::density, "DENSITY", 1, 0);
    p.valueAt(ParamId::width, "WIDTH", 0, 1);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 1);
    p.valueAt(ParamId::ceiling, "CEILING", 0, 2);
    p.valueAt(ParamId::postTone, "POST TONE", 1, 2);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Motion: 6 unified PR #135 modulators + 32-slot Matrix + Responses!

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
        pages_.push_back(playPage(ctx));
        pages_.push_back(corePage(ctx));
        pages_.push_back(filt1Page(ctx));
        pages_.push_back(drivePage(ctx));
        pages_.push_back(filt2Page(ctx));
        pages_.push_back(strataPage(ctx));
        pages_.push_back(subPage(ctx));
        pages_.push_back(spacePage(ctx));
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
    std::size_t current_ = 5;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace ln::ui
