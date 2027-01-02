// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Apside Deck: 5 station pages (Orbit, Bridge, Tone, Envelopes & Voicing, Space & Output),
// followed by 4 Motion curve modulators, 48-slot Matrix, Route Responses, and Preset Library.
#include "panels.h"

#include "aps/engine.h"
#include "aps/filter_law.h"

#include <hba/host/latest_render.h>
#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/motion_pages.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace aps::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotTop;
using Page = hba::kit::PageOf<Context>;

constexpr float kEchoFreeSpanSec = 2.4f;
constexpr float kEchoFeedbackTop = spec(ParamId::echoFeedback).max;
constexpr float kEchoFloorDb = -60.0f;

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
bool flagOf(const Context& ctx, ParamId id) { return ctx.model.get(id) >= 0.5f; }

float freqToUnit(float hz) { return std::clamp(kFreqAxis.unit(std::clamp(hz, kLowHz, kHighHz)), 0.0f, 1.0f); }
float unitToFreq(float u) { return kFreqAxis.value(std::clamp(u, 0.0f, 1.0f)); }

struct EchoAxis {
    int beats;
    double seconds;
};

EchoAxis echoAxis(const Params& played, double bpm) {
    if (!played.on(ParamId::echoSync))
        return {0, kEchoFreeSpanSec};
    const double quarters = kEchoDivQuarters[static_cast<std::size_t>(played.choice(ParamId::echoDiv))];
    int beats = quarters <= 1.0 ? 4 : (quarters <= 2.0 ? 8 : 16);
    while (beats > 4 && beats * 60.0 / bpm > 8.0)
        beats /= 2;
    return {beats, beats * 60.0 / bpm};
}

struct EchoRequest {
    Params played;
    double bpm;
    double seconds;
};

struct EchoPicture {
    static constexpr int kColumns = 148;
    double seconds = 0.0;
    std::array<float, kColumns> leftDb{};
    std::array<float, kColumns> rightDb{};

    static std::shared_ptr<const EchoPicture> measure(const EchoRequest& req) {
        constexpr double kRate = 48000.0;
        const int count = static_cast<int>(req.seconds * kRate);
        std::vector<float> left(static_cast<std::size_t>(count)), right(static_cast<std::size_t>(count));
        Engine::measureEchoBlock(req.played, req.bpm, kRate, left.data(), right.data(), count);
        const auto columns = [count](const std::vector<float>& wet, std::array<float, kColumns>& db) {
            for (int c = 0; c < kColumns; ++c) {
                double energy = 0.0;
                const int to = static_cast<int>(static_cast<long long>(c + 1) * count / kColumns);
                for (int i = static_cast<int>(static_cast<long long>(c) * count / kColumns); i < to; ++i)
                    energy += static_cast<double>(wet[static_cast<std::size_t>(i)]) *
                              static_cast<double>(wet[static_cast<std::size_t>(i)]);
                db[static_cast<std::size_t>(c)] = static_cast<float>(10.0 * std::log10(std::max(energy, 1.0e-12)));
            }
        };
        auto picture = std::make_shared<EchoPicture>();
        picture->seconds = req.seconds;
        columns(left, picture->leftDb);
        columns(right, picture->rightDb);
        return picture;
    }
};

struct EchoDisplay {
    hba::host::LatestRender<EchoRequest, EchoPicture> worker{EchoPicture::measure, std::chrono::milliseconds(16)};
    std::array<double, 6> requested{};
    std::shared_ptr<const EchoPicture> picture;

    bool update(const Params& played, double bpm) {
        if (played[ParamId::echoMix] <= 0.0f)
            return false;
        const auto axis = echoAxis(played, bpm);
        const std::array<double, 6> key{axis.seconds,
                                        axis.beats ? bpm : 0.0,
                                        played[axis.beats ? ParamId::echoDiv : ParamId::echoTime],
                                        played[ParamId::echoFeedback],
                                        played[ParamId::echoDiffusion],
                                        played[ParamId::echoDamp]};
        if (requested != key) {
            requested = key;
            worker.request({played, bpm, axis.seconds});
        }
        const auto latest = worker.latest();
        if (latest == picture)
            return false;
        picture = latest;
        return true;
    }
};

// ============================================================================
// 1. ORBIT PAGE (4D Pitch-Locked Driven Limit-Cycle Oscillator)
// ============================================================================
std::unique_ptr<Page> orbitPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ORBIT  ·  4D LIMIT-CYCLE",
                                       [&ctx] { return choiceText(ctx, ParamId::oscSpecies); });
    Page& p = *page;
    p.setRole("Eight pitch-locked 4D dynamical species with Pinch, period-doubling Bifurcate, Torus, and Catch.");
    p.group("Orbit");
    p.chooser(ParamId::oscSpecies, "SPECIES");
    p.tokens(ParamId::unisonVoices, "UNISON VOICES", 11.5f, 14.0f);

    auto& g = p.display();
    p.wideOnly(g);
    g.setInsets(16.0f, 24.0f, 16.0f, 20.0f);
    {
        Graph::Handle h;
        h.name = "Pinch · Bifurcate";
        h.x = static_cast<int>(ParamId::pinch);
        h.y = static_cast<int>(ParamId::bifurcate);
        h.place = [&ctx](bool played) {
            const float pn =
                played ? ctx.model.played(static_cast<int>(ParamId::pinch)) : ctx.model.restParams()[ParamId::pinch];
            const float bf = played ? ctx.model.played(static_cast<int>(ParamId::bifurcate))
                                    : ctx.model.restParams()[ParamId::bifurcate];
            return visage::Point{std::clamp(pn, 0.0f, 1.0f), std::clamp(bf, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::pinch, ctx.model.throughRoutes(ParamId::pinch, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::bifurcate, ctx.model.throughRoutes(ParamId::bifurcate, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h));
    }
    {
        Graph::Handle h2;
        h2.name = "Torus · Catch";
        h2.x = static_cast<int>(ParamId::torus);
        h2.y = static_cast<int>(ParamId::catchAmt);
        h2.place = [&ctx](bool played) {
            const float tr =
                played ? ctx.model.played(static_cast<int>(ParamId::torus)) : ctx.model.restParams()[ParamId::torus];
            const float ct = played ? ctx.model.played(static_cast<int>(ParamId::catchAmt))
                                    : ctx.model.restParams()[ParamId::catchAmt];
            return visage::Point{std::clamp(tr, 0.0f, 1.0f), std::clamp(ct, 0.0f, 1.0f)};
        };
        h2.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::torus, ctx.model.throughRoutes(ParamId::torus, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::catchAmt, ctx.model.throughRoutes(ParamId::catchAmt, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h2));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::oscSpecies));
        k.add(ctx.model.get(ParamId::pinch));
        k.add(ctx.model.get(ParamId::bifurcate));
        k.add(ctx.model.get(ParamId::torus));
        k.add(ctx.model.get(ParamId::catchAmt));
        return k.asFloat();
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };

    struct OrbitCache {
        std::array<float, 4> key{-1.0f, -1.0f, -1.0f, -1.0f};
        std::array<float, kTelemetryOrbitPts> x1{}, x2{}, x3{}, x4{};
    };
    auto orbitCache = std::make_shared<OrbitCache>();
    g.onPaint = [&ctx, orbitCache](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const bool sounding = snap.active;
        const Params played = ctx.model.playedParams();
        const int spIdx = played.choice(ParamId::oscSpecies);
        const float pinch = sounding ? snap.effectivePinch : std::clamp(played[ParamId::pinch], 0.0f, 1.0f);
        const float bif = sounding ? snap.effectiveBifurcate : std::clamp(played[ParamId::bifurcate], 0.0f, 1.0f);
        const float tor = sounding ? snap.effectiveTorus : std::clamp(played[ParamId::torus], 0.0f, 1.0f);

        char cap[96];
        std::snprintf(cap, sizeof cap, "%s  ·  DRAG PINCH/BIFURCATE OR TORUS/CATCH",
                      upper(choices::species[static_cast<std::size_t>(spIdx)]).c_str());
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX(), py0 = graph.plotY(), pw = graph.plotW(), ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;
        hline(canvas, px0, midY, pw, graph.px(0.9f), t.inkA(0.08f));
        vline(canvas, px0 + pw * 0.5f, py0, ph, graph.px(0.8f), t.inkA(0.05f));

        const std::array<float, kTelemetryOrbitPts>* wave1 = &orbitCache->x1;
        const std::array<float, kTelemetryOrbitPts>* wave3 = &orbitCache->x3;
        if (sounding && snap.activeVoices > 0) {
            wave1 = &snap.orbitX1;
            wave3 = &snap.orbitX3;
        } else {
            const std::array<float, 4> key{static_cast<float>(spIdx), pinch, bif, tor};
            if (orbitCache->key != key) {
                orbitCache->key = key;
                Engine::sampleRestingOrbit(spIdx, pinch, bif, tor, orbitCache->x1, orbitCache->x2, orbitCache->x3,
                                           orbitCache->x4);
            }
        }

        // Two-period time waveform of the 4D limit cycle (visually exposes period-2 bifurcation asymmetry!)
        float ox = 0.0f, oy = 0.0f;
        for (int i = 0; i < kTelemetryOrbitPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kTelemetryOrbitPts - 1);
            const float wx = px0 + u * pw;
            const float wy = std::clamp(midY - (*wave1)[static_cast<std::size_t>(i)] * ph * 0.34f, py0, py0 + ph);
            if (i > 0) {
                canvas.setColor(hba::ui::colour::withAlpha(copperLight(), sounding ? 0.96f : 0.88f));
                canvas.segment(ox, oy, wx, wy, graph.px(1.85f), true);
            }
            ox = wx;
            oy = wy;
        }
        // Shadow mode x3 overlay
        for (int i = 0; i < kTelemetryOrbitPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kTelemetryOrbitPts - 1);
            const float wx = px0 + u * pw;
            const float wy = std::clamp(midY - (*wave3)[static_cast<std::size_t>(i)] * ph * 0.28f, py0, py0 + ph);
            if (i > 0) {
                canvas.setColor(hba::ui::colour::withAlpha(iceLight(), sounding ? 0.58f : 0.45f));
                canvas.segment(ox, oy, wx, wy, graph.px(1.25f), true);
            }
            ox = wx;
            oy = wy;
        }
    };

    p.valueAt(ParamId::pinch, "PINCH", 0, 0);
    p.valueAt(ParamId::bifurcate, "BIFURCATE", 1, 0);
    p.valueAt(ParamId::torus, "TORUS", 0, 1);
    p.valueAt(ParamId::catchAmt, "CATCH", 1, 1);
    p.valueAt(ParamId::oscLevel, "ORBIT LEVEL", 0, 2);
    p.valueAt(ParamId::unisonDetune, "DETUNE", 1, 2);
    p.valueAt(ParamId::unisonSpread, "SPREAD", 0, 3);
    p.valueAt(ParamId::oscOctave, "ORBIT OCTAVE", 1, 3);
    return page;
}

// ============================================================================
// 2. BRIDGE PAGE (Real-Time Neural Jawari Curved-Bridge Contact Filter)
// ============================================================================
std::unique_ptr<Page> bridgePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "BRIDGE  ·  NEURAL JAWARI", [&ctx] {
        return ctx.model.format(ParamId::jawariHz, ctx.model.get(ParamId::jawariHz));
    });
    Page& p = *page;
    p.setRole("48 kHz neural Signorini unilateral curved-bridge contact filter with 3-mode bouncing recoil.");
    p.group("Bridge");
    p.toggle(ParamId::subToBridge, "Route Sub Into Bridge");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    p.wideOnly(g);
    g.setInsets(16.0f, 24.0f, 16.0f, 20.0f);
    {
        Graph::Handle h;
        h.name = "Curve · Press";
        h.x = static_cast<int>(ParamId::jawariCurve);
        h.y = static_cast<int>(ParamId::jawariPress);
        h.place = [&ctx](bool played) {
            const float cv = played ? ctx.model.played(static_cast<int>(ParamId::jawariCurve))
                                    : ctx.model.restParams()[ParamId::jawariCurve];
            const float pr = played ? ctx.model.played(static_cast<int>(ParamId::jawariPress))
                                    : ctx.model.restParams()[ParamId::jawariPress];
            return visage::Point{std::clamp(cv, 0.0f, 1.0f), std::clamp(pr, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::jawariCurve,
                          ctx.model.throughRoutes(ParamId::jawariCurve, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::jawariPress,
                          ctx.model.throughRoutes(ParamId::jawariPress, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h));
    }
    {
        Graph::Handle h2;
        h2.name = "Recoil Hz · Recoil";
        h2.x = static_cast<int>(ParamId::jawariHz);
        h2.y = static_cast<int>(ParamId::jawariRecoil);
        h2.place = [&ctx](bool played) {
            const auto& hzSpec = spec(ParamId::jawariHz);
            const float hz = played
                                 ? (ctx.model.visuals().active ? ctx.model.visuals().effectiveRecoilHz
                                                               : ctx.model.played(static_cast<int>(ParamId::jawariHz)))
                                 : ctx.model.restParams()[ParamId::jawariHz];
            const float rec = played ? ctx.model.played(static_cast<int>(ParamId::jawariRecoil))
                                     : ctx.model.restParams()[ParamId::jawariRecoil];
            return visage::Point{std::clamp(toNormalized(hzSpec, hz), 0.0f, 1.0f), std::clamp(rec, 0.0f, 1.0f)};
        };
        h2.pick = [&ctx](visage::Point u) {
            const auto& hzSpec = spec(ParamId::jawariHz);
            const float hz = fromNormalized(hzSpec, std::clamp(u.x, 0.0f, 1.0f));
            ctx.model.set(ParamId::jawariHz, ctx.model.throughRoutes(ParamId::jawariHz, hz));
            ctx.model.set(ParamId::jawariRecoil,
                          ctx.model.throughRoutes(ParamId::jawariRecoil, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h2));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::jawariPress));
        k.add(ctx.model.get(ParamId::jawariCurve));
        k.add(ctx.model.get(ParamId::jawariYield));
        k.add(ctx.model.get(ParamId::jawariRecoil));
        k.add(ctx.model.get(ParamId::jawariHz));
        k.add(ctx.model.get(ParamId::jawariSpan));
        return k.asFloat();
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const bool sounding = snap.active;
        const Params played = ctx.model.playedParams();
        const float press = sounding ? snap.effectivePress : std::clamp(played[ParamId::jawariPress], 0.0f, 1.0f);
        const float curve = std::clamp(played[ParamId::jawariCurve], 0.0f, 1.0f);
        const float yield = std::clamp(played[ParamId::jawariYield], 0.0f, 1.0f);
        const float recoil = std::clamp(played[ParamId::jawariRecoil], 0.0f, 1.0f);
        const float span01 = std::clamp(played[ParamId::jawariSpan], 0.0f, 1.0f);
        const float hz = sounding ? snap.effectiveRecoilHz : played[ParamId::jawariHz];
        const float bPos = sounding ? 0.5f * (snap.bridgePosL + snap.bridgePosR) : 0.0f;
        const float impact = sounding ? std::clamp(snap.bridgeImpact, 0.0f, 1.0f) : 0.0f;

        char cap[112];
        std::snprintf(cap, sizeof cap, "CURVED BRIDGE  ·  RECOIL %.0f HZ  ·  DRAG CURVE/PRESS OR RECOIL",
                      static_cast<double>(hz));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX(), py0 = graph.plotY(), pw = graph.plotW(), ph = graph.plotH();
        const float midY = py0 + ph * 0.46f;
        const float ampY = ph * 0.36f;
        hline(canvas, px0, midY, pw, graph.px(0.85f), t.inkA(0.08f));

        // Subtle 3-mode Recoil resonance guide lines across log Recoil Hz axis
        const auto& hzSpec = spec(ParamId::jawariHz);
        const std::array<float, 3> modes{hz, hz * (2.37f + 0.42f * curve), hz * (4.85f + 0.85f * yield)};
        for (int m = 0; m < 3; ++m) {
            const float mf = modes[static_cast<std::size_t>(m)];
            if (mf < hzSpec.min || mf > hzSpec.max)
                continue;
            const float mx = px0 + toNormalized(hzSpec, mf) * pw;
            const float alpha = (m == 0 ? 0.22f : (m == 1 ? 0.12f : 0.07f)) * (0.35f + 0.65f * recoil);
            vline(canvas, mx, py0, ph, graph.px(m == 0 ? 1.1f : 0.8f), hba::ui::colour::withAlpha(sparkLight(), alpha));
        }

        // Shaded curved Jawari solid bridge surface
        constexpr int kN = 64;
        std::array<float, kN> bx{}, by{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const float surf = jawariBridgeSurfaceY(press, curve, span01, bPos * 0.65f, u);
            bx[static_cast<std::size_t>(i)] = px0 + u * pw;
            by[static_cast<std::size_t>(i)] = std::clamp(midY - surf * ampY, py0 + graph.px(2.0f), py0 + ph);
        }
        const float botY = py0 + ph;
        for (int i = 0; i + 1 < kN; ++i) {
            const auto i0 = static_cast<std::size_t>(i);
            const float colW = (bx[i0 + 1] - bx[i0]) + 0.6f;
            const float graz = std::max(0.0f, 1.0f - static_cast<float>(i) / 32.0f);
            canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.05f + 0.06f * graz + 0.09f * impact * graz));
            canvas.rectangle(bx[i0], by[i0], colW, std::max(0.0f, botY - by[i0]));
        }
        for (int i = 0; i + 1 < kN; ++i) {
            const auto i0 = static_cast<std::size_t>(i);
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const float hot = std::clamp((1.0f - u * 1.4f) * (0.20f + 0.80f * impact), 0.0f, 1.0f);
            canvas.setColor(
                hba::ui::colour::withAlpha(hot > 0.45f ? sparkLight() : iceLight(), 0.60f + 0.40f * (1.0f - 0.5f * u)));
            canvas.segment(bx[i0], by[i0], bx[i0 + 1], by[i0 + 1], graph.px(2.0f + 0.6f * hot), true);
        }

        // Grazing string waveform overlay (live telemetry when sounding, clean grazing preview at rest)
        for (int i = 0; i + 1 < kTelemetryWavePts; ++i) {
            const float u0 = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
            const float u1 = static_cast<float>(i + 1) / static_cast<float>(kTelemetryWavePts - 1);
            float v0 = 0.0f, v1 = 0.0f;
            if (sounding) {
                v0 = std::clamp(snap.bridgeWaveOut[static_cast<std::size_t>(i)] * 1.8f, -1.1f, 1.1f);
                v1 = std::clamp(snap.bridgeWaveOut[static_cast<std::size_t>(i + 1)] * 1.8f, -1.1f, 1.1f);
            } else {
                const float s0 = 0.48f * std::sin(6.2831853f * 2.0f * u0);
                const float s1 = 0.48f * std::sin(6.2831853f * 2.0f * u1);
                const float br0 = jawariBridgeSurfaceY(press, curve, span01, 0.0f, u0);
                const float br1 = jawariBridgeSurfaceY(press, curve, span01, 0.0f, u1);
                v0 = std::max(s0, br0 + 0.05f * (1.0f - yield) * std::max(0.0f, br0 - s0));
                v1 = std::max(s1, br1 + 0.05f * (1.0f - yield) * std::max(0.0f, br1 - s1));
            }
            const float x0 = px0 + u0 * pw;
            const float x1 = px0 + u1 * pw;
            const float y0 = std::clamp(midY - v0 * ampY, py0, py0 + ph);
            const float y1 = std::clamp(midY - v1 * ampY, py0, py0 + ph);
            const float surfY = by[static_cast<std::size_t>(u0 * static_cast<float>(kN - 1))];
            const bool grazing = (y0 >= surfY - graph.px(3.0f)) && press > 0.02f;
            canvas.setColor(
                hba::ui::colour::withAlpha(grazing ? sparkLight() : copperLight(), sounding ? 0.90f : 0.62f));
            canvas.segment(x0, y0, x1, y1, graph.px(grazing ? 1.9f : 1.4f), true);
        }
    };

    // 4 detail tapes right beneath the Bridge graph
    constexpr float kSubW = 114.0f;
    constexpr float kSubPitch = 124.5f;
    constexpr float kSubY = 214.0f;
    p.value(ParamId::jawariDrive, "BRIDGE DRIVE", kCentreX, kSubY, kSubW);
    p.value(ParamId::jawariEnvAmt, "BRIDGE ENV", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::jawariTilt, "BRIDGE TILT", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::jawariMix, "BRIDGE MIX", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);

    p.valueAt(ParamId::jawariPress, "PRESS", 0, 0);
    p.valueAt(ParamId::jawariCurve, "CURVE", 1, 0);
    p.valueAt(ParamId::jawariYield, "YIELD", 0, 1);
    p.valueAt(ParamId::jawariRecoil, "RECOIL", 1, 1);
    p.valueAt(ParamId::jawariHz, "RECOIL HZ", 0, 2);
    p.valueAt(ParamId::jawariSpan, "SPAN", 1, 2);
    p.valueAt(ParamId::jawariKeyTrack, "KEY TRACK", 0, 3);
    p.valueAt(ParamId::extInput, "EXTERNAL FEED", 1, 3);
    return page;
}

// ============================================================================
// 3. TONE & SUB PAGE (Per-Voice Bilinear Tone Filter + Phase-Locked Sub Anchor)
// ============================================================================
std::unique_ptr<Page> tonePage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "TONE  ·  SUB ANCHOR", [&ctx] { return choiceText(ctx, ParamId::toneModel); });
    Page& p = *page;
    p.setRole("Per-voice bilinear TPT tone filter and phase-locked sine sub anchor.");
    p.group("Tone");
    p.chooser(ParamId::toneModel, "TONE FILTER");
    p.tokens(ParamId::subOctave, "SUB OCTAVE", 11.5f, 14.0f);
    p.toggle(ParamId::subToBridge, "Sub Through Bridge");

    auto& g = p.display();
    p.wideOnly(g);
    g.setInsets(32.0f, 24.0f, 12.0f, 20.0f);
    {
        Graph::Handle h;
        h.name = "Tone Cutoff · Res";
        h.x = static_cast<int>(ParamId::toneCutoff);
        h.y = static_cast<int>(ParamId::toneRes);
        h.place = [&ctx](bool played) {
            const float cut =
                played ? ctx.model.playedTone()[ParamId::toneCutoff] : ctx.model.restParams()[ParamId::toneCutoff];
            const float res = played ? ctx.model.played(static_cast<int>(ParamId::toneRes))
                                     : ctx.model.restParams()[ParamId::toneRes];
            return visage::Point{freqToUnit(cut), std::clamp(res, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::toneCutoff, ctx.model.throughRoutes(ParamId::toneCutoff, unitToFreq(u.x)));
            ctx.model.set(ParamId::toneRes, ctx.model.throughRoutes(ParamId::toneRes, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::toneModel));
        k.add(ctx.model.get(ParamId::toneCutoff));
        k.add(ctx.model.get(ParamId::toneRes));
        k.add(ctx.model.get(ParamId::monoBelow));
        return k.asFloat();
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const Params played = ctx.model.playedTone();
        const float monoHz = std::clamp(played[ParamId::monoBelow], 20.0f, 300.0f);
        const auto modelName = upper(choices::toneModel[static_cast<std::size_t>(played.choice(ParamId::toneModel))]);
        char cap[112];
        std::snprintf(cap, sizeof cap, "%s  ·  %s  ·  MONO < %.0f HZ  ·  DRAG CUTOFF / RES", modelName.c_str(),
                      ctx.model.format(ParamId::toneCutoff, played[ParamId::toneCutoff]).c_str(),
                      static_cast<double>(monoHz));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX(), py0 = graph.plotY(), pw = graph.plotW(), ph = graph.plotH();
        const auto dbY = [&](float db) {
            const float u = std::clamp((db - kFloorDb) / (kCeilingDb - kFloorDb), 0.0f, 1.0f);
            return py0 + (1.0f - u) * ph;
        };
        hline(canvas, px0, dbY(0.0f), pw, graph.px(1.0f), t.inkA(0.10f));
        for (float hz : {100.0f, 1000.0f, 10000.0f})
            vline(canvas, px0 + freqToUnit(hz) * pw, py0, ph, graph.px(0.8f), t.inkA(0.05f));

        // Live 48-bin spectrum behind filter curve when playing
        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float hz0 = spectrumBinHz(static_cast<float>(b) - 0.5f);
                const float hz1 = spectrumBinHz(static_cast<float>(b) + 0.5f);
                const float x0 = px0 + freqToUnit(hz0) * pw;
                const float x1 = px0 + freqToUnit(hz1) * pw;
                const float mag = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                if (mag <= 0.01f)
                    continue;
                const float bh = mag * ph * 0.88f;
                canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.12f + 0.22f * mag));
                canvas.rectangle(x0, py0 + ph - bh, std::max(1.0f, x1 - x0 - 0.8f), bh);
            }
        }

        // LR4 Mono Below shaded low band
        const float mx = px0 + freqToUnit(monoHz) * pw;
        canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.06f));
        canvas.rectangle(px0, py0, std::max(0.0f, mx - px0), ph);
        vline(canvas, mx, py0, ph, graph.px(1.0f), hba::ui::colour::withAlpha(iceLight(), 0.45f));

        constexpr int kN = 128;
        float ox = 0.0f, oy = 0.0f;
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const float hz = unitToFreq(u);
            const float db = static_cast<float>(ctx.model.probeToneDb(played, static_cast<double>(hz)));
            const float cx = px0 + u * pw;
            const float cy = dbY(db);
            if (i > 0) {
                canvas.setColor(copperLight());
                canvas.segment(ox, oy, cx, cy, graph.px(2.0f), true);
            }
            ox = cx;
            oy = cy;
        }
    };

    p.valueAt(ParamId::toneCutoff, "CUTOFF", 0, 0);
    p.valueAt(ParamId::toneRes, "RESONANCE", 1, 0);
    p.valueAt(ParamId::toneEnvAmt, "TONE ENV", 0, 1);
    p.valueAt(ParamId::toneKeyTrack, "KEY TRACK", 1, 1);
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 0, 2);
    return page;
}

// ============================================================================
// 4. ENVELOPES & VOICING PAGE (Canonical Studio Voicing + Triple EnvGraph + GlideGraph)
// ============================================================================
std::unique_ptr<Page> envelopesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "ENVELOPES  ·  VOICING", [&ctx] { return choiceText(ctx, ParamId::voiceMode); });
    Page& p = *page;
    static constexpr std::array<const char*, 3> kEnvelopes{"Amp", kBridgeEnvelope, kModEnvelope};
    for (const char* envelope : kEnvelopes)
        p.group(envelope);
    hba::kit::voicingColumn(p, voicing());

    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& brgGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::brgAttack, ParamId::brgDecay, ParamId::brgSustain,
                                               ParamId::brgRelease, [&ctx] { return ctx.model.visuals().brgEnvPeak; });
    auto& modGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::modAttack, ParamId::modDecay, ParamId::modSustain,
                                               ParamId::modRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.group(kEnvelopes[0]);
    p.place(ampGraph, kCentreX, 28.0f, 156.0f, 114.0f);
    p.group(kEnvelopes[1]);
    p.place(brgGraph, kCentreX + 166.0f, 28.0f, 156.0f, 114.0f);
    p.group(kEnvelopes[2]);
    p.place(modGraph, kCentreX + 332.0f, 28.0f, 156.0f, 114.0f);

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 166.0f, kCentreW, 98.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    constexpr float kColumnW = 88.0f, kColumnPitch = 104.0f, kRowTop = 27.0f, kRowPitch = 50.0f;
    static constexpr std::array<std::array<ParamId, 4>, 3> kStages{{
        {ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain, ParamId::ampRelease},
        {ParamId::brgAttack, ParamId::brgDecay, ParamId::brgSustain, ParamId::brgRelease},
        {ParamId::modAttack, ParamId::modDecay, ParamId::modSustain, ParamId::modRelease},
    }};
    static constexpr std::array<const char*, 4> kStageNames{"ATTACK", "DECAY", "SUSTAIN", "RELEASE"};
    const auto columnX = [](int column) { return hba::kit::kRightX + static_cast<float>(column) * kColumnPitch; };
    const auto rowY = [](int row) { return kRowTop + static_cast<float>(row) * kRowPitch; };
    for (int column = 0; column < 3; ++column) {
        p.group(kEnvelopes[static_cast<std::size_t>(column)]);
        for (int row = 0; row < 4; ++row)
            p.value(kStages[static_cast<std::size_t>(column)][static_cast<std::size_t>(row)],
                    kStageNames[static_cast<std::size_t>(row)], columnX(column), rowY(row), kColumnW);
    }
    p.group(kEnvelopes[0]);
    p.value(ParamId::velToAmp, "VELOCITY", columnX(0), rowY(4), kColumnW);
    p.group(kEnvelopes[1]);
    p.value(ParamId::velToBridge, "VELOCITY", columnX(1), rowY(4), kColumnW);

    p.onDraw = [&p, &ctx, columnX](visage::Canvas& canvas) {
        if (ctx.narrow)
            return;
        static constexpr std::array<const char*, 3> kGraphs{"AMP ENVELOPE", "BRIDGE ENVELOPE", "MOD ENVELOPE"};
        static constexpr std::array<const char*, 3> kColumns{"AMP", "BRIDGE", "MOD"};
        const std::array<unsigned, 3> tints{0u, copperLight(), iceLight()};
        for (std::size_t i = 0; i < 3; ++i) {
            const float graphX = p.px(kCentreX + 166.0f * static_cast<float>(i));
            const float columnLeft = p.px(columnX(static_cast<int>(i))), top = p.px(12.0f);
            if (i == 0) {
                caps(canvas, ctx, kGraphs[i], graphX, top, p.px(11.0f), 0.58f, 8.2f);
                caps(canvas, ctx, kColumns[i], columnLeft, top, p.px(11.0f), 0.58f, 8.2f);
            } else {
                caps(canvas, ctx, kGraphs[i], graphX, top, p.px(11.0f), 0.58f, 8.2f, visage::Font::kLeft, 0.0f,
                     tints[i]);
                caps(canvas, ctx, kColumns[i], columnLeft, top, p.px(11.0f), 0.58f, 8.2f, visage::Font::kLeft, 0.0f,
                     tints[i]);
            }
        }
    };
    return page;
}

// ============================================================================
// 5. SPACE & OUTPUT PAGE (LR4 Sub-Mono, Ensemble, Hadamard Echo, Output Limiter)
// ============================================================================
std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  ·  OUTPUT", [&ctx] {
        const float echo = ctx.model.get(ParamId::echoMix);
        if (echo > 0.005f)
            return std::string("Echo ") + ctx.model.format(ParamId::echoMix, echo);
        const float ens = ctx.model.get(ParamId::chorusMix);
        if (ens > 0.005f)
            return std::string("Ensemble ") + ctx.model.format(ParamId::chorusMix, ens);
        return std::string("Dry");
    });
    Page& p = *page;
    p.setRole("LR4 sub-mono crossover, three-phase ensemble, 8-tap Hadamard echo, and protective ceiling.");
    for (const char* part : {"Echo", "Ensemble", "Output"})
        p.group(part);
    p.group("Echo");
    p.toggle(ParamId::echoSync, "Sync Echo to Tempo");
    auto& divChooser = p.chooser(ParamId::echoDiv, "ECHO DIVISION");
    divChooser.setRelevant([&ctx] { return flagOf(ctx, ParamId::echoSync); });
    p.group("Output");
    p.toggle(ParamId::limit, "Output Ceiling Limiter");
    p.toggle(ParamId::touchPlay, "Stage Touch Play");

    auto echo = std::make_shared<EchoDisplay>();
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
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
            return visage::Point{std::clamp(tm * 0.001f / kEchoFreeSpanSec, 0.0f, 1.0f),
                                 std::clamp(fb / kEchoFeedbackTop, 0.0f, 1.0f)};
        };
        eh.pick = [&ctx](visage::Point u) {
            const auto& time = spec(ParamId::echoTime);
            ctx.model.set(ParamId::echoTime,
                          ctx.model.throughRoutes(ParamId::echoTime,
                                                  std::clamp(u.x * kEchoFreeSpanSec * 1000.0f, time.min, time.max)));
            ctx.model.set(
                ParamId::echoFeedback,
                ctx.model.throughRoutes(ParamId::echoFeedback, std::clamp(u.y, 0.0f, 1.0f) * kEchoFeedbackTop));
        };
        g.addHandle(std::move(eh));
    }
    g.watch = [&ctx, echo] {
        const Params played = ctx.model.playedParams();
        const bool refreshed = echo->update(played, ctx.model.tempo());
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::echoSync));
        k.add(ctx.model.get(ParamId::echoDiv));
        k.add(ctx.model.get(ParamId::echoTime));
        k.add(ctx.model.get(ParamId::echoFeedback));
        k.add(ctx.model.get(ParamId::echoDiffusion));
        k.add(ctx.model.get(ParamId::echoDamp));
        k.add(ctx.model.get(ParamId::echoMix));
        k.add(ctx.model.get(ParamId::monoBelow));
        if (refreshed || echo->picture)
            k.add(static_cast<float>(reinterpret_cast<std::uintptr_t>(echo->picture.get()) & 0xFFFFu));
        return k.asFloat();
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, echo](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const Params played = ctx.model.playedParams();
        const double bpm = ctx.model.tempo();
        const bool synced = played.on(ParamId::echoSync);
        const float eMix = std::clamp(played[ParamId::echoMix], 0.0f, 1.0f);
        const auto [beats, spanSec] = echoAxis(played, bpm);

        char cap[112];
        if (snap.active && snap.limiterGrDb < -0.1f) {
            std::snprintf(cap, sizeof cap, "HADAMARD CRYSTAL ECHO  ·  MONO < %.0f HZ  ·  LIM %.1f DB",
                          static_cast<double>(played[ParamId::monoBelow]), static_cast<double>(snap.limiterGrDb));
        } else {
            std::snprintf(cap, sizeof cap, "HADAMARD CRYSTAL ECHO  ·  MONO < %.0f HZ",
                          static_cast<double>(played[ParamId::monoBelow]));
        }
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX(), py0 = graph.plotY(), pw = graph.plotW(), ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;
        const float half = ph * 0.5f;

        const float lines = synced ? static_cast<float>(beats) : kEchoFreeSpanSec / 0.5f;
        for (int i = 0; static_cast<float>(i) < lines + 0.01f; ++i) {
            const float x = px0 + pw * static_cast<float>(i) / lines;
            const bool bar = synced && i % 4 == 0;
            vline(canvas, x, py0, ph, graph.px(0.85f), t.inkA(i == 0 || bar ? 0.10f : 0.05f));
        }
        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.12f));
        caps(canvas, ctx, "L", px0 + graph.px(4.0f), py0 + graph.px(3.0f), graph.px(9.0f), 0.62f, 7.4f,
             visage::Font::kLeft, graph.px(12.0f), copperLight());
        caps(canvas, ctx, "R", px0 + graph.px(4.0f), py0 + ph - graph.px(12.0f), graph.px(9.0f), 0.62f, 7.4f,
             visage::Font::kLeft, graph.px(12.0f), iceLight());

        if (eMix > 0.0f && echo->picture && echo->picture->seconds == spanSec) {
            const float mixDb = 20.0f * std::log10(eMix);
            const float colW = pw / static_cast<float>(EchoPicture::kColumns);
            const auto bars = [&](const std::array<float, EchoPicture::kColumns>& db, unsigned colour, float dir) {
                for (int c = 0; c < EchoPicture::kColumns; ++c) {
                    const float level = (db[static_cast<std::size_t>(c)] + mixDb - kEchoFloorDb) / -kEchoFloorDb;
                    if (level <= 0.0f)
                        continue;
                    const float bh = std::min(level, 1.0f) * half;
                    canvas.setColor(hba::ui::colour::withAlpha(colour, 0.35f + 0.60f * std::min(level, 1.0f)));
                    canvas.rectangle(px0 + static_cast<float>(c) * colW, dir < 0.0f ? midY - bh : midY,
                                     std::max(1.0f, colW - graph.px(0.5f)), bh);
                }
            };
            bars(echo->picture->leftDb, copperLight(), -1.0f);
            bars(echo->picture->rightDb, iceLight(), +1.0f);
        }
    };

    constexpr float kSubW = 91.0f;
    constexpr float kSubPitch = 99.2f;
    constexpr float kSubY = 214.0f;
    p.group("Ensemble");
    p.value(ParamId::chorusRate, "ENS RATE", kCentreX, kSubY, kSubW);
    p.group("Echo");
    p.value(ParamId::echoDiffusion, "DIFFUSE", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::echoDamp, "DAMP", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.group("Output");
    p.value(ParamId::monoBelow, "MONO <", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::ceiling, "CEILING", kCentreX + 4.0f * kSubPitch, kSubY, kSubW).setRelevant([&ctx] {
        return flagOf(ctx, ParamId::limit);
    });

    p.group("Ensemble");
    p.valueAt(ParamId::chorusMix, "ENSEMBLE", 0, 0);
    p.valueAt(ParamId::chorusDepth, "ENS DEPTH", 1, 0);
    p.group("Echo");
    p.valueAt(ParamId::echoMix, "ECHO MIX", 0, 1);
    auto& echoTimeTape = p.valueAt(ParamId::echoTime, "ECHO TIME", 1, 1);
    echoTimeTape.setRelevant([&ctx] { return !flagOf(ctx, ParamId::echoSync); });
    p.valueAt(ParamId::echoFeedback, "ECHO FB", 0, 2);
    p.group("Output");
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 2);
    return page;
}

// ============================================================================
// 6. SHARED MOTION MODULATOR & MATRIX PAGES
// ============================================================================
void motionTabs(Context& ctx, hba::kit::Page& page) {
    page.setTabs(
        {"M1", "M2", "M3", "M4", "MATRIX"}, [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); });
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  ·  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
    Page& p = *page;
    motionTabs(ctx, p);
    for (const char* part : {"Time", "Shape", "Mode"})
        p.group(part);
    p.toggle(field(ModField::on), "On");
    p.group("Shape");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.group("Mode");
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (kLeftW - 16.0f) * 0.5f;
        const float y = p.rowAfter(p.px(22.0f));
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };
    p.narrowRow({&follow, &ratio}, 22.0f);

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

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(orbitPage(ctx));
        addPage(bridgePage(ctx));
        addPage(tonePage(ctx));
        addPage(envelopesPage(ctx));
        addPage(spacePage(ctx));
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
        addPage(hba::kit::makeMatrixPage(ctx, static_cast<int>(ParamId::motion),
                                         [&ctx](hba::kit::Page& page) { motionTabs(ctx, page); }));
        addPage(hba::kit::makeResponsesPage(ctx));
        addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        if (!context_.narrow)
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

} // namespace aps::ui
