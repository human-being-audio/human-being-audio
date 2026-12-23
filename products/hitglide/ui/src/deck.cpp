// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hitglide's deck: six station pages in the studio's three-column grammar (choices left, drawn control
// picture in the centre, compact tapes right), followed by Motion Mod 1..4, 32-slot Matrix (with via
// and Fusion source), Responses, and Library.
#include "panels.h"
#include "pictures.h"

#include <hba/core/note_name.h>
#include <hba/dsp/filter.h>
#include <hba/kit/deck.h>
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

namespace rc::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

// 1. Trajectory Page: Ballistic physics, start rate, span, cycle, trigger & boundary curve editor.
std::unique_ptr<Page> trajectoryPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "TRAJECTORY  \xc2\xb7  CLOSED-LOOP BVP", [&ctx] {
        return choiceText(ctx, ParamId::shape) + "  " + choiceText(ctx, ParamId::span);
    });
    Page& p = *page;
    p.setRole("Closed-loop phase integration across 30 Hz that lands sample-exact on Beat 1.");
    p.tokens(ParamId::shape, "SHAPE", 10.6f, 9.0f);
    p.tokens(ParamId::trigger, "TRIGGER", 10.4f, 8.0f);

    auto& spanCh = p.own<hba::kit::Chooser>(ctx, ParamId::span, "SPAN");
    auto& cycleCh = p.own<hba::kit::Chooser>(ctx, ParamId::cycle, "CYCLE");
    auto& startCh = p.own<hba::kit::Chooser>(ctx, ParamId::startRate, "START");
    auto& releaseCh = p.own<hba::kit::Chooser>(ctx, ParamId::releaseMode, "RELEASE");
    cycleCh.setRelevant([&ctx] { return choiceOf(ctx, ParamId::trigger) == static_cast<int>(TriggerMode::autoBar); });
    p.onLayout = [&p, &spanCh, &cycleCh, &startCh, &releaseCh] {
        const float half = (hba::kit::kLeftW - 10.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        spanCh.setBounds(p.px(kLeftX), y, p.px(half), p.px(20.0f));
        cycleCh.setBounds(p.px(kLeftX + half + 10.0f), y, p.px(half), p.px(20.0f));
        startCh.setBounds(p.px(kLeftX), y + p.px(22.0f), p.px(half), p.px(20.0f));
        releaseCh.setBounds(p.px(kLeftX + half + 10.0f), y + p.px(22.0f), p.px(half), p.px(20.0f));
    };

    auto& g = p.display();
    g.setInsets(40.0f, 24.0f, 14.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Apex & Curve", ParamId::apex, ParamId::curve);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{std::clamp(static_cast<float>(now.apex), 0.15f, 0.85f),
                                 std::clamp(0.5f + 0.42f * static_cast<float>(now.curve), 0.06f, 0.94f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double ap = std::clamp(static_cast<double>(u.x), 0.15, 0.85);
            const double cv = std::clamp((static_cast<double>(u.y) - 0.5) / 0.42, -1.0, 1.0);
            ctx.model.set(ParamId::apex, ctx.model.throughRoutes(ParamId::apex, ap));
            ctx.model.set(ParamId::curve, ctx.model.throughRoutes(ParamId::curve, cv));
        };
        g.addHandle(std::move(h));
    }
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [pictured](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const Axis timeAx{0.0f, 1.0f};
        const std::vector<hba::kit::GridLine> xLines{
            {0.0f, "0", false}, {0.25f, "25%", false}, {0.5f, "50%", false}, {0.75f, "75%", false}, {1.0f, "B1", true}};
        hba::kit::drawGrid(canvas, graph, timeAx, xLines, kTrajAxis, trajHzLines());
        hba::kit::drawCaption(canvas, graph, "RATE TRAJECTORY  \xc2\xb7  30 Hz FUSION HORIZON");

        const float y30 = graph.toY(kTrajAxis.unit(30.0f));
        hline(canvas, graph.toX(0.0f), y30, graph.toX(1.0f) - graph.toX(0.0f), 1.4f,
              hba::ui::colour::withAlpha(fusionColour(), 0.55f));

        for (int i = 1; i < hba::dsp::BallisticPreview::kPoints; ++i) {
            const float u0 = static_cast<float>(i - 1) / static_cast<float>(hba::dsp::BallisticPreview::kPoints - 1);
            const float u1 = static_cast<float>(i) / static_cast<float>(hba::dsp::BallisticPreview::kPoints - 1);
            const float y0 = graph.toY(
                kTrajAxis.unit(std::clamp(now.traj.hz[static_cast<std::size_t>(i - 1)], kTrajLowHz, kTrajHighHz)));
            const float y1 = graph.toY(
                kTrajAxis.unit(std::clamp(now.traj.hz[static_cast<std::size_t>(i)], kTrajLowHz, kTrajHighHz)));
            canvas.setColor(crimsonColour());
            canvas.segment(graph.toX(u0), y0, graph.toX(u1), y1, std::max(1.5f, graph.px(2.0f)), true);
        }
    };
    g.describe = [](visage::Point u) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "Apex %d%%  \xc2\xb7  Curve %+d%%", static_cast<int>(std::lround(u.x * 100.0f)),
                      static_cast<int>(std::lround(((u.y - 0.5f) / 0.42f) * 100.0f)));
        return std::string(buf);
    };

    p.valueAt(ParamId::curve, "CURVE", 0, 0);
    p.valueAt(ParamId::apex, "APEX", 1, 0);
    p.valueAt(ParamId::dynamics, "DYNAMICS", 0, 1);
    p.valueAt(ParamId::targetNote, "PITCH", 1, 1);
    p.valueAt(ParamId::startHz, "START HZ", 0, 2);
    p.valueAt(ParamId::audioThresh, "THRESH", 1, 2);
    p.valueAt(ParamId::internalBpm, "INT BPM", 0, 3);
    return page;
}

// 2. Capture Page: Rolling stereo transient capture, dropped Sample, band-selective detector, Reverse & PSOLA window.
std::unique_ptr<Page> capturePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "CAPTURE  \xc2\xb7  PSOLA TRANSIENT", [&ctx] {
        const auto src = static_cast<SourceMode>(choiceOf(ctx, ParamId::source));
        if (src == SourceMode::sample && ctx.model.hasUserSample()) {
            const std::string n = ctx.model.userSampleName();
            return "Sample  " + (n.empty() ? std::string("Loaded") : n);
        }
        return choiceText(ctx, ParamId::source) + "  " + choiceText(ctx, ParamId::kitHit);
    });
    Page& p = *page;
    p.setRole("Rolling live capture, dropped audio samples, band detector, and PSOLA window.");
    p.tokens(ParamId::source, "SOURCE", 10.6f, 8.0f);
    p.tokens(ParamId::kitHit, "INTERNAL KIT", 10.0f, 7.0f);
    p.toggle(ParamId::freeze, "Freeze captured transient");
    p.toggle(ParamId::reverse, "Reverse grain playback");

    auto& bandCh = p.own<hba::kit::Chooser>(ctx, ParamId::captureBand, "BAND");
    auto& loadBtn = p.own<hba::kit::TextButton>(ctx, "Load Sample", [&ctx] { ctx.model.browseUserSample(); }, 10.0f);
    auto& pinBtn = p.own<hba::kit::TextButton>(ctx, "Pin Live", [&ctx] { ctx.model.pinLiveCapture(); }, 10.0f);
    auto& clearBtn = p.own<hba::kit::TextButton>(ctx, "Clear", [&ctx] { ctx.model.clearUserSample(); }, 10.0f);
    loadBtn.setJustification(visage::Font::kLeft);
    pinBtn.setJustification(visage::Font::kLeft);
    clearBtn.setJustification(visage::Font::kLeft);
    p.onLayout = [&p, &bandCh, &loadBtn, &pinBtn, &clearBtn] {
        const float rx = p.px(hba::kit::kRightX);
        bandCh.setBounds(rx, p.px(196.0f), p.px(148.0f), p.px(20.0f));
        const float by = p.px(228.0f);
        loadBtn.setBounds(rx, by, p.px(92.0f), p.px(20.0f));
        pinBtn.setBounds(rx + p.px(106.0f), by, p.px(64.0f), p.px(20.0f));
        clearBtn.setBounds(rx + p.px(184.0f), by, p.px(52.0f), p.px(20.0f));
    };

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Offset & Window", ParamId::captureStart, ParamId::grainWidth);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{std::clamp(kHitAxis.unit(static_cast<float>(now.captureStartMs)), 0.0f, 1.0f),
                                 std::clamp((static_cast<float>(now.grainWidth) - 0.50f) / 2.0f, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double ms = std::clamp(static_cast<double>(kHitAxis.value(u.x)), 0.0, kMaxHitOffsetMs);
            ctx.model.set(ParamId::captureStart, ctx.model.throughRoutes(ParamId::captureStart, ms));
            ctx.model.set(ParamId::grainWidth, ctx.model.throughRoutes(ParamId::grainWidth, 0.50 + u.y * 2.0));
        };
        g.addHandle(std::move(h));
    }
    g.watch = [&ctx, pictured] {
        const auto& e = ctx.model.visuals().engine;
        return ctx.model.wiredKey() + pictured->key() + (e.capturedLive ? 19.0f : 0.0f) + e.hitWave[0] * 7.0f +
               e.detectorEnvDb * 0.25f + static_cast<float>(e.activeSourceKind * 13);
    };
    g.onPaint = [&ctx, pictured](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const auto& e = ctx.model.visuals().engine;
        const std::vector<hba::kit::GridLine> xLines{{0.0f, "0 ms", false},
                                                     {65.0f, "65", false},
                                                     {130.0f, "130", false},
                                                     {195.0f, "195", false},
                                                     {260.0f, "260 ms", false}};
        const Axis ampAx{-1.0f, 1.0f};
        const std::vector<hba::kit::GridLine> yLines{{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "+1", false}};
        hba::kit::drawGrid(canvas, graph, kHitAxis, xLines, ampAx, yLines);
        const bool isLive = (e.activeSourceKind == 1 && e.capturedLive);
        const bool isSample = (e.activeSourceKind == 2 && ctx.model.hasUserSample());
        hba::kit::drawCaption(
            canvas, graph,
            isLive ? "LIVE CAPTURED HIT  \xc2\xb7  PSOLA WINDOW"
                   : (isSample ? "DROPPED SAMPLE  \xc2\xb7  PSOLA WINDOW" : "STUDIO KIT HIT  \xc2\xb7  PSOLA WINDOW"));

        const float x0 = graph.toX(0.0f);
        const float x1 = graph.toX(1.0f);
        const float midY = graph.toY(0.5f);
        const float halfH = std::abs(graph.toY(1.0f) - midY);
        const float bw = (x1 - x0) / static_cast<float>(TelemetrySnapshot::kWaveBins);

        const unsigned waveCol = isLive ? fusionColour() : (isSample ? crimsonColour() : apexColour());
        for (int b = 0; b < TelemetrySnapshot::kWaveBins; ++b) {
            const float a = std::clamp(e.hitWave[static_cast<std::size_t>(b)], 0.0f, 1.0f);
            const float bh = std::max(1.0f, a * halfH * 0.90f);
            canvas.setColor(hba::ui::colour::withAlpha(waveCol, 0.35f + 0.55f * a));
            canvas.rectangle(x0 + static_cast<float>(b) * bw + 0.5f, midY - bh, std::max(1.0f, bw - 1.0f), bh * 2.0f);
        }

        // Draw PSOLA Tukey-Hann window overlay starting at captureStartMs
        const GrainSpan grain = grainSpan(now.captureStartMs, now.grainWidth);
        const float sx = graph.toX(grain.start);
        const float ex = graph.toX(grain.start + grain.length);
        canvas.setColor(hba::ui::colour::withAlpha(crimsonColour(), 0.15f));
        canvas.rectangle(sx, graph.toY(1.0f), ex - sx, halfH * 2.0f);
        vline(canvas, sx, graph.toY(1.0f), halfH * 2.0f, 1.8f, crimsonColour());
        vline(canvas, ex, graph.toY(1.0f), halfH * 2.0f, 1.2f, t.inkA(0.45f));

        // Live band-filtered onset detector peak meter + Audio Threshold marker along right edge
        const float meterW = graph.px(7.0f);
        const float meterX = x1 - meterW - graph.px(3.0f);
        const float topY = graph.toY(1.0f);
        const float botY = graph.toY(0.0f);
        const float meterH = std::max(10.0f, botY - topY);
        const float envU = std::clamp((e.detectorEnvDb + 48.0f) / 48.0f, 0.0f, 1.0f);
        const float thrU = std::clamp((static_cast<float>(now.audioThreshDb) + 48.0f) / 48.0f, 0.0f, 1.0f);
        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangle(meterX, topY, meterW, meterH, graph.px(2.0f));
        const float fillH = envU * meterH;
        canvas.setColor(hba::ui::colour::withAlpha(envU >= thrU ? crimsonColour() : fusionColour(), 0.78f));
        canvas.roundedRectangle(meterX, botY - fillH, meterW, fillH, graph.px(2.0f));
        const float thrY = botY - thrU * meterH;
        hline(canvas, meterX - graph.px(4.0f), thrY, meterW + graph.px(6.0f), 1.5f, apexColour());
    };
    g.describe = [](visage::Point u) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "Offset %.0f ms  \xc2\xb7  Window %d%%",
                      std::min(static_cast<double>(kHitAxis.value(u.x)), kMaxHitOffsetMs),
                      static_cast<int>(std::lround((0.50f + u.y * 2.0f) * 100.0f)));
        return std::string(buf);
    };

    p.valueAt(ParamId::captureStart, "OFFSET", 0, 0);
    p.valueAt(ParamId::grainWidth, "WINDOW", 1, 0);
    p.valueAt(ParamId::grainPitch, "PITCH", 0, 1);
    p.valueAt(ParamId::pitchTrack, "CLIMB", 1, 1);
    p.valueAt(ParamId::glideMs, "GLIDE", 0, 2);
    p.valueAt(ParamId::audioThresh, "THRESH", 1, 2);
    return page;
}

// 3. Fusion Page: Single-clock harmonic carrier morph & LR4 Mono Sub Anchor split.
std::unique_ptr<Page> fusionPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "FUSION  \xc2\xb7  CARRIER & SUB ANCHOR", [&ctx] {
        const int midi = static_cast<int>(std::lround(ctx.model.get(ParamId::targetNote)));
        return hba::core::midiNoteName(midi) + "  " + choiceText(ctx, ParamId::carrierTone);
    });
    Page& p = *page;
    p.setRole("Single-clock harmonic & chord carrier with Matched spectral imprint and LR4 mono sub anchor.");
    p.tokens(ParamId::carrierTone, "CARRIER TONE", 10.2f, 8.0f);
    p.tokens(ParamId::subOctave, "SUB OCTAVE", 10.4f, 8.0f);
    p.toggle(ParamId::subLock, "Mono Sub Anchor (< split)");
    auto& chordCh = p.own<hba::kit::Chooser>(ctx, ParamId::chordMode, "CHORD");
    p.onLayout = [&p, &chordCh] {
        chordCh.setBounds(p.px(kLeftX), p.leftBottom() + p.px(2.0f), p.px(hba::kit::kLeftW * 0.65f), p.px(20.0f));
    };

    auto& g = p.display();
    g.setInsets(38.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Sub Split & Level", ParamId::subSplitHz, ParamId::subLevel);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.subSplitHz)),
                                 std::clamp(static_cast<float>(now.subLevel), 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 50.0, 220.0);
            ctx.model.set(ParamId::subSplitHz, ctx.model.throughRoutes(ParamId::subSplitHz, hz));
            ctx.model.set(ParamId::subLevel, ctx.model.throughRoutes(ParamId::subLevel, u.y));
        };
        g.addHandle(std::move(h));
    }

    const auto lowTrace = std::make_shared<Trace>();
    const auto hiTrace = std::make_shared<Trace>();
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [pictured, lowTrace, hiTrace](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), Axis{-30.0f, 6.0f},
                           {{-24.0f, "-24", false}, {-12.0f, "-12", false}, {0.0f, "0 dB", true}});
        hba::kit::drawCaption(canvas, graph, "LR4 MONO SUB SPLIT  \xc2\xb7  PHASE-LOCKED HARMONICS");

        // Harmonic bars at k * targetHz (plus stereo chord bloom voices when Chord != Mono)
        const float floorY = graph.toY(0.0f);
        const float ceilY = graph.toY(1.0f);
        for (int k = 0; k < 8; ++k) {
            const float fHz = static_cast<float>(now.targetHz * static_cast<double>(k + 1));
            if (fHz > kHighHz)
                break;
            const float hx = graph.toX(kFreqAxis.unit(fHz));
            const float amp =
                now.carrierHarmonics[static_cast<std::size_t>(k)] * static_cast<float>(0.25 + 0.75 * now.fusionDrive);
            const float topY = lerp(floorY, ceilY, amp * 0.85f);
            canvas.setColor(hba::ui::colour::withAlpha(crimsonColour(), 0.35f + 0.45f * amp));
            canvas.segment(hx, floorY, hx, topY, std::max(2.0f, graph.px(3.0f)), true);
        }
        if (now.chord != ChordMode::mono) {
            std::array<double, 3> semis{};
            int count = 0;
            switch (now.chord) {
            case ChordMode::octave:
                semis = {12.0, 0.0, 0.0};
                count = 1;
                break;
            case ChordMode::fifth:
                semis = {7.0, 12.0, 0.0};
                count = 2;
                break;
            case ChordMode::minor:
                semis = {3.0, 7.0, 0.0};
                count = 2;
                break;
            case ChordMode::major:
                semis = {4.0, 7.0, 0.0};
                count = 2;
                break;
            case ChordMode::min7:
                semis = {3.0, 7.0, 10.0};
                count = 3;
                break;
            case ChordMode::sus2:
                semis = {2.0, 7.0, 12.0};
                count = 3;
                break;
            case ChordMode::mono:
                break;
            }
            for (int c = 0; c < count; ++c) {
                const float fHz =
                    static_cast<float>(now.targetHz * std::exp2(semis[static_cast<std::size_t>(c)] / 12.0));
                if (fHz > kHighHz)
                    continue;
                const float hx = graph.toX(kFreqAxis.unit(fHz));
                const float topY = lerp(floorY, ceilY, static_cast<float>(0.30 + 0.52 * now.fusionDrive));
                canvas.setColor(hba::ui::colour::withAlpha(apexColour(), 0.55f));
                canvas.segment(hx, floorY, hx, topY, std::max(1.5f, graph.px(2.2f)), true);
            }
        }

        // Exact LR4 low (mono sub) & high curves
        lowTrace->setTint(fusionColour());
        lowTrace->set(now.subLowDb, -30.0f, 6.0f);
        lowTrace->draw(canvas, graph, Look::light, 0.0f, 0.90f);

        hiTrace->setTint(apexColour());
        hiTrace->set(now.subHighDb, -30.0f, 6.0f);
        hiTrace->draw(canvas, graph, Look::ghost, 0.0f, 0.70f);
    };
    g.describe = [](visage::Point u) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "Split %s  \xc2\xb7  Sub %d%%",
                      hzText(std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 50.0, 220.0)).c_str(),
                      static_cast<int>(std::lround(u.y * 100.0f)));
        return std::string(buf);
    };

    p.valueAt(ParamId::targetNote, "PITCH", 0, 0);
    p.valueAt(ParamId::fineTune, "FINE", 1, 0);
    p.valueAt(ParamId::fusionDrive, "CARRIER", 0, 1);
    p.valueAt(ParamId::subLevel, "SUB", 1, 1);
    p.valueAt(ParamId::subSplitHz, "SPLIT", 0, 2);
    p.valueAt(ParamId::glideMs, "GLIDE", 1, 2);
    return page;
}

// 4. Filter Page: 23-Model studio FilterResponse over live spectrum + ADAA2 Drive & Character.
std::unique_ptr<Page> filterPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "FILTER  \xc2\xb7  23 STUDIO MODELS", [&ctx] {
        return choiceText(ctx, ParamId::filterModel) + "  " + hzText(ctx.model.get(ParamId::filterCutoff));
    });
    Page& p = *page;
    p.setRole("23-model studio filter with fusion-coupled cutoff sweep, ADAA2 drive, and dispersion.");

    auto& modelChooser = p.own<hba::kit::Chooser>(ctx, ParamId::filterModel, "MODEL");
    p.onLayout = [&p, &modelChooser] {
        modelChooser.setBounds(p.px(kLeftX), p.px(118.0f), p.px(hba::kit::kLeftW), p.px(24.0f));
    };

    auto& g = p.display();
    g.setInsets(38.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Cutoff & Resonance", ParamId::filterCutoff, ParamId::filterRes);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.filterCutoffHz)),
                                 std::clamp(static_cast<float>(now.filterRes) / 0.95f, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 20.0, 20000.0);
            const double res = std::clamp(static_cast<double>(u.y) * 0.95, 0.0, 0.95);
            ctx.model.set(ParamId::filterCutoff, ctx.model.throughRoutes(ParamId::filterCutoff, hz));
            ctx.model.set(ParamId::filterRes, ctx.model.throughRoutes(ParamId::filterRes, res));
        };
        g.addHandle(std::move(h));
    }

    const auto restTrace = std::make_shared<Trace>();
    const auto fusedTrace = std::make_shared<Trace>();
    g.watch = [&ctx, pictured] {
        const auto& v = ctx.model.visuals();
        return ctx.model.wiredKey() + pictured->key() + (v.engine.active ? v.spectrumDb[40] * 0.5f : 0.0f);
    };
    g.onPaint = [&ctx, pictured, restTrace, fusedTrace](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const auto& v = ctx.model.visuals();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, filterDbLines());
        hba::kit::drawCaption(canvas, graph, "FILTER RESPONSE  \xc2\xb7  SOLID REST  \xc2\xb7  GHOST FUSED");

        // Live post-filter spectrum silhouette when audio is active
        if (v.engine.active) {
            const float floorY = graph.toY(0.0f);
            for (int i = 1; i < Visuals::kSpectrumBands; ++i) {
                const float u0 = static_cast<float>(i - 1) / static_cast<float>(Visuals::kSpectrumBands - 1);
                const float u1 = static_cast<float>(i) / static_cast<float>(Visuals::kSpectrumBands - 1);
                const float a0 =
                    std::clamp((v.spectrumDb[static_cast<std::size_t>(i - 1)] + 72.0f) / 72.0f, 0.0f, 1.0f);
                const float a1 = std::clamp((v.spectrumDb[static_cast<std::size_t>(i)] + 72.0f) / 72.0f, 0.0f, 1.0f);
                canvas.setColor(ctx.theme.inkA(0.14f));
                canvas.segment(graph.toX(u0), lerp(floorY, graph.toY(1.0f), a0), graph.toX(u1),
                               lerp(floorY, graph.toY(1.0f), a1), 1.2f, true);
            }
        }

        if (std::abs(now.filterFusion) > 0.02) {
            fusedTrace->setTint(fusionColour());
            fusedTrace->set(now.filterFusedDb, kFloorDb, kCeilingDb);
            fusedTrace->draw(canvas, graph, Look::ghost, dbUnit(0.0f), 0.72f);
        }

        restTrace->setTint(crimsonColour());
        restTrace->set(now.filterRestDb, kFloorDb, kCeilingDb);
        restTrace->draw(canvas, graph, Look::light, dbUnit(0.0f), 0.96f);
    };
    g.describe = [](visage::Point u) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  Res %d%%", hzText(kFreqAxis.value(u.x)).c_str(),
                      static_cast<int>(std::lround(u.y * 95.0f)));
        return std::string(buf);
    };

    p.valueAt(ParamId::filterCutoff, "CUTOFF", 0, 0);
    p.valueAt(ParamId::filterRes, "RES", 1, 0);
    p.valueAt(ParamId::filterShape, "SHAPE", 0, 1);
    p.valueAt(ParamId::filterFusion, "FUS SWP", 1, 1);
    p.valueAt(ParamId::satDrive, "DRIVE", 0, 2);
    p.valueAt(ParamId::character, "DISP", 1, 2);
    return page;
}

// 5. Space Page: Stereo diffusion tail and grain width.
std::unique_ptr<Page> spacePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "SPACE  \xc2\xb7  STEREO DIFFUSION", [&ctx] {
        return std::to_string(static_cast<int>(std::lround(ctx.model.get(ParamId::spaceMix) * 100.0f))) + "%  " +
               ctx.model.format(ParamId::spaceDecay, ctx.model.get(ParamId::spaceDecay));
    });
    Page& p = *page;
    p.setRole("A stereo bloom above Sub Split that rings on past Beat 1 while the sub stays dry and centred.");

    auto& g = p.display();
    g.setInsets(38.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Decay & Space Mix", ParamId::spaceDecay, ParamId::spaceMix);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const float uX = std::clamp(static_cast<float>(now.spaceDecayMs) / 3600.0f, 0.017f, 1.0f);
            return visage::Point{uX, std::clamp(static_cast<float>(now.spaceMix), 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double ms = std::clamp(static_cast<double>(u.x) * 3600.0, 60.0, 3600.0);
            ctx.model.set(ParamId::spaceDecay, ctx.model.throughRoutes(ParamId::spaceDecay, ms));
            ctx.model.set(ParamId::spaceMix, ctx.model.throughRoutes(ParamId::spaceMix, u.y));
        };
        g.addHandle(std::move(h));
    }
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [pictured](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const Axis timeAx{0.0f, 3.6f};
        const std::vector<hba::kit::GridLine> xLines{{0.0f, "0 s", false},
                                                     {0.9f, "0.9", false},
                                                     {1.8f, "1.8", false},
                                                     {2.7f, "2.7", false},
                                                     {3.6f, "3.6 s", false}};
        const Axis mixAx{0.0f, 1.0f};
        const std::vector<hba::kit::GridLine> yLines{{0.0f, "0%", false}, {0.5f, "50%", false}, {1.0f, "100%", true}};
        hba::kit::drawGrid(canvas, graph, timeAx, xLines, mixAx, yLines);
        hba::kit::drawCaption(canvas, graph, "HADAMARD DIFFUSION TAIL (> SUB SPLIT)  \xc2\xb7  0 SMPL LATENCY");

        // Draw Hadamard diffusion density pillars + smooth exponential RT60 decay envelope on exact 0..3.6 s axis.
        const float rt60 = std::clamp(static_cast<float>(now.spaceDecayMs) * 0.001f, 0.06f, 3.6f);
        const float mixLvl = std::clamp(static_cast<float>(now.spaceMix), 0.0f, 1.0f);
        const float rtU = std::clamp(rt60 / 3.6f, 0.017f, 1.0f);
        const float x0 = graph.toX(0.0f);
        const float yBot = graph.toY(0.0f);

        // Soft vertical tap shimmer under exponential decay
        constexpr int kTaps = 48;
        for (int k = 0; k < kTaps; ++k) {
            const float u = (static_cast<float>(k) + 0.5f) / static_cast<float>(kTaps);
            const float tSec = u * 3.6f;
            const float env = mixLvl * std::exp(-3.45f * tSec / std::max(rt60, 0.06f));
            if (env < 0.004f)
                continue;
            const float tx = graph.toX(u);
            const float ty = graph.toY(env);
            canvas.setColor(hba::ui::colour::withAlpha(fusionColour(), 0.22f + 0.28f * env));
            canvas.segment(tx, yBot, tx, ty, std::max(1.2f, graph.px(1.6f)), true);
        }

        // Continuous smooth RT60 contour
        constexpr int kSegs = 64;
        for (int k = 1; k <= kSegs; ++k) {
            const float uA = static_cast<float>(k - 1) / static_cast<float>(kSegs);
            const float uB = static_cast<float>(k) / static_cast<float>(kSegs);
            const float yA = graph.toY(mixLvl * std::exp(-3.45f * (uA * 3.6f) / std::max(rt60, 0.06f)));
            const float yB = graph.toY(mixLvl * std::exp(-3.45f * (uB * 3.6f) / std::max(rt60, 0.06f)));
            canvas.setColor(fusionColour());
            canvas.segment(graph.toX(uA), yA, graph.toX(uB), yB, std::max(1.6f, graph.px(2.1f)), true);
        }

        // RT60 marker vertical stem to handle
        vline(canvas, graph.toX(rtU), graph.toY(mixLvl), yBot - graph.toY(mixLvl), 1.0f,
              hba::ui::colour::withAlpha(crimsonColour(), 0.42f));
        hline(canvas, x0, graph.toY(mixLvl), graph.toX(rtU) - x0, 1.0f,
              hba::ui::colour::withAlpha(crimsonColour(), 0.28f));
    };
    g.describe = [](visage::Point u) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "Decay %s  \xc2\xb7  Space %d%%",
                      msText(std::clamp(static_cast<double>(u.x) * 3600.0, 60.0, 3600.0)).c_str(),
                      static_cast<int>(std::lround(u.y * 100.0f)));
        return std::string(buf);
    };

    p.valueAt(ParamId::spaceMix, "SPACE", 0, 0);
    p.valueAt(ParamId::spaceDecay, "DECAY", 1, 0);
    p.valueAt(ParamId::spaceDamp, "DAMP", 0, 1);
    p.valueAt(ParamId::stereoWidth, "WIDTH", 1, 1);
    return page;
}

// The output's sample peaks against the ceiling, with the follower and what the ceiling takes off below them.
class LevelPicture final : public visage::Frame, public hba::kit::Live {
  public:
    explicit LevelPicture(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~LevelPicture() override { std::erase(ctx_.live, static_cast<hba::kit::Live*>(this)); }
    void tick() override {
        if (!isDrawing())
            return;
        const auto& v = ctx_.model.visuals();
        Key k;
        k(v.peakDbLeft)(v.peakDbRight)(v.gainReductionDb)(v.engine.envLevel)(
            ctx_.model.played(static_cast<int>(ParamId::ceiling)))(ctx_.model.get(ParamId::limit));
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            redraw();
        }
    }
    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const float lo = -60.0f, hi = 6.0f;
        const float x0 = ctx_.px(44.0f), x1 = width() - ctx_.px(10.0f);
        const auto xAt = [&](float db) { return x0 + (x1 - x0) * (std::clamp(db, lo, hi) - lo) / (hi - lo); };
        caps(canvas, ctx_, "OUTPUT  \xc2\xb7  SAMPLE PEAK, DBFS", 0.0f, ctx_.px(4.0f), ctx_.px(12.0f), 0.5f, 8.5f);
        for (float db : {-60.0f, -48.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f}) {
            vline(canvas, xAt(db), ctx_.px(24.0f), ctx_.px(68.0f), 1.0f, t.inkA(db == 0.0f ? 0.2f : 0.06f));
            char buf[8];
            std::snprintf(buf, sizeof buf, "%.0f", static_cast<double>(db));
            text(canvas, ctx_, buf, xAt(db) - ctx_.px(16.0f), ctx_.px(94.0f), ctx_.px(32.0f), ctx_.px(12.0f), 8.5f,
                 0.4f, Weight::regular, visage::Font::kCenter);
        }
        const bool limiting = ctx_.model.get(ParamId::limit) >= 0.5f;
        const float ceiling = ctx_.model.played(static_cast<int>(ParamId::ceiling));
        if (limiting) {
            vline(canvas, xAt(ceiling), ctx_.px(24.0f), ctx_.px(68.0f), std::max(1.0f, ctx_.px(1.2f)), t.accentA(0.6f));
            caps(canvas, ctx_, "CEILING", xAt(ceiling) - ctx_.px(60.0f), ctx_.px(112.0f), ctx_.px(10.0f), 0.55f, 8.0f,
                 visage::Font::kRight, ctx_.px(60.0f));
        }
        const auto bar = [&](const char* label, float y, float h, float x, unsigned colour) {
            caps(canvas, ctx_, label, 0.0f, ctx_.px(y + 0.5f * h - 5.0f), ctx_.px(10.0f), 0.5f, 8.0f);
            canvas.setColor(t.inkA(0.06f));
            canvas.rectangle(x0, ctx_.px(y), x1 - x0, ctx_.px(h));
            canvas.setColor(colour);
            canvas.rectangle(x0, ctx_.px(y), x - x0, ctx_.px(h));
        };
        const auto level = [&](float db) { return db >= 0.0f ? t.alert : t.accentA(0.9f); };
        bar("OUT L", 36.0f, 12.0f, xAt(v.peakDbLeft), level(v.peakDbLeft));
        bar("OUT R", 62.0f, 12.0f, xAt(v.peakDbRight), level(v.peakDbRight));

        const float env = std::clamp(v.engine.envLevel, 0.0f, 1.0f);
        const float gr = std::clamp(v.gainReductionDb, 0.0f, 24.0f);
        bar("ENV", 142.0f, 8.0f, x0 + (x1 - x0) * env, fusionColour());
        bar("GR", 164.0f, 8.0f, x0 + (x1 - x0) * gr / 24.0f, t.inkA(0.75f));
        char buf[96];
        std::snprintf(buf, sizeof buf, "ENV %.0f%%   \xc2\xb7   GAIN REDUCTION %.1f DB",
                      static_cast<double>(env) * 100.0, static_cast<double>(gr));
        caps(canvas, ctx_, buf, 0.0f, ctx_.px(196.0f), ctx_.px(12.0f), 0.55f, 8.5f);
        caps(canvas, ctx_, limiting ? "CEILING LIMIT ON: SOFT CLIP AT THE CEILING, NO DELAY" : "CEILING LIMIT OFF",
             0.0f, ctx_.px(216.0f), ctx_.px(12.0f), 0.4f, 8.5f);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
};

// 6. Output Page: Mix and trims, dry ducking, the Env follower, the ceiling & voicing.
std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT  \xc2\xb7  DUCKING", [&ctx] {
        return ctx.model.format(ParamId::mix, ctx.model.get(ParamId::mix)) + "  " +
               ctx.model.format(ParamId::outputGain, ctx.model.get(ParamId::outputGain));
    });
    Page& p = *page;
    p.setRole("Wet/dry mix, dry ducking under a phrase, the Env follower, and a ceiling that adds no delay.");
    p.tokens(ParamId::envSource, "FOLLOWER LISTENS TO", 10.8f, 10.0f);
    p.toggle(ParamId::mixLock, "Lock Mix (Send mode)");
    p.toggle(ParamId::limit, "Ceiling Limit");
    hba::kit::voicingColumn(p, voicing());
    auto& levels = p.own<LevelPicture>(ctx);
    p.place(levels, kCentreX, 12.0f, kCentreW, 256.0f);
    p.valueAt(ParamId::mix, "MIX", 0, 0);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::dryDuck, "DUCK", 0, 1);
    p.valueAt(ParamId::envSens, "SENS", 1, 1);
    p.valueAt(ParamId::envAttack, "ATTACK", 0, 2);
    p.valueAt(ParamId::envRelease, "RELEASE", 1, 2);
    p.valueAt(ParamId::inputGain, "INPUT", 0, 3);
    p.valueAt(ParamId::ceiling, "CEILING", 1, 3);
    return page;
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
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

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        auto pictured = std::make_shared<Pictured>(ctx);
        addPage(trajectoryPage(ctx, pictured));
        addPage(capturePage(ctx, pictured));
        addPage(fusionPage(ctx, pictured));
        addPage(filterPage(ctx, pictured));
        addPage(spacePage(ctx, pictured));
        addPage(outputPage(ctx));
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

} // namespace rc::ui
