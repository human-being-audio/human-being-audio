// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBAG96's Deck: 5 tactile station pages (Terrain, Grain, Filter, Envelopes & Voicing, Halo & Output),
// followed by the 4 Motion curve modulators, 32-slot Matrix, Route Responses, and Preset Library.
#include "panels.h"

#include "ts/halo_law.h"

#include <hba/dsp/extrema_ola.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/picture_grid.h>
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

namespace ts::ui {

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
// 1. TERRAIN PAGE (Source, Map Mode, Orbit path, sample overview & spatial controls)
// ============================================================================
std::unique_ptr<Page> terrainPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TERRAIN", [&ctx] { return ctx.model.activeTerrain().name; });
    Page& p = *page;
    p.setRole("Choose a soundscape or dropped audio file, map projection, and geometric orbit.");
    p.chooser(ParamId::source, "SOURCE");
    p.tokens(ParamId::mapMode, "MAP", 11.5f, 12.0f);
    p.chooser(ParamId::orbitShape, "ORBIT");
    p.toggle(ParamId::orbitSync, "Sync Orbit to Tempo");
    p.toggle(ParamId::freeze, "Freeze Active Cell");

    auto& g = p.display();
    g.setInsets(14.0f, 22.0f, 14.0f, 44.0f);
    Graph::Handle orbHandle;
    orbHandle.x = static_cast<int>(ParamId::cursorX);
    orbHandle.y = static_cast<int>(ParamId::orbitDepth);
    orbHandle.place = [&ctx](bool played) {
        const float cx =
            played ? ctx.model.played(static_cast<int>(ParamId::cursorX)) : ctx.model.restParams()[ParamId::cursorX];
        const float dep = played ? ctx.model.played(static_cast<int>(ParamId::orbitDepth))
                                 : ctx.model.restParams()[ParamId::orbitDepth];
        return visage::Point{std::clamp(cx, 0.0f, 1.0f), std::clamp(dep, 0.0f, 1.0f)};
    };
    orbHandle.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::cursorX, ctx.model.throughRoutes(ParamId::cursorX, std::clamp(u.x, 0.01f, 0.99f)));
        ctx.model.set(ParamId::orbitDepth, ctx.model.throughRoutes(ParamId::orbitDepth, std::clamp(u.y, 0.0f, 1.0f)));
    };
    g.addHandle(std::move(orbHandle));
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(static_cast<float>(ctx.model.terrainGeneration() % 999983u));
        k.add(ctx.model.get(ParamId::orbitShape));
        k.add(ctx.model.get(ParamId::orbitDepth));
        k.add(ctx.model.get(ParamId::cursorX));
        k.add(ctx.model.get(ParamId::cursorY));
        k.add(ctx.model.get(ParamId::radius));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& terrain = ctx.model.activeTerrain();
        const auto& snap = ctx.model.visuals();
        hba::kit::drawCaption(canvas, graph,
                              "ORBIT PATH  ·  " + upper(choiceText(ctx, ParamId::orbitShape)) + "  ·  DRAG X / DEPTH");

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midX = px0 + pw * 0.5f;
        const float midY = py0 + ph * 0.5f;

        // Subtle circular radar guides.
        const float ringR = std::min(pw, ph) * 0.42f;
        canvas.setColor(t.inkA(0.08f));
        canvas.ring(midX - ringR, midY - ringR, 2.0f * ringR, graph.px(1.0f));
        canvas.ring(midX - ringR * 0.5f, midY - ringR * 0.5f, ringR, graph.px(1.0f));
        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.06f));
        vline(canvas, midX, py0, ph, graph.px(1.0f), t.inkA(0.06f));

        // Parametric Orbit shape preview.
        const auto shape = static_cast<OrbitShape>(choiceOf(ctx, ParamId::orbitShape));
        const double depth =
            std::max(0.08, static_cast<double>(ctx.model.played(static_cast<int>(ParamId::orbitDepth))));
        constexpr int kSteps = 80;
        float prevX = 0.0f, prevY = 0.0f;
        canvas.setColor(t.accent);
        for (int i = 0; i <= kSteps; ++i) {
            const double phs = static_cast<double>(i) / static_cast<double>(kSteps);
            const auto pt = evaluateOrbit(shape, phs, depth);
            const float x = midX + static_cast<float>(pt.dx / 0.34) * ringR;
            const float y = midY - static_cast<float>(pt.dy / 0.34) * ringR;
            if (i > 0)
                canvas.segment(prevX, prevY, x, y, graph.px(1.6f), true);
            prevX = x;
            prevY = y;
        }
        // Live orbit phase bead.
        if (snap.active) {
            const auto pt = evaluateOrbit(shape, static_cast<double>(snap.orbitPhase), depth);
            const float bx = midX + static_cast<float>(pt.dx / 0.34) * ringR;
            const float by = midY - static_cast<float>(pt.dy / 0.34) * ringR;
            canvas.setColor(iceLight());
            canvas.circle(bx - graph.px(4.0f), by - graph.px(4.0f), graph.px(8.0f));
        }

        // Mini sample waveform overview along the bottom inset!
        const float waveY = py0 + ph + graph.px(12.0f);
        const float waveH = graph.px(24.0f);
        const float barW = pw / static_cast<float>(kOverviewPoints);
        for (std::size_t i = 0; i < kOverviewPoints; ++i) {
            const float pk = std::clamp(terrain.waveOverview[i], 0.04f, 1.0f);
            const float bh = pk * waveH;
            canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.28f + 0.35f * pk));
            canvas.rectangle(px0 + static_cast<float>(i) * barW, waveY + 0.5f * (waveH - bh),
                             std::max(1.0f, barW - 0.8f), bh);
        }
    };

    p.valueAt(ParamId::cursorX, "CURSOR X", 0, 0);
    p.valueAt(ParamId::cursorY, "CURSOR Y", 1, 0);
    p.valueAt(ParamId::radius, "RADIUS", 0, 1);
    p.valueAt(ParamId::orbitDepth, "ORBIT DEPTH", 1, 1);
    auto& rateTape = p.valueAt(ParamId::orbitRate, "ORBIT RATE", 0, 2);
    auto& barsTape = p.valueAt(ParamId::orbitBars, "ORBIT BARS", 1, 2);
    rateTape.setRelevant([&ctx] { return !flagOf(ctx, ParamId::orbitSync); });
    barsTape.setRelevant([&ctx] { return flagOf(ctx, ParamId::orbitSync); });
    p.valueAt(ParamId::pitchLock, "PITCH LOCK", 0, 3);
    p.valueAt(ParamId::cellNorm, "CELL LEVEL", 1, 3);
    return page;
}

// ============================================================================
// 2. GRAIN PAGE (Silk/Cloud/Prism, Shimmer, interactive Adaptive Window graph)
// ============================================================================
std::unique_ptr<Page> grainPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "GRAIN", [&ctx] { return choiceText(ctx, ParamId::grainMode); });
    Page& p = *page;
    p.setRole("Rate-aware WSOLA & extrema-locked Silk, Cloud and Prism grain synthesis.");
    p.tokens(ParamId::grainMode, "MODE", 11.5f, 12.0f);
    p.chooser(ParamId::shimmerMode, "SHIMMER INTERVAL");
    p.leftValue(ParamId::grainPitch, "GRAIN PITCH");

    auto& g = p.display();
    g.setInsets(16.0f, 24.0f, 16.0f, 22.0f);
    Graph::Handle h;
    h.x = static_cast<int>(ParamId::grainSizeMs);
    h.y = static_cast<int>(ParamId::smoothness);
    h.place = [&ctx](bool played) {
        const float ms = played ? ctx.model.played(static_cast<int>(ParamId::grainSizeMs))
                                : ctx.model.restParams()[ParamId::grainSizeMs];
        const float sm = played ? ctx.model.played(static_cast<int>(ParamId::smoothness))
                                : ctx.model.restParams()[ParamId::smoothness];
        return visage::Point{toNormalized(spec(ParamId::grainSizeMs), ms), std::clamp(sm, 0.0f, 1.0f)};
    };
    h.pick = [&ctx](visage::Point u) {
        const float ms = fromNormalized(spec(ParamId::grainSizeMs), std::clamp(u.x, 0.0f, 1.0f));
        ctx.model.set(ParamId::grainSizeMs, ctx.model.throughRoutes(ParamId::grainSizeMs, ms));
        ctx.model.set(ParamId::smoothness, ctx.model.throughRoutes(ParamId::smoothness, std::clamp(u.y, 0.0f, 1.0f)));
    };
    g.addHandle(std::move(h));
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::grainMode));
        k.add(ctx.model.get(ParamId::grainSizeMs));
        k.add(ctx.model.get(ParamId::density));
        k.add(ctx.model.get(ParamId::smoothness));
        k.add(ctx.model.get(ParamId::attackSnap));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const float smooth = ctx.model.played(static_cast<int>(ParamId::smoothness));
        const float dens = ctx.model.played(static_cast<int>(ParamId::density));
        const float sizeMs = ctx.model.played(static_cast<int>(ParamId::grainSizeMs));

        char cap[96];
        std::snprintf(cap, sizeof cap, "WINDOW  ·  %.0f MS  ·  %.1fX OVERLAP  ·  DRAG SIZE / SMOOTH",
                      static_cast<double>(sizeMs), static_cast<double>(dens));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.55f;

        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.08f));
        hline(canvas, px0, py0 + ph, pw, graph.px(1.0f), t.inkA(0.10f));

        // Overlap shadow windows showing real density COLA stream.
        const int nWin = std::clamp(static_cast<int>(std::round(dens)), 1, 7);
        for (int wi = 0; wi < nWin; ++wi) {
            const float off = (static_cast<float>(wi) - 0.5f * static_cast<float>(nWin - 1)) * 0.12f;
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.16f));
            for (int i = 0; i < 64; ++i) {
                const float u = static_cast<float>(i) / 63.0f;
                const float wv = static_cast<float>(hba::dsp::adaptiveGrainWindow(u, smooth, 0.1));
                const float x = px0 + std::clamp(u + off, 0.0f, 1.0f) * pw;
                const float y = py0 + ph - wv * ph * 0.88f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(1.1f), true);
                ox = x;
                oy = y;
            }
        }

        // Live grain waveform inside the window!
        {
            float ox = 0.0f, oy = midY;
            canvas.setColor(hba::ui::colour::withAlpha(t.ink, snap.active ? 0.62f : 0.24f));
            for (int i = 0; i < kTelemetryWavePts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
                const float wv = static_cast<float>(hba::dsp::adaptiveGrainWindow(u, smooth, 0.1));
                const float s = snap.active ? snap.grainWave[static_cast<std::size_t>(i)]
                                            : (0.48f * std::sin(u * 30.0f) + 0.18f * std::sin(u * 60.0f)) * wv;
                const float x = px0 + u * pw;
                const float y = midY - std::clamp(s, -1.0f, 1.0f) * ph * 0.38f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(1.3f), true);
                ox = x;
                oy = y;
            }
        }

        // Primary adaptive window envelope.
        {
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(iceLight());
            for (int i = 0; i < 96; ++i) {
                const float u = static_cast<float>(i) / 95.0f;
                const float wv = static_cast<float>(hba::dsp::adaptiveGrainWindow(u, smooth, 0.1));
                const float x = px0 + u * pw;
                const float y = py0 + ph - wv * ph * 0.90f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(2.0f), true);
                ox = x;
                oy = y;
            }
        }
    };

    p.valueAt(ParamId::grainSizeMs, "SIZE", 0, 0);
    p.valueAt(ParamId::density, "DENSITY", 1, 0);
    p.valueAt(ParamId::smoothness, "SMOOTH", 0, 1);
    p.valueAt(ParamId::shimmer, "SHIMMER", 1, 1);
    p.valueAt(ParamId::stereoSpread, "SPREAD", 0, 2);
    p.valueAt(ParamId::attackSnap, "ATTACK SNAP", 1, 2).setRelevant([&ctx] {
        return static_cast<GrainMode>(choiceOf(ctx, ParamId::grainMode)) == GrainMode::prism;
    });
    p.valueAt(ParamId::jitter, "JITTER", 0, 3);
    p.valueAt(ParamId::reverseProb, "REVERSE", 1, 3);
    return page;
}

// ============================================================================
// 3. FILTER & SUB PAGE (23 Studio Filters, exact FilterResponse, ADAA2 Warmth, Mono Sub Lock)
// ============================================================================
std::unique_ptr<Page> filterPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FILTER  ·  SUB", [&ctx] {
        return std::string(hba::dsp::filterInfo(filterModelAt(choiceOf(ctx, ParamId::filterModel))).name);
    });
    Page& p = *page;
    p.setRole("23 studio filter models, ADAA2 warmth, and lowest-note 24 dB/oct mono sub lock.");
    p.chooser(ParamId::filterModel, "MODEL");
    p.tokens(ParamId::subOctave, "SUB OCTAVE", 11.5f, 12.0f);
    p.toggle(ParamId::subLock, "Mono Sub Lock");

    auto& g = p.display();
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    Graph::Handle fh;
    fh.x = static_cast<int>(ParamId::filterCutoff);
    fh.y = static_cast<int>(ParamId::filterRes);
    fh.place = [&ctx](bool played) {
        const float cut =
            played ? ctx.model.playedFilter()[ParamId::filterCutoff] : ctx.model.restParams()[ParamId::filterCutoff];
        const float res = played ? ctx.model.played(static_cast<int>(ParamId::filterRes))
                                 : ctx.model.restParams()[ParamId::filterRes];
        return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
    };
    fh.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::filterCutoff,
                      ctx.model.throughRoutes(ParamId::filterCutoff, static_cast<double>(kFreqAxis.value(u.x))));
        ctx.model.set(ParamId::filterRes, ctx.model.throughRoutes(ParamId::filterRes, std::clamp(u.y, 0.0f, 1.0f)));
    };
    g.addHandle(std::move(fh));

    const auto trace = std::make_shared<Trace>();
    const auto restTrace = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::filterModel));
        k.add(ctx.model.get(ParamId::filterCutoff));
        k.add(ctx.model.get(ParamId::filterRes));
        k.add(ctx.model.get(ParamId::filterShape));
        k.add(ctx.model.get(ParamId::subSplitHz));
        k.add(ctx.model.get(ParamId::subLock));
        k.add(static_cast<float>(ctx.model.filterRate()));
        k.add(ctx.model.visuals().effectiveCutoffHz);
        return k.asFloat();
    };
    g.onPaint = [&ctx, trace, restTrace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const Params played = ctx.model.playedFilter();
        const auto fm = filterModelAt(played.choice(ParamId::filterModel));
        const auto& finfo = hba::dsp::filterInfo(fm);

        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              upper(finfo.name) + (finfo.nonlinear ? "  ·  NONLINEAR DRIVE" : "  ·  EXACT RESPONSE"));

        // Live 32-band output spectrum behind the response curve.
        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float x0 = graph.toX(kFreqAxis.unit(static_cast<float>(spectrumBandHz(b - 0.5))));
                const float x1 = graph.toX(kFreqAxis.unit(static_cast<float>(spectrumBandHz(b + 0.5))));
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float bh = lvl * graph.plotH() * 0.85f;
                canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.14f + 0.14f * lvl));
                canvas.rectangle(x0, graph.plotY() + graph.plotH() - bh, std::max(1.0f, x1 - x0 - 1.2f), bh);
            }
        }

        // Sub Split crossover marker line.
        if (flagOf(ctx, ParamId::subLock)) {
            const float splitHz = ctx.model.played(static_cast<int>(ParamId::subSplitHz));
            const float sx = graph.toX(kFreqAxis.unit(splitHz));
            vline(canvas, sx, graph.plotY(), graph.plotH(), graph.px(1.2f),
                  hba::ui::colour::withAlpha(warmLight(), 0.55f));
            caps(canvas, ctx, "SUB SPLIT", sx + graph.px(4.0f), graph.plotY() + graph.px(2.0f), graph.px(10.0f), 0.72f,
                 8.0f, visage::Font::kLeft, 0.0f, warmLight());
        }

        // Compute exact FilterResponse dB arrays (rest ghost + live).
        std::array<float, hba::dsp::kPicturePoints> curveDb{};
        ctx.model.filterCurve(played, kLowHz, kHighHz, curveDb);
        if (snap.active) {
            const Params& rest = ctx.model.restParams();
            std::array<float, hba::dsp::kPicturePoints> rDb{};
            ctx.model.filterCurve(rest, kLowHz, kHighHz, rDb);
            restTrace->set(rDb, kFloorDb, kCeilingDb);
            restTrace->draw(canvas, graph, Look::ghost);
        }
        trace->setTint(t.accent);
        trace->set(curveDb, kFloorDb, kCeilingDb);
        trace->draw(canvas, graph, Look::light, 0.0f, 1.0f);
    };

    auto& cutTape = p.valueAt(ParamId::filterCutoff, "CUTOFF", 0, 0);
    auto& resTape = p.valueAt(ParamId::filterRes, "RESONANCE", 1, 0);
    auto& shpTape = p.valueAt(ParamId::filterShape, "SHAPE", 0, 1);
    // The table leaves a control's name empty where the model has no such control.
    const auto info = [&ctx]() -> const hba::dsp::FilterInfo& {
        return hba::dsp::filterInfo(filterModelAt(choiceOf(ctx, ParamId::filterModel)));
    };
    cutTape.setRelevant([info] { return !info().cutoff.empty(); });
    resTape.setRelevant([info] { return !info().res.empty(); });
    shpTape.setRelevant([info] { return !info().shape.empty(); });
    p.valueAt(ParamId::filterEnvAmt, "ENV AMT", 1, 1);
    p.valueAt(ParamId::filterKeyTrack, "KEY TRACK", 0, 2);
    p.valueAt(ParamId::warmth, "WARMTH", 1, 2);
    p.valueAt(ParamId::subLevel, "SUB LEVEL", 0, 3);
    p.valueAt(ParamId::subSplitHz, "SUB SPLIT", 1, 3);

    p.onTick = [&ctx, &cutTape, &resTape, &shpTape, last = -1]() mutable {
        const int model = choiceOf(ctx, ParamId::filterModel);
        if (model == last)
            return false;
        last = model;
        const auto& info = hba::dsp::filterInfo(filterModelAt(model));
        cutTape.setLabel(info.cutoff.empty() ? "CUTOFF" : upper(info.cutoff));
        resTape.setLabel(info.res.empty() ? "RESONANCE" : upper(info.res));
        shpTape.setLabel(info.shape.empty() ? "SHAPE" : upper(info.shape));
        return true;
    };
    return page;
}

// ============================================================================
// 4. ENVELOPES & VOICING PAGE (Canonical HBA Voicing + Dual EnvGraph + GlideGraph)
// ============================================================================
std::unique_ptr<Page> envelopesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "ENVELOPES  ·  VOICING", [&ctx] { return choiceText(ctx, ParamId::voiceMode); });
    Page& p = *page;
    p.setRole("Voice mode, glide, MPE, tuning, and envelopes.");
    hba::kit::voicingColumn(p, voicing());

    // Dual interactive ADSR EnvGraphs on top half of centre, standard glideGraph below!
    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& modGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::envAttack, ParamId::envDecay, ParamId::envSustain,
                                               ParamId::envRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.place(ampGraph, kCentreX, 28.0f, 234.0f, 114.0f);
    p.place(modGraph, kCentreX + 254.0f, 28.0f, 234.0f, 114.0f);

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 166.0f, kCentreW, 98.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "AMP ENVELOPE", p.px(kCentreX), p.px(12.0f), p.px(11.0f), 0.55f, 8.5f);
        caps(canvas, ctx, "MOD ENVELOPE", p.px(kCentreX + 254.0f), p.px(12.0f), p.px(11.0f), 0.55f, 8.5f);
    };

    p.valueAt(ParamId::ampAttack, "AMP ATTACK", 0, 0);
    p.valueAt(ParamId::ampDecay, "AMP DECAY", 1, 0);
    p.valueAt(ParamId::ampSustain, "AMP SUSTAIN", 0, 1);
    p.valueAt(ParamId::ampRelease, "AMP RELEASE", 1, 1);
    p.valueAt(ParamId::envAttack, "MOD ATTACK", 0, 2);
    p.valueAt(ParamId::envDecay, "MOD DECAY", 1, 2);
    p.valueAt(ParamId::envRelease, "MOD RELEASE", 0, 3);
    p.valueAt(ParamId::velSens, "VELOCITY", 1, 3);
    return page;
}

// ============================================================================
// 5. HALO & OUTPUT PAGE (8x8 Kronecker Diffusion Decay Picture + Sample / Output controls)
// ============================================================================
std::unique_ptr<Page> haloPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "HALO  ·  OUTPUT", [] { return std::string("Kronecker Halo"); });
    Page& p = *page;
    p.setRole("Passive 8x8 Kronecker unitary diffusion space with octave shimmer and soft ceiling.");
    p.toggle(ParamId::limit, "Output Ceiling Limiter");
    p.toggle(ParamId::touchPlay, "Terrain Touch Audition");

    auto& loadBtn =
        p.own<hba::kit::TextButton>(ctx, "LOAD AUDIO SAMPLE…", [&ctx] { ctx.model.openSampleBrowser(); }, 10.5f);
    auto& clearBtn =
        p.own<hba::kit::TextButton>(ctx, "CLEAR USER SAMPLE", [&ctx] { ctx.model.clearUserSample(); }, 10.5f);
    loadBtn.setJustification(visage::Font::kLeft);
    clearBtn.setJustification(visage::Font::kLeft);
    p.leftFrame(loadBtn, 24.0f, "USER SAMPLE");
    p.leftFrame(clearBtn, 24.0f);

    auto& g = p.display();
    g.setInsets(26.0f, 24.0f, 16.0f, 22.0f);
    Graph::Handle hh;
    hh.x = static_cast<int>(ParamId::haloDecay);
    hh.y = static_cast<int>(ParamId::haloDamp);
    hh.place = [&ctx](bool played) {
        const float dec = played ? ctx.model.played(static_cast<int>(ParamId::haloDecay))
                                 : ctx.model.restParams()[ParamId::haloDecay];
        const float damp =
            played ? ctx.model.played(static_cast<int>(ParamId::haloDamp)) : ctx.model.restParams()[ParamId::haloDamp];
        return visage::Point{toNormalized(spec(ParamId::haloDecay), dec), toNormalized(spec(ParamId::haloDamp), damp)};
    };
    hh.pick = [&ctx](visage::Point u) {
        const float ms = fromNormalized(spec(ParamId::haloDecay), std::clamp(u.x, 0.0f, 1.0f));
        const float hz = fromNormalized(spec(ParamId::haloDamp), std::clamp(u.y, 0.0f, 1.0f));
        ctx.model.set(ParamId::haloDecay, ctx.model.throughRoutes(ParamId::haloDecay, ms));
        ctx.model.set(ParamId::haloDamp, ctx.model.throughRoutes(ParamId::haloDamp, hz));
    };
    g.addHandle(std::move(hh));
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::haloMix));
        k.add(ctx.model.get(ParamId::haloDecay));
        k.add(ctx.model.get(ParamId::haloDamp));
        k.add(ctx.model.get(ParamId::haloShimmer));
        k.add(ctx.model.get(ParamId::haloWidth));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const float mix = ctx.model.played(static_cast<int>(ParamId::haloMix));
        const float decayMs = ctx.model.played(static_cast<int>(ParamId::haloDecay));
        const float dampHz = ctx.model.played(static_cast<int>(ParamId::haloDamp));
        const float shim = ctx.model.played(static_cast<int>(ParamId::haloShimmer));

        char cap[96];
        std::snprintf(cap, sizeof cap, "8X8 KRONECKER HALO  ·  RT60 %.2f S  ·  DAMP %.1f KHZ",
                      static_cast<double>(decayMs * 0.001f), static_cast<double>(dampHz * 0.001f));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();

        // Time grid lines (0s .. 6s).
        for (int sec = 1; sec <= 6; ++sec) {
            const float x = px0 + (static_cast<float>(sec) / 6.0f) * pw;
            vline(canvas, x, py0, ph, graph.px(1.0f), t.inkA(0.06f));
        }
        hline(canvas, px0, py0 + ph, pw, graph.px(1.0f), t.inkA(0.10f));

        // Three decays: the lows, which last Decay; 4 kHz, which Damp takes off sooner; and the shimmer's octave.
        const double lowSec = static_cast<double>(decayMs) * 0.001;
        const double highSec = haloDecaySeconds(lowSec, static_cast<double>(dampHz), 4000.0, ctx.model.sampleRate());
        const float ampScale = 0.25f + 0.75f * mix;

        const auto drawDecay = [&](double decaySec, unsigned col, float widthPx, double shimmer01) {
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(col);
            for (int i = 0; i < 80; ++i) {
                const float u = static_cast<float>(i) / 79.0f;
                const double sec = static_cast<double>(u) * 6.0;
                const double level = shimmer01 > 0.0 ? haloShimmerLevel(shimmer01, sec) : 1.0;
                const float env = static_cast<float>(haloFall(sec, decaySec) * level) * ampScale;
                const float x = px0 + u * pw;
                const float y = py0 + ph - std::clamp(env, 0.0f, 1.0f) * ph * 0.90f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(widthPx), true);
                ox = x;
                oy = y;
            }
        };

        drawDecay(highSec, hba::ui::colour::withAlpha(t.ink, 0.35f), 1.25f, 0.0);
        if (shim > 0.02f)
            drawDecay(lowSec, hba::ui::colour::withAlpha(warmLight(), 0.25f + 0.65f * shim), 1.6f,
                      static_cast<double>(shim));
        drawDecay(lowSec, t.accent, 2.0f, 0.0);
    };

    p.valueAt(ParamId::haloMix, "HALO MIX", 0, 0);
    p.valueAt(ParamId::haloDecay, "DECAY", 1, 0);
    p.valueAt(ParamId::haloDamp, "DAMP", 0, 1);
    p.valueAt(ParamId::haloShimmer, "SHIMMER", 1, 1);
    p.valueAt(ParamId::haloWidth, "WIDTH", 0, 2);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 2);
    p.valueAt(ParamId::ceiling, "CEILING", 0, 3).setRelevant([&ctx] { return flagOf(ctx, ParamId::limit); });
    p.valueAt(ParamId::glideMs, "GLIDE", 1, 3);
    return page;
}

// ============================================================================
// 6. SHARED MOTION MODULATOR & MATRIX PAGES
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
        addPage(terrainPage(ctx));
        addPage(grainPage(ctx));
        addPage(filterPage(ctx));
        addPage(envelopesPage(ctx));
        addPage(haloPage(ctx));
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

} // namespace ts::ui
