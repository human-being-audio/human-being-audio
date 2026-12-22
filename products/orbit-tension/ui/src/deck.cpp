// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Orbit Tension's deck: 7 station pages in the studio's three-column grammar (choices left, engine-exact interactive
// Graph display in the centre, compact values right), plus Motion 1-4, 32-slot Matrix (with via), Responses, Library.
#include "panels.h"
#include "pictures.h"

#include <hba/dsp/nonlinear_mod.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace co::ui {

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

// Parameterised Node A..D editor page: draws the exact mathematical picture of the selected hardware-derived
// engine and dynamically renames its 4 primary tapes to match the active engine's controls.
std::unique_ptr<Page> nodePage(Context& ctx, int node) {
    static constexpr std::array<const char*, kNodeCount> kTitles{"A", "B", "C", "D"};
    const auto pEng = nodeParam(node, NodeField::engine);
    const auto pRate = nodeParam(node, NodeField::rate);
    const auto pDepth = nodeParam(node, NodeField::depth);
    const auto pSpread = nodeParam(node, NodeField::spread);
    const auto pFb = nodeParam(node, NodeField::feedback);
    const auto pLevel = nodeParam(node, NodeField::level);

    auto page = std::make_unique<Page>(ctx, std::string("NODE  \xc2\xb7  ") + kTitles[static_cast<std::size_t>(node)],
                                       [&ctx, pEng] { return choiceText(ctx, pEng); });
    Page& p = *page;
    p.setRole("Eight hardware-derived modulation, resonance, and spatial engines per node.");
    p.tokens(pEng, "ENGINE", 10.6f, 9.0f);

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);

    // 2D direct-manipulation handle controlling Rate (X) x Depth (Y).
    {
        auto h = hba::kit::handle(ctx.model, "Node Shape", pRate, pDepth);
        h.follow = true;
        h.place = [&ctx, pRate, pDepth](bool played) {
            const float rx = played ? ctx.model.played(static_cast<int>(pRate)) : ctx.model.restParams()[pRate];
            const float dy = played ? ctx.model.played(static_cast<int>(pDepth)) : ctx.model.restParams()[pDepth];
            return visage::Point{std::clamp(rx, 0.0f, 1.0f), std::clamp(dy, 0.0f, 1.0f)};
        };
        h.pick = [&ctx, pRate, pDepth](visage::Point u) {
            ctx.model.set(pRate, ctx.model.throughRoutes(pRate, u.x));
            ctx.model.set(pDepth, ctx.model.throughRoutes(pDepth, u.y));
        };
        g.addHandle(std::move(h));
    }

    auto& rateTape = p.valueAt(pRate, "RATE", 0, 0);
    auto& depthTape = p.valueAt(pDepth, "DEPTH", 1, 0);
    auto& spreadTape = p.valueAt(pSpread, "SPREAD", 0, 1);
    auto& fbTape = p.valueAt(pFb, "FEEDBACK", 1, 1);
    p.valueAt(pLevel, "LEVEL", 0, 2);

    const auto trace = std::make_shared<Trace>();
    const auto syncLabels = [&ctx, pEng, &rateTape, &depthTape, &spreadTape, &fbTape] {
        const auto eng = static_cast<NodeEngine>(choiceOf(ctx, pEng));
        const auto& lbl = nodeControlLabels(eng);
        rateTape.setLabel(std::string(lbl.rate));
        depthTape.setLabel(std::string(lbl.depth));
        spreadTape.setLabel(std::string(lbl.spread));
        fbTape.setLabel(std::string(lbl.feedback));
    };
    syncLabels();

    g.watch = [&ctx, node, pEng, pRate, pDepth, pSpread, pFb, pLevel, syncLabels] {
        syncLabels();
        const auto& e = ctx.model.visuals().engine;
        const auto un = static_cast<std::size_t>(node);
        Key k;
        k(ctx.model.wiredKey())(ctx.model.get(pEng))(ctx.model.get(pRate))(ctx.model.get(pDepth))(
            ctx.model.get(pSpread))(ctx.model.get(pFb))(ctx.model.get(pLevel))(ctx.model.get(ParamId::morph))(
            ctx.model.get(ParamId::swirl))(ctx.model.get(ParamId::tempoSync));
        if (flagOf(ctx, ParamId::tempoSync))
            k(std::round(e.bpm * 10.0f));
        if (ctx.model.sounding())
            k(std::round(e.nodePhase[un] * 60.0f))(std::round(e.nodeStateX[un] * 60.0f))(
                std::round(e.nodeStateY[un] * 60.0f));
        return k.asFloat();
    };

    g.onPaint = [&ctx, node, pEng, pRate, pDepth, pSpread, pFb, trace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto un = static_cast<std::size_t>(node);
        const auto engType = static_cast<NodeEngine>(choiceOf(ctx, pEng));
        const double sr = ctx.model.sampleRate();
        const Params live = ctx.model.playedParams();
        const auto& tel = ctx.model.visuals().engine;
        const bool sounding = ctx.model.sounding();

        const double rate = static_cast<double>(live[pRate]);
        const double depth = static_cast<double>(live[pDepth]);
        const double spread = static_cast<double>(live[pSpread]);
        const double fb = static_cast<double>(live[pFb]);
        const double morph =
            sounding ? static_cast<double>(tel.effectiveMorph) : static_cast<double>(live[ParamId::morph]);
        const double swirl =
            sounding ? static_cast<double>(tel.effectiveSwirl) : static_cast<double>(live[ParamId::swirl]);
        const bool tempoSync = flagOf(ctx, ParamId::tempoSync);
        const double bpm = tel.bpm > 10.0f ? static_cast<double>(tel.bpm) : 135.0;
        const unsigned col = nodeColour(node);

        if (engType == NodeEngine::phaserDdl) {
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{kFloorDb, kCeilingDb}, toneDbLines());
            const auto law = PhaserDdlLaw::make(rate, depth, spread, fb, morph, swirl, tempoSync, bpm);
            char cap[112];
            std::snprintf(cap, sizeof cap, "PHASER-DDL  \xc2\xb7  %d STAGES  \xc2\xb7  %.0f / %.0f MS%s", law.stages,
                          law.delayLeftMs, law.delayRightMs, tempoSync ? "  \xc2\xb7  SYNC" : "");
            hba::kit::drawCaption(canvas, graph, cap);
            const double lfoVal = sounding ? static_cast<double>(tel.nodeStateX[un]) : 0.0;
            const auto coefs = law.phaserCoefs(lfoVal, sr);
            CurvePts pts{};
            for (int i = 0; i < kCurvePoints; ++i)
                pts[static_cast<std::size_t>(i)] = static_cast<float>(
                    std::clamp(hba::dsp::PhaserBank12::magnitudeDb(static_cast<double>(gridHz(i)), coefs, sr),
                               static_cast<double>(kFloorDb), static_cast<double>(kCeilingDb)));
            trace->setTint(col);
            trace->set(pts, kFloorDb, kCeilingDb);
            trace->draw(canvas, graph, Look::light, dbUnit(0.0f), 0.94f);
        } else if (engType == NodeEngine::cavity) {
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{kFloorDb, kCeilingDb}, toneDbLines());
            const auto law = CavityLaw::make(rate, depth, spread, fb, morph, swirl);
            const auto coefs = law.coefsL(sr);
            char cap[96];
            std::snprintf(cap, sizeof cap, "TUNABLE CAVITY  \xc2\xb7  %.0f / %.0f / %.0f HZ", coefs.lowHz, coefs.midHz,
                          coefs.highHz);
            hba::kit::drawCaption(canvas, graph, cap);
            CurvePts pts{};
            for (int i = 0; i < kCurvePoints; ++i)
                pts[static_cast<std::size_t>(i)] = static_cast<float>(
                    std::clamp(hba::dsp::TunableCavity3Band::magnitudeDb(static_cast<double>(gridHz(i)), coefs, sr),
                               static_cast<double>(kFloorDb), static_cast<double>(kCeilingDb)));
            trace->setTint(col);
            trace->set(pts, kFloorDb, kCeilingDb);
            trace->draw(canvas, graph, Look::light, dbUnit(0.0f), 0.94f);
        } else if (engType == NodeEngine::doppler) {
            const Axis ax{-1.0f, 1.0f};
            const std::vector<hba::kit::GridLine> lines{{-1.0f, "L", false}, {0.0f, "0", true}, {1.0f, "R", false}};
            hba::kit::drawGrid(canvas, graph, ax, lines, ax,
                               {{-1.0f, "FAR", false}, {0.0f, "0", true}, {1.0f, "NEAR", false}});
            const auto law = DopplerLaw::make(rate, depth, spread, fb, morph, swirl, tempoSync, bpm);
            char cap[112];
            const char* mode = law.stepHold ? "S/H 3D STEP" : (fb > 0.10 ? "HORN + ROTOR" : "3D ORBIT");
            std::snprintf(cap, sizeof cap, "DOPPLER %s  \xc2\xb7  %.2f HZ  \xc2\xb7  %.1f\xe2\x80\x93%.1f M", mode,
                          law.orbitHz, law.minDistM, law.maxDistM);
            hba::kit::drawCaption(canvas, graph, cap);

            // Draw exact binaural orbital path from DopplerOrbit3D::orbitGeometry.
            constexpr int kSteps = 64;
            visage::Path orbit;
            for (int i = 0; i <= kSteps; ++i) {
                const double th = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kSteps);
                double dL = 0.0, dR = 0.0, nx = 0.0, ny = 0.0;
                hba::dsp::DopplerOrbit3D::orbitGeometry(th, law.minDistM, law.maxDistM, law.stereoWidth, dL, dR, nx,
                                                        ny);
                const float pxX = graph.toX(static_cast<float>(0.5 + 0.42 * nx));
                const float pxY = graph.toY(static_cast<float>(0.5 + 0.42 * ny));
                if (i == 0)
                    orbit.moveTo(pxX, pxY);
                else
                    orbit.lineTo(pxX, pxY);
            }
            orbit.close();
            canvas.setColor(hba::ui::colour::withAlpha(orbitColour(), 0.72f));
            canvas.stroke(orbit, 0.0f, 0.0f, graph.width(), graph.height(), std::max(1.0f, graph.px(1.6f)),
                          visage::Path::Join::Round, visage::Path::EndCap::Round);

            // Listener binaural ear pair at centre.
            const float lx = graph.toX(0.47f), rx = graph.toX(0.53f), ly = graph.toY(0.50f);
            const float earR = graph.px(3.0f);
            canvas.setColor(t.inkA(0.70f));
            canvas.circle(lx - earR, ly - earR, earR * 2.0f);
            canvas.circle(rx - earR, ly - earR, earR * 2.0f);

            // Live orbiting sound source marker.
            const float sx = graph.toX(0.5f + 0.42f * (sounding ? tel.nodeStateX[un] : 0.0f));
            const float sy = graph.toY(0.5f + 0.42f * (sounding ? tel.nodeStateY[un] : 1.0f));
            const float srcR = graph.px(6.5f);
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.30f));
            canvas.circle(sx - srcR * 2.0f, sy - srcR * 2.0f, srcR * 4.0f);
            canvas.setColor(col);
            canvas.circle(sx - srcR, sy - srcR, srcR * 2.0f);
        } else if (engType == NodeEngine::vanDerPol) {
            const Axis ax{-1.0f, 1.0f};
            hba::kit::drawGrid(canvas, graph, ax, {{-1.0f, "-X", false}, {0.0f, "0", true}, {1.0f, "+X", false}}, ax,
                               {{-1.0f, "-Y", false}, {0.0f, "0", true}, {1.0f, "+Y", false}});
            const auto law = VanDerPolLaw::make(rate, depth, spread, fb, morph, swirl);
            char cap[96];
            std::snprintf(cap, sizeof cap, "VAN DER POL  \xc2\xb7  %.0f HZ  \xc2\xb7  \xce\xbc %.2f", law.freqHzL,
                          law.mu);
            hba::kit::drawCaption(canvas, graph, cap);

            // Draw the relaxation limit-cycle phase-space orbit (distorts cubically with mu).
            constexpr int kSteps = 72;
            visage::Path cycle;
            const double amp =
                std::clamp(0.32 + 0.48 * std::sqrt(std::max(0.05, law.mu / std::max(law.beta, 0.4))), 0.25, 0.84);
            for (int i = 0; i <= kSteps; ++i) {
                const double th = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kSteps);
                const double x = amp * std::cos(th);
                const double y = amp * (std::sin(th) + 0.22 * law.mu * (1.0 - x * x) * std::sin(th) * std::cos(th));
                const float pxX = graph.toX(static_cast<float>(0.5 + 0.44 * std::clamp(x, -1.0, 1.0)));
                const float pxY = graph.toY(static_cast<float>(0.5 + 0.44 * std::clamp(y, -1.0, 1.0)));
                if (i == 0)
                    cycle.moveTo(pxX, pxY);
                else
                    cycle.lineTo(pxX, pxY);
            }
            cycle.close();
            canvas.setColor(hba::ui::colour::withAlpha(spiralColour(), 0.85f));
            canvas.stroke(cycle, 0.0f, 0.0f, graph.width(), graph.height(), std::max(1.0f, graph.px(1.8f)),
                          visage::Path::Join::Round, visage::Path::EndCap::Round);

            if (sounding) {
                const float pxX = graph.toX(0.5f + 0.44f * tel.nodeStateX[un]);
                const float pxY = graph.toY(0.5f + 0.44f * tel.nodeStateY[un]);
                const float r = graph.px(5.5f);
                canvas.setColor(t.ink);
                canvas.circle(pxX - r, pxY - r, r * 2.0f);
            }
        } else if (engType == NodeEngine::octaChorus) {
            const Axis uAx{0.0f, 1.0f};
            hba::kit::drawGrid(canvas, graph, uAx, {{0.0f, "V1", true}, {0.5f, "V4/V5", false}, {1.0f, "V8", true}},
                               Axis{-1.0f, 1.0f}, {{-1.0f, "-D", false}, {0.0f, "0", true}, {1.0f, "+D", false}});
            hba::kit::drawCaption(canvas, graph, "OCTA-SYMPHONIC  \xc2\xb7  8 QUADRATURE VOICES");
            const float phBase = sounding ? tel.nodePhase[un] : 0.0f;
            const float yMid = graph.toY(0.5f);
            for (int v = 0; v < 8; ++v) {
                const float ux = (static_cast<float>(v) + 0.5f) / 8.0f;
                const float x = graph.toX(ux);
                const float mod =
                    std::sin(2.0f * std::numbers::pi_v<float> * (phBase + static_cast<float>(v) * 0.125f));
                const float amp = static_cast<float>(0.12 + 0.36 * depth) * mod;
                const float y = graph.toY(0.5f + amp);
                const unsigned vCol = v < 4 ? col : orbitColour();
                const float bw = graph.px(12.0f);
                canvas.setColor(hba::ui::colour::withAlpha(vCol, 0.72f));
                canvas.roundedRectangle(x - bw * 0.5f, std::min(y, yMid), bw, std::max(2.0f, std::abs(y - yMid)),
                                        graph.px(3.0f));
            }
        } else if (engType == NodeEngine::vortex) {
            const Axis uAx{0.0f, 1.0f};
            hba::kit::drawGrid(canvas, graph, uAx, {{0.0f, "0%", true}, {0.5f, "50%", false}, {1.0f, "100%", true}},
                               uAx, {{0.0f, "0", true}, {0.5f, "50%", false}, {1.0f, "100%", true}});
            const double baseMs = vortexBaseMs(rate, morph, tempoSync, bpm);
            char cap[112];
            std::snprintf(cap, sizeof cap, "VORTEX %s  \xc2\xb7  %.0f MS%s", baseMs < 48.0 ? "RESONATOR" : "ECHOES",
                          baseMs, fb < -0.15 ? "  \xc2\xb7  REVERSE TAPS" : (tempoSync ? "  \xc2\xb7  SYNC" : ""));
            hba::kit::drawCaption(canvas, graph, cap);
            const auto ratios = vortexTapRatios(spread, morph);
            const float yZero = graph.toY(0.0f);
            for (std::size_t i = 0; i < 6u; ++i) {
                const float x = graph.toX(static_cast<float>(ratios[i]));
                const float h = static_cast<float>(0.35 + 0.55 * depth * (1.0 - 0.10 * static_cast<double>(i)));
                const float yTop = graph.toY(h);
                const unsigned c = (i & 1u) == 0u ? col : spiralColour();
                canvas.setColor(hba::ui::colour::withAlpha(c, 0.78f));
                canvas.segment(x, yZero, x, yTop, graph.px(4.0f), true);
                const float dotR = graph.px(4.5f);
                canvas.circle(x - dotR, yTop - dotR, dotR * 2.0f);
            }
        } else if (engType == NodeEngine::microPitch) {
            const Axis stAx{-12.0f, 12.0f};
            hba::kit::drawGrid(canvas, graph, stAx,
                               {{-12.0f, "-12", false},
                                {-7.0f, "-7", false},
                                {0.0f, "0 st", true},
                                {7.0f, "+7", false},
                                {12.0f, "+12", false}},
                               Axis{0.0f, 1.0f}, {{0.0f, "0", true}, {0.5f, "50%", false}, {1.0f, "100%", true}});
            const auto semisLR = microPitchStereoSemitones(rate, depth, fb, morph);
            char cap[112];
            std::snprintf(cap, sizeof cap, "MICRO-PITCH SPIRAL  \xc2\xb7  %+.1f / %+.1f ST", semisLR[0], semisLR[1]);
            hba::kit::drawCaption(canvas, graph, cap);
            const float yZero = graph.toY(0.0f);
            const float x0 = graph.toX(0.5f);
            canvas.setColor(t.inkA(0.32f));
            canvas.segment(x0, yZero, x0, graph.toY(0.75f), graph.px(2.0f), true);
            for (int echo = 1; echo <= 3; ++echo) {
                const float stL = static_cast<float>(semisLR[0]) * static_cast<float>(echo);
                const float stR = static_cast<float>(semisLR[1]) * static_cast<float>(echo);
                const float amp =
                    static_cast<float>((0.38 + 0.55 * depth) * std::pow(std::max(0.22, std::abs(fb)), echo - 1));
                const float xL = graph.toX(std::clamp(0.5f + stL / 24.0f, 0.02f, 0.98f));
                const float xR = graph.toX(std::clamp(0.5f + stR / 24.0f, 0.02f, 0.98f));
                const float y = graph.toY(std::clamp(amp, 0.05f, 0.96f));
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.85f / static_cast<float>(echo)));
                canvas.segment(xL, yZero, xL, y, graph.px(4.0f), true);
                canvas.setColor(hba::ui::colour::withAlpha(orbitColour(), 0.85f / static_cast<float>(echo)));
                canvas.segment(xR, yZero, xR, y, graph.px(4.0f), true);
            }
        } else {
            const Axis uAx{0.0f, 1.0f};
            hba::kit::drawGrid(canvas, graph, uAx, {{0.0f, "0%", true}, {0.5f, "50%", false}, {1.0f, "100%", true}},
                               Axis{0.0f, 1.08f}, {{0.0f, "0", true}, {0.5f, "50%", false}, {1.0f, "100%", true}});
            const double contour = std::clamp(fb * 0.85 + (morph - 0.35) * 0.75, -1.0, 1.0);
            hba::kit::drawCaption(canvas, graph,
                                  contour > 0.2 ? "NON-LIN HALO  \xc2\xb7  REVERSE SUCTION"
                                                : (contour < -0.2 ? "NON-LIN HALO  \xc2\xb7  GATED SLAM"
                                                                  : "NON-LIN HALO  \xc2\xb7  VELVET CLOUD"));
            CurvePts pts{};
            for (int i = 0; i < kCurvePoints; ++i) {
                const double u = static_cast<double>(i) / static_cast<double>(kCurvePoints - 1);
                pts[static_cast<std::size_t>(i)] = static_cast<float>(haloContourEnvelope(u, contour));
            }
            trace->setTint(col);
            trace->set(pts, 0.0f, 1.08f);
            trace->draw(canvas, graph, Look::light, 0.0f, 0.92f);
        }
    };

    return page;
}

std::unique_ptr<Page> routingPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "ROUTING  \xc2\xb7  CROSS-FEEDBACK BUS", [&ctx] {
        return choiceText(ctx, ParamId::topology) + (flagOf(ctx, ParamId::freeze) ? "  Frozen" : "");
    });
    Page& p = *page;
    p.setRole("Four DP/4 bus topologies, bipolar cross-feedback loops, and spring physics.");
    p.tokens(ParamId::topology, "TOPOLOGY", 10.8f, 10.0f);
    p.toggle(ParamId::springMode, "Spring Orb return");
    p.toggle(ParamId::tempoSync, "Tempo Sync delays & orbits");
    p.toggle(ParamId::freeze, "Freeze space recirculation");

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Cross Feedback", ParamId::fbBtoA, ParamId::fbSpiral);
        h.follow = true;
        h.place = [&ctx](bool played) {
            const float x =
                played ? ctx.model.played(static_cast<int>(ParamId::fbBtoA)) : ctx.model.restParams()[ParamId::fbBtoA];
            const float y = played ? ctx.model.played(static_cast<int>(ParamId::fbSpiral))
                                   : ctx.model.restParams()[ParamId::fbSpiral];
            return visage::Point{std::clamp(0.5f + 0.45f * x, 0.05f, 0.95f),
                                 std::clamp(0.5f + 0.45f * y, 0.05f, 0.95f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double b2a = std::clamp((static_cast<double>(u.x) - 0.5) / 0.45, -1.0, 1.0);
            const double sp = std::clamp((static_cast<double>(u.y) - 0.5) / 0.45, -1.0, 1.0);
            ctx.model.set(ParamId::fbBtoA, ctx.model.throughRoutes(ParamId::fbBtoA, b2a));
            ctx.model.set(ParamId::fbSpiral, ctx.model.throughRoutes(ParamId::fbSpiral, sp));
        };
        g.addHandle(std::move(h));
    }

    const auto trace = std::make_shared<Trace>();
    g.watch = [&ctx, pictured] {
        Key k;
        k(ctx.model.wiredKey())(pictured->key())(ctx.model.get(ParamId::fbBtoA))(ctx.model.get(ParamId::fbDtoC))(
            ctx.model.get(ParamId::fbSpiral));
        if (ctx.model.sounding())
            k(std::round(ctx.model.visuals().engine.tankGain * 100.0f));
        return k.asFloat();
    };
    g.onPaint = [&ctx, pictured, trace](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const Axis ax{-2.0f, 2.0f};
        hba::kit::drawGrid(canvas, graph, ax, {{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "+1", false}}, ax,
                           {{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "+1", false}});
        char cap[96];
        const float tankPct = ctx.model.visuals().engine.tankGain * 100.0f;
        std::snprintf(cap, sizeof cap, "ESP BUS SATURATOR  \xc2\xb7  TANK HEADROOM %.0f%%", tankPct);
        hba::kit::drawCaption(canvas, graph, cap);
        trace->setTint(spiralColour());
        trace->set(now.satTransfer, -2.0f, 2.0f);
        trace->draw(canvas, graph, Look::light, 0.5f, 0.94f);
    };

    p.valueAt(ParamId::morph, "MORPH", 0, 0);
    p.valueAt(ParamId::swirl, "SWIRL", 1, 0);
    p.valueAt(ParamId::fbBtoA, "B TO A", 0, 1);
    p.valueAt(ParamId::fbDtoC, "D TO C", 1, 1);
    p.valueAt(ParamId::fbSpiral, "SPIRAL", 0, 2);
    p.valueAt(ParamId::envToMorph, "ENV->MORPH", 1, 2);
    p.valueAt(ParamId::drive, "BUS DRIVE", 0, 3);
    p.valueAt(ParamId::springTime, "SPRING TIME", 1, 3);
    return page;
}

std::unique_ptr<Page> tonePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "TONE  \xc2\xb7  SUB SHIELD + FILTER",
                                       [&ctx] { return choiceText(ctx, ParamId::filterModel); });
    Page& p = *page;
    p.setRole("LR4 mono sub shield, 23 studio filter models, 1 kHz tilt, and stereo width.");
    p.toggle(ParamId::subLock, "Mono Sub Shield (LR4)");
    auto& filterChooser = p.own<hba::kit::Chooser>(ctx, ParamId::filterModel, "FILTER MODEL");
    p.onLayout = [&p, &filterChooser] {
        filterChooser.setBounds(p.px(kLeftX), p.leftBottom() + p.px(6.0f), p.px(hba::kit::kLeftW), p.px(24.0f));
    };

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    const auto filterOn = [&ctx] {
        return static_cast<hba::dsp::FilterModel>(choiceOf(ctx, ParamId::filterModel)) != hba::dsp::FilterModel::thru;
    };
    {
        auto hSub = hba::kit::handle(ctx.model, "Mono Below", static_cast<int>(ParamId::subShieldHz), -1);
        hSub.follow = true;
        hSub.shown = [&ctx] { return flagOf(ctx, ParamId::subLock); };
        hSub.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.subShieldHz)), dbUnit(-6.0f)};
        };
        hSub.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 20.0, 300.0);
            ctx.model.set(ParamId::subShieldHz, ctx.model.throughRoutes(ParamId::subShieldHz, hz));
        };
        g.addHandle(std::move(hSub));

        auto hFlt = hba::kit::handle(ctx.model, "Post Filter", ParamId::filterCutoff, ParamId::filterRes);
        hFlt.follow = true;
        hFlt.shown = filterOn;
        hFlt.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.filterCutoff)),
                                 0.05f + 0.9f * static_cast<float>(now.filterRes)};
        };
        hFlt.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::filterCutoff, ctx.model.throughRoutes(ParamId::filterCutoff, kFreqAxis.value(u.x)));
            const double res = std::clamp((static_cast<double>(u.y) - 0.05) / 0.9, 0.0, 1.0);
            ctx.model.set(ParamId::filterRes, ctx.model.throughRoutes(ParamId::filterRes, res));
        };
        g.addHandle(std::move(hFlt));
    }

    const auto traces = std::make_shared<std::array<Trace, 2>>();
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, toneDbLines());
        hba::kit::drawCaption(canvas, graph, "COMPOSITE RESPONSE  \xc2\xb7  POST FILTER + 1 KHZ TILT");
        if (now.subLock) {
            (*traces)[0].setTint(orbitColour());
            (*traces)[0].set(now.subShieldLpDb, kFloorDb, kCeilingDb);
            (*traces)[0].draw(canvas, graph, Look::ghost, dbUnit(kFloorDb), 0.65f);
            const float xSub = graph.toX(kFreqAxis.unit(static_cast<float>(now.subShieldHz)));
            vline(canvas, xSub, graph.plotY(), graph.plotH(), 1.0f, hba::ui::colour::withAlpha(orbitColour(), 0.45f));
        }
        (*traces)[1].setTint(morphColour());
        (*traces)[1].set(now.postToneDb, kFloorDb, kCeilingDb);
        (*traces)[1].draw(canvas, graph, Look::light, dbUnit(0.0f), 0.95f);
    };

    p.valueAt(ParamId::subShieldHz, "MONO BELOW", 0, 0).setRelevant([&ctx] { return flagOf(ctx, ParamId::subLock); });
    p.valueAt(ParamId::filterCutoff, "CUTOFF", 1, 0).setRelevant(filterOn);
    p.valueAt(ParamId::filterRes, "RESONANCE", 0, 1).setRelevant(filterOn);
    auto& shapeTape = p.valueAt(ParamId::filterShape, "SHAPE", 1, 1);
    shapeTape.setRelevant([&ctx] {
        const auto m = static_cast<hba::dsp::FilterModel>(choiceOf(ctx, ParamId::filterModel));
        return !hba::dsp::filterInfo(m).shape.empty();
    });
    p.valueAt(ParamId::tilt, "TILT", 0, 2);
    p.valueAt(ParamId::width, "WIDTH", 1, 2);
    return page;
}

// GLIDE at the right of the follower's choice: under the column's last row there is no room for a value. Called before
// anything else is placed on the page, as its onLayout comes first.
void glideBeside(Page& p, hba::kit::TokenRow& source) {
    constexpr float kX = kLeftX + 160.0f, kW = kLeftX + hba::kit::kLeftW - kX;
    auto& glide = p.value(ParamId::glide, "GLIDE", kX, 0.0f, kW);
    p.onLayout = [&p, &source, &glide] {
        source.setBounds(source.x(), source.y(), p.px(kX - kLeftX - 12.0f), source.height());
        glide.setBounds(p.px(kX), source.y() - p.px(17.0f), p.px(kW), p.px(46.0f));
    };
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT  \xc2\xb7  FOLLOWER + LIMITER", [&ctx] {
        return ctx.model.format(ParamId::mix, ctx.model.get(ParamId::mix)) + "  " +
               ctx.model.format(ParamId::outputGain, ctx.model.get(ParamId::outputGain));
    });
    Page& p = *page;
    p.setRole("Envelope follower for Ducking and Env->Morph, Mix Lock, safety Limiter, and Glide.");
    glideBeside(p, p.tokens(ParamId::envSource, "FOLLOWER", 10.8f, 10.0f));
    p.toggle(ParamId::mixLock, "Lock Mix across presets");
    p.toggle(ParamId::limit, "Safety Limiter");
    hba::kit::voicingColumn(p, voicing());

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    g.animate = [&ctx] {
        if (ctx.model.sounding())
            return true;
        for (const float h : ctx.model.visuals().envHistory)
            if (h > 1.0e-3f)
                return true;
        return false;
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        Key k;
        k(ctx.model.wiredKey());
        float histPeak = 0.0f;
        for (const float h : v.envHistory)
            histPeak = std::max(histPeak, h);
        if (ctx.model.sounding() || histPeak > 1.0e-3f)
            k(std::round(v.engine.envLevel * 100.0f))(std::round(v.gainReductionDb * 20.0f))(
                std::round(histPeak * 100.0f));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const Axis xAx{0.0f, 1.0f};
        const Axis yAx{0.0f, 1.0f};
        hba::kit::drawGrid(canvas, graph, xAx, {{0.0f, "-1.6s", false}, {0.5f, "-0.8s", false}, {1.0f, "NOW", true}},
                           yAx, {{0.0f, "0%", true}, {0.5f, "50%", false}, {1.0f, "100%", true}});
        char cap[96];
        std::snprintf(cap, sizeof cap, "FOLLOWER %.0f%%  \xc2\xb7  DUCK %.0f%%  \xc2\xb7  GR %.1f DB",
                      v.engine.envLevel * 100.0f, (1.0f - v.engine.duckGain) * 100.0f, v.gainReductionDb);
        hba::kit::drawCaption(canvas, graph, cap);

        // Draw scrolling envelope history ribbon.
        visage::Path envPath;
        constexpr int n = Visuals::kEnvHistoryPoints;
        for (int i = 0; i < n; ++i) {
            const float ux = static_cast<float>(i) / static_cast<float>(n - 1);
            const float uy = std::clamp(v.envHistory[static_cast<std::size_t>(i)], 0.0f, 1.0f);
            const float x = graph.toX(ux);
            const float y = graph.toY(uy);
            if (i == 0)
                envPath.moveTo(x, y);
            else
                envPath.lineTo(x, y);
        }
        canvas.setColor(hba::ui::colour::withAlpha(morphColour(), 0.88f));
        canvas.stroke(envPath, 0.0f, 0.0f, graph.width(), graph.height(), std::max(1.0f, graph.px(1.8f)),
                      visage::Path::Join::Round, visage::Path::EndCap::Round);
    };

    p.valueAt(ParamId::mix, "MIX", 0, 0);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::duck, "DUCK", 0, 1);
    p.valueAt(ParamId::envSens, "SENSITIVITY", 1, 1);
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

class Deck final : public Panel {
  public:
    explicit Deck(Context& ctx) : Panel(ctx) {
        auto pictured = std::make_shared<Pictured>(ctx);
        for (int n = 0; n < kNodeCount; ++n)
            pages_.push_back(nodePage(ctx, n));
        pages_.push_back(routingPage(ctx, pictured));
        pages_.push_back(tonePage(ctx, pictured));
        pages_.push_back(outputPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            pages_.push_back(modPage(ctx, m));
        pages_.push_back(matrixPage(ctx));
        pages_.push_back(hba::kit::makeResponsesPage(ctx));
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

} // namespace co::ui
