// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sendust's deck: six station pages in the studio's three-column grammar (choices left, the picture that is the
// control in the centre, compact values right), drawing exclusively from rm/tape.h:
//   - Tape     (Jiles-Atherton B-H loop / Tape EQ switcher, Formulation, IPS, Tape Bus, Drive, Bias, Bump, Gap, Wow,
//   Flutter)
//   - Heads    (4-head echo matrix timeline, Pattern, Tempo Sync, Tap Division, Tap Time, Head 1..4 levels)
//   - Dub Loop (In-loop Dub Filter SVF LP + Loop HPF + PassiveEnergyTank, Routing, MIDI Door, Feedback, Cross-Feed)
//   - Space    (Spring tank decay, Spring, Smear, Loop Shift, Varispeed, Motor inertia, Reverse)
//   - Tone     (Exact Head-Bump + Gap-Loss + 1 kHz Tilt response matching sine probe <= 0.05 dB, Sub Anchor, Tilt,
//   Width, Wear, Shield)
//   - Output   (IN/OUT peak meters, Ducking, Limiter GR, Latency, Lock Mix Send mode, Voicing glide)
// Followed by Motion Mod 1..4, 32-slot Matrix (with via), Responses, and Library.
#include "panels.h"
#include "pictures.h"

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

namespace rm::ui {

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

// Where a field or magnetisation in [-1, 1] sits across the B-H plot.
float bhUnit(float v) { return 0.5f + 0.5f * std::clamp(v, -1.0f, 1.0f); }

std::unique_ptr<Page> tapePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(
        ctx,
        "TAPE  \xc2\xb7  JILES\xe2\x80\x93"
        "ATHERTON WDF",
        [&ctx] { return choiceText(ctx, ParamId::formulation) + " " + choiceText(ctx, ParamId::speed); });
    Page& p = *page;
    p.setRole("Ferromagnetic WDF hysteresis, head bump, gap loss, and capstan flutter.");
    p.tokens(ParamId::formulation, "FORMULATION", 10.8f, 10.0f);
    p.tokens(ParamId::speed, "TAPE SPEED", 10.4f, 8.0f);
    p.toggle(ParamId::tapeInDry, "Tape Bus (dry saturation)");

    const auto view = std::make_shared<int>(0); // 0 = B-H Loop, 1 = Tape EQ
    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    // The field axis is fixed, so the loop grows with Drive and leans with Bias on a grid that never moves. Drive
    // sits at the loop's tip, where a full-scale sine takes the field; Bias at its centre on the H axis.
    {
        auto h = hba::kit::handleX(ctx.model, "Drive", ParamId::drive);
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            std::size_t tip = 0;
            for (std::size_t i = 1; i < kBhPoints; ++i)
                tip = now.bhH[i] > now.bhH[tip] ? i : tip;
            return visage::Point{bhUnit(now.bhH[tip]), bhUnit(now.bhM[tip])};
        };
        h.pick = [&ctx](visage::Point u) {
            const double reach = (2.0 * static_cast<double>(u.x) - 1.0) * kBhFieldMax -
                                 biasField(ctx.model.played(static_cast<int>(ParamId::bias)));
            ctx.model.set(ParamId::drive, ctx.model.throughRoutes(ParamId::drive, driveForFieldReach(reach)));
        };
        g.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handleX(ctx.model, "Bias", ParamId::bias);
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{bhUnit(static_cast<float>(biasField(now.bias) / kBhFieldMax)), 0.5f};
        };
        h.pick = [&ctx](visage::Point u) {
            const double bias =
                std::clamp((2.0 * static_cast<double>(u.x) - 1.0) * kBhFieldMax / kBiasFieldMax, -1.0, 1.0);
            ctx.model.set(ParamId::bias, ctx.model.throughRoutes(ParamId::bias, bias));
        };
        g.addHandle(std::move(h));
    }

    auto& gEq = p.own<Graph>(ctx);
    gEq.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    gEq.setVisible(false);
    p.place(gEq, kCentreX, hba::kit::kPlotTop, kCentreW, hba::kit::kPlotH);
    {
        auto h = hba::kit::handle(ctx.model, "Bump & Gap", ParamId::gapLoss, ParamId::headBump);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{static_cast<float>(now.gapLoss), static_cast<float>(now.headBump)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::gapLoss, ctx.model.throughRoutes(ParamId::gapLoss, u.x));
            ctx.model.set(ParamId::headBump, ctx.model.throughRoutes(ParamId::headBump, u.y));
        };
        gEq.addHandle(std::move(h));
    }

    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"B\xe2\x80\x93H Loop", "Tape EQ"}; }, [view] { return *view; },
        [view, &g, &gEq](int i) {
            *view = i;
            g.setVisible(i == 0);
            gEq.setVisible(i == 1);
            g.redraw();
            gEq.redraw();
        },
        10.5f, 10.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 152.0f, 4.0f, 152.0f, 20.0f);

    const auto eqTrace = std::make_shared<Trace>();
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, pictured](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const Axis bi{-1.0f, 1.0f};
        const std::vector<hba::kit::GridLine> hs{{-1.0f, "-H MAX", false},
                                                 {-0.5f, "", false},
                                                 {0.0f, "0", true},
                                                 {0.5f, "", false},
                                                 {1.0f, "+H MAX", false}};
        const std::vector<hba::kit::GridLine> ms{
            {-1.0f, "-Ms", false}, {-0.5f, "", false}, {0.0f, "0", true}, {0.5f, "", false}, {1.0f, "+Ms", false}};
        hba::kit::drawGrid(canvas, graph, bi, hs, bi, ms);
        hba::kit::drawCaption(canvas, graph, "B\xe2\x80\x93H  \xc2\xb7  WHAT THE TAPE RECORDS");
        const auto pt = [&](float H, float M) { return visage::Point{graph.toX(bhUnit(H)), graph.toY(bhUnit(M))}; };
        const unsigned col = hba::ui::colour::lerpArgb(oxideColour(), fluxColour(), static_cast<float>(now.drive));
        const float thick = std::max(1.5f, graph.px(2.0f));
        for (std::size_t i = 0; i < kBhPoints; ++i) {
            const auto a = pt(now.bhH[i], now.bhM[i]);
            const auto b = pt(now.bhH[(i + 1) % kBhPoints], now.bhM[(i + 1) % kBhPoints]);
            canvas.setColor(col);
            canvas.segment(a.x, a.y, b.x, b.y, thick, true);
        }
        const auto& e = ctx.model.visuals().engine;
        if (e.active) {
            const auto live = pt(static_cast<float>(e.tapeFluxH / kBhFieldMax), e.tapeFluxM);
            canvas.setColor(t.ink);
            canvas.circle(live.x - graph.px(3.0f), live.y - graph.px(3.0f), graph.px(6.0f));
        }
    };
    g.describe = [](visage::Point u) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "H %+.0f%% of max  \xc2\xb7  M %+.0f%% of Ms",
                      -100.0 + 200.0 * static_cast<double>(u.x), -100.0 + 200.0 * static_cast<double>(u.y));
        return std::string(buf);
    };

    gEq.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    gEq.onPaint = [pictured, eqTrace](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, toneDbLines());
        hba::kit::drawCaption(canvas, graph, "HEAD BUMP & GAP LOSS  \xc2\xb7  SPEED-COUPLED EQ");
        eqTrace->setTint(oxideColour());
        eqTrace->set(now.toneDb, kFloorDb, kCeilingDb);
        eqTrace->draw(canvas, graph, Look::light, dbUnit(kFloorDb), 0.95f);
    };
    gEq.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const auto i = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(u.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        char buf[32];
        std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(now.toneDb[i]));
        return hzText(static_cast<double>(gridHz(static_cast<int>(i)))) + buf;
    };

    p.valueAt(ParamId::drive, "DRIVE", 0, 0);
    p.valueAt(ParamId::bias, "BIAS", 1, 0);
    p.valueAt(ParamId::headBump, "HEAD BUMP", 0, 1);
    p.valueAt(ParamId::gapLoss, "GAP LOSS", 1, 1);
    p.valueAt(ParamId::wow, "WOW", 0, 2);
    p.valueAt(ParamId::flutter, "FLUTTER", 1, 2);
    return page;
}

std::unique_ptr<Page> headsPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "HEADS  \xc2\xb7  4-HEAD ECHO MATRIX",
                                       [&ctx] { return choiceText(ctx, ParamId::headPattern); });
    Page& p = *page;
    p.setRole("Four fractional Hermite playback heads with capstan Doppler pitch glide.");
    p.tokens(ParamId::headPattern, "PATTERN", 10.4f, 8.0f);
    p.toggle(ParamId::headSync, "Sync taps to host tempo");

    auto& beatDiv = p.own<hba::kit::Chooser>(ctx, ParamId::headBeats, "DIVISION");
    beatDiv.setRelevant([&ctx] { return flagOf(ctx, ParamId::headSync); });
    p.onLayout = [&p, &beatDiv] {
        beatDiv.setBounds(p.px(kLeftX), p.leftBottom() + p.px(2.0f), p.px(hba::kit::kLeftW), p.px(22.0f));
    };

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    const Axis timeAxis{static_cast<float>(kHeadMinMs), static_cast<float>(kHeadMaxMs), true};
    const Axis levelAxis{0.0f, 1.08f};
    const auto setHeadTiming = [&ctx](double desiredHeadMs, int hd) {
        const auto pat = static_cast<HeadPattern>(choiceOf(ctx, ParamId::headPattern));
        const double ratio = std::max(0.1, headRatios(pat)[static_cast<std::size_t>(hd)]);
        const double baseMs = std::clamp(desiredHeadMs * tapeSpeedRatio(ctx.model.restParams()) / ratio, 20.0, 2000.0);
        if (flagOf(ctx, ParamId::headSync)) {
            const double bpm = std::max(20.0, static_cast<double>(ctx.model.visuals().engine.bpm));
            const double targetLog = std::log(baseMs);
            int best = 0;
            double bestErr = 1.0e9;
            for (std::size_t i = 0; i < choices::headBeatQuarters.size(); ++i) {
                const double bMs = std::clamp(choices::headBeatQuarters[i] * (60000.0 / bpm), 20.0, 2000.0);
                const double err = std::abs(std::log(bMs) - targetLog);
                if (err < bestErr) {
                    bestErr = err;
                    best = static_cast<int>(i);
                }
            }
            if (best != choiceOf(ctx, ParamId::headBeats))
                ctx.model.set(ParamId::headBeats, static_cast<float>(best));
        } else {
            ctx.model.set(ParamId::head1Time, ctx.model.throughRoutes(ParamId::head1Time, baseMs));
        }
    };
    const std::array<const char*, kHeadCount> headLabels{"Head 1 Tap", "Head 2 Tap", "Head 3 Tap", "Head 4 Tap"};
    for (int hd = 0; hd < kHeadCount; ++hd) {
        const auto addHeadHandle = [&](ParamId timeParam, bool synced) {
            auto h =
                hba::kit::handle(ctx.model, headLabels[static_cast<std::size_t>(hd)], timeParam, headLevelParam(hd));
            h.follow = true;
            h.shown = [&ctx, synced] { return flagOf(ctx, ParamId::headSync) == synced; };
            const auto xOf = [timeAxis, hd](const Pictures& p) {
                return timeAxis.unit(static_cast<float>(p.headMs[static_cast<std::size_t>(hd)]));
            };
            h.place = [pictured, levelAxis, xOf, hd](bool played) {
                const Pictures& now = played ? pictured->now() : pictured->rest();
                return visage::Point{xOf(now),
                                     levelAxis.unit(static_cast<float>(now.headLvl[static_cast<std::size_t>(hd)]))};
            };
            h.pick = [&ctx, pictured, timeAxis, levelAxis, setHeadTiming, xOf, hd](visage::Point u) {
                // A head moved only up or down keeps its time: one drawn at the end of the tape can stand for many.
                if (std::abs(u.x - xOf(pictured->rest())) > 1.0e-4f)
                    setHeadTiming(timeAxis.value(u.x), hd);
                const ParamId lvlId = headLevelParam(hd);
                const double level = std::clamp(static_cast<double>(levelAxis.value(u.y)), 0.0, 1.0);
                ctx.model.set(lvlId, ctx.model.throughRoutes(lvlId, level));
            };
            g.addHandle(std::move(h));
        };
        addHeadHandle(ParamId::head1Time, false);
        addHeadHandle(ParamId::headBeats, true);
    }

    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [&ctx, pictured, timeAxis, levelAxis](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const std::vector<hba::kit::GridLine> xs{
            {10.0f, "10m", true},    {50.0f, "50m", false},  {100.0f, "100m", false}, {250.0f, "250m", false},
            {500.0f, "500m", false}, {1000.0f, "1s", false}, {2000.0f, "2s", false},  {4000.0f, "4s", true}};
        const std::vector<hba::kit::GridLine> ys{{0.0f, "0%", true}, {0.5f, "50%", false}, {1.0f, "100%", true}};
        hba::kit::drawGrid(canvas, graph, timeAxis, xs, levelAxis, ys);
        hba::kit::drawCaption(canvas, graph, "PLAYBACK HEADS  \xc2\xb7  TAP TIME & LEVEL");

        const float yZero = graph.toY(0.0f);
        const std::array<const char*, kHeadCount> tags{"H1", "H2", "H3", "H4"};
        for (std::size_t hd = 0; hd < kHeadCount; ++hd) {
            const float x = graph.toX(timeAxis.unit(static_cast<float>(now.headMs[hd])));
            const float yTop = graph.toY(levelAxis.unit(static_cast<float>(now.headLvl[hd])));
            const unsigned col =
                hd == 0 ? oxideColour()
                        : hba::ui::colour::lerpArgb(oxideColour(), dubColour(), static_cast<float>(hd) / 3.0f);
            const float w = std::max(3.0f, graph.px(6.0f));
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.35f + 0.55f * static_cast<float>(now.headLvl[hd])));
            canvas.rectangle(x - w * 0.5f, yTop, w, std::max(1.0f, yZero - yTop));
            canvas.setColor(col);
            canvas.circle(x - graph.px(3.0f), yTop - graph.px(3.0f), graph.px(6.0f));
            caps(canvas, ctx, tags[hd], x - graph.px(12.0f), yTop - graph.px(14.0f), graph.px(10.0f), 0.78f, 7.8f,
                 visage::Font::kCenter, graph.px(24.0f), col);
        }
        if (flagOf(ctx, ParamId::headSync)) {
            caps(canvas, ctx, "SYNC " + choiceText(ctx, ParamId::headBeats),
                 graph.plotX() + graph.plotW() - graph.px(96.0f), graph.plotY() + graph.px(4.0f), graph.px(10.0f),
                 0.82f, 8.0f, visage::Font::kRight, graph.px(92.0f), oxideColour());
        }
    };
    g.describe = [timeAxis, levelAxis](visage::Point u) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  level %d%%", msText(timeAxis.value(u.x)).c_str(),
                      static_cast<int>(std::lround(levelAxis.value(u.y) * 100.0f)));
        return std::string(buf);
    };

    auto& timeVal = p.valueAt(ParamId::head1Time, "TAP TIME", 0, 0);
    timeVal.setRelevant([&ctx] { return !flagOf(ctx, ParamId::headSync); });
    p.valueAt(ParamId::head1Level, "HEAD 1", 1, 0);
    p.valueAt(ParamId::head2Level, "HEAD 2", 0, 1);
    p.valueAt(ParamId::head3Level, "HEAD 3", 1, 1);
    p.valueAt(ParamId::head4Level, "HEAD 4", 0, 2);
    return page;
}

std::unique_ptr<Page> dubPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "DUB LOOP  \xc2\xb7  FEEDBACK & FILTER", [&ctx] {
        return flagOf(ctx, ParamId::freeze) ? std::string("Sound-on-Sound") : choiceText(ctx, ParamId::routing);
    });
    Page& p = *page;
    p.setRole("In-loop dub filter, Kronecker 4\xc3\x97"
              "4 scattering, and passive energy tank.");
    p.tokens(ParamId::routing, "ROUTING", 10.6f, 8.0f);
    p.toggle(ParamId::sendThrow, "Gated send (Throw opens it)");
    p.toggle(ParamId::freeze, "Sound-on-Sound Freeze");
    auto& door = p.own<hba::kit::Chooser>(ctx, ParamId::midiMode, "MIDI DOOR");
    auto& brakeTog = p.own<hba::kit::Toggle>(ctx, ParamId::brake, "Tape Brake");
    p.onLayout = [&p, &door, &brakeTog] {
        door.setBounds(p.px(kLeftX), p.leftBottom() + p.px(2.0f), p.px(hba::kit::kLeftW), p.px(22.0f));
        brakeTog.setBounds(p.px(1062.0f), p.px(178.0f), p.px(150.0f), p.px(22.0f));
    };

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Dub Cutoff & Res", ParamId::dubCutoff, ParamId::dubRes);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.dubCutoffHz)),
                                 std::clamp(static_cast<float>(now.dubRes) / 0.90f, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 120.0, 16000.0);
            ctx.model.set(ParamId::dubCutoff, ctx.model.throughRoutes(ParamId::dubCutoff, hz));
            ctx.model.set(ParamId::dubRes, ctx.model.throughRoutes(ParamId::dubRes, static_cast<double>(u.y) * 0.90));
        };
        g.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handle(ctx.model, "Loop HPF", ParamId::dubHpf, ParamId::feedback);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.dubHpfHz)),
                                 std::clamp(static_cast<float>(now.feedback) / 1.15f, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 20.0, 1200.0);
            ctx.model.set(ParamId::dubHpf, ctx.model.throughRoutes(ParamId::dubHpf, hz));
            ctx.model.set(ParamId::feedback,
                          ctx.model.throughRoutes(ParamId::feedback, static_cast<double>(u.y) * 1.15));
        };
        g.addHandle(std::move(h));
    }

    const auto trace = std::make_shared<Trace>();
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, pictured, trace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, toneDbLines());
        hba::kit::drawCaption(canvas, graph, "DUB LOOP FILTER  \xc2\xb7  SVF LP + LOOP HPF");

        trace->setTint(dubColour());
        trace->set(now.dubFilterDb, kFloorDb, kCeilingDb);
        trace->draw(canvas, graph, Look::light, dbUnit(kFloorDb), 0.95f);

        // Passive energy tank gauge along bottom-right
        const float tank = std::clamp(ctx.model.visuals().engine.tankGain, 0.0f, 1.0f);
        const float barY = graph.plotY() + graph.plotH() - graph.px(12.0f);
        const float barW = graph.px(124.0f);
        const float barX = graph.plotX() + graph.plotW() - barW - graph.px(6.0f);
        caps(canvas, ctx, "TANK", barX - graph.px(36.0f), barY - graph.px(2.0f), graph.px(10.0f), 0.5f, 8.0f,
             visage::Font::kRight, graph.px(32.0f));
        canvas.setColor(t.inkA(0.10f));
        canvas.rectangle(barX, barY, barW, graph.px(4.0f));
        canvas.setColor(now.feedback * now.dubPeak > 0.99 ? fluxColour() : dubColour());
        canvas.rectangle(barX, barY, barW * tank, graph.px(4.0f));
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const auto i = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(u.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        char buf[32];
        std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(now.dubFilterDb[i]));
        return hzText(static_cast<double>(gridHz(static_cast<int>(i)))) + buf;
    };

    p.valueAt(ParamId::feedback, "FEEDBACK", 0, 0);
    p.valueAt(ParamId::crossFeed, "CROSS-FEED", 1, 0);
    p.valueAt(ParamId::dubCutoff, "DUB CUTOFF", 0, 1);
    p.valueAt(ParamId::dubRes, "RESONANCE", 1, 1);
    p.valueAt(ParamId::dubHpf, "LOOP HPF", 0, 2);
    return page;
}

std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  \xc2\xb7  SPRING, SMEAR & VARISPEED", [&ctx] {
        return flagOf(ctx, ParamId::reverse) ? std::string("Reverse") : std::string("Spring Tank");
    });
    Page& p = *page;
    p.setRole("A dispersive spring tank on the echoes, smear in the loop, loop pitch, and the motor.");
    p.toggle(ParamId::reverse, "Reverse heads");

    // The spring's ring at its mids (700 Hz), from its first return: a straight fall in dB that reaches -60 dB at
    // Spring Decay. Its highs fall sooner.
    const Axis timeAxis{0.0f, 8.0f};
    const Axis dbAxis{-60.0f, 0.0f};
    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handleX(ctx.model, "Spring Decay", ParamId::springDecay);
        h.xUnit = [timeAxis](float ms) { return timeAxis.unit(ms * 0.001f); };
        h.xValue = [timeAxis](float u) { return timeAxis.value(u) * 1000.0f; };
        h.fixedY = 0.0f;
        g.addHandle(std::move(h));
    }
    const auto ring = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k(ctx.model.played(static_cast<int>(ParamId::springDecay)))(ctx.model.played(
            static_cast<int>(ParamId::spring)))(std::round(ctx.model.visuals().engine.springLevel * 200.0f));
        return k.asFloat();
    };
    g.animate = [&ctx] { return ctx.model.visuals().engine.springLevel > 1.0e-3f; };
    g.onPaint = [&ctx, timeAxis, dbAxis, ring](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const std::vector<hba::kit::GridLine> xs{{0.0f, "0", true},    {1.0f, "1 s", false}, {2.0f, "2 s", false},
                                                 {4.0f, "4 s", false}, {6.0f, "6 s", false}, {8.0f, "8 s", false}};
        const std::vector<hba::kit::GridLine> ys{
            {0.0f, "0 dB", true}, {-20.0f, "-20", false}, {-40.0f, "-40", false}, {-60.0f, "-60", true}};
        hba::kit::drawGrid(canvas, graph, timeAxis, xs, dbAxis, ys);
        hba::kit::drawCaption(canvas, graph, "SPRING TANK  \xc2\xb7  RING AT 700 HZ");

        const float decay = std::max(0.05f, ctx.model.played(static_cast<int>(ParamId::springDecay)) * 0.001f);
        const float amount = std::clamp(ctx.model.played(static_cast<int>(ParamId::spring)), 0.0f, 1.0f);
        std::array<float, kCurvePoints> fall{};
        for (int i = 0; i < kCurvePoints; ++i) {
            const float s = timeAxis.value(static_cast<float>(i) / static_cast<float>(kCurvePoints - 1));
            fall[static_cast<std::size_t>(i)] = std::max(-66.0f, -60.0f * s / decay);
        }
        ring->setTint(dubColour());
        ring->set(fall, -60.0f, 0.0f);
        ring->draw(canvas, graph, Trace::Look::light, 0.0f, 0.45f + 0.55f * amount);

        // What the spring returns now.
        const float level = std::clamp(ctx.model.visuals().engine.springLevel, 0.0f, 1.0f);
        const float db = level > 1.0e-4f ? 20.0f * std::log10(level) : -60.0f;
        const float barW = graph.px(124.0f), barX = graph.plotX() + graph.plotW() - barW - graph.px(6.0f);
        const float barY = graph.plotY() + graph.px(6.0f);
        caps(canvas, ctx, "RETURN", barX - graph.px(46.0f), barY - graph.px(3.0f), graph.px(10.0f), 0.5f, 8.0f,
             visage::Font::kRight, graph.px(42.0f));
        canvas.setColor(t.inkA(0.10f));
        canvas.rectangle(barX, barY, barW, graph.px(4.0f));
        canvas.setColor(dubColour());
        canvas.rectangle(barX, barY, barW * dbAxis.unit(std::max(db, -60.0f)), graph.px(4.0f));
    };
    g.describe = [timeAxis, dbAxis](visage::Point u) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "%.2f s  \xc2\xb7  %.0f dB", static_cast<double>(timeAxis.value(u.x)),
                      static_cast<double>(dbAxis.value(u.y)));
        return std::string(buf);
    };

    p.valueAt(ParamId::spring, "SPRING", 0, 0);
    p.valueAt(ParamId::springDecay, "SPRING DECAY", 1, 0);
    p.valueAt(ParamId::smear, "SMEAR", 0, 1);
    p.valueAt(ParamId::shift, "LOOP SHIFT", 1, 1);
    p.valueAt(ParamId::varispeed, "VARISPEED", 0, 2);
    p.valueAt(ParamId::inertia, "MOTOR", 1, 2);
    return page;
}

std::unique_ptr<Page> tonePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "TONE  \xc2\xb7  SUB ANCHOR & WEAR", [&ctx] {
        return flagOf(ctx, ParamId::subLock) ? std::string("Sub Anchor") : std::string("Full Stereo");
    });
    Page& p = *page;
    p.setRole("Wet tape EQ, LR4 Mono Sub Anchor, oxide wear, and Transient Shield.");
    p.toggle(ParamId::subLock, "Mono Sub Anchor (LR4)");

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handleX(ctx.model, "Sub Anchor", ParamId::subAnchor);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.subAnchorHz)), dbUnit(0.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 40.0, 320.0);
            ctx.model.set(ParamId::subAnchor, ctx.model.throughRoutes(ParamId::subAnchor, hz));
        };
        g.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handle(ctx.model, "Tilt & Wear", ParamId::wear, ParamId::tilt);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{std::clamp(0.25f + 0.65f * static_cast<float>(now.wear), 0.1f, 0.94f),
                                 dbUnit(static_cast<float>(now.tiltDb))};
        };
        h.pick = [&ctx](visage::Point u) {
            const double wear = std::clamp((static_cast<double>(u.x) - 0.25) / 0.65, 0.0, 1.0);
            const double tilt = std::clamp(static_cast<double>(Axis{kFloorDb, kCeilingDb}.value(u.y)), -12.0, 12.0);
            ctx.model.set(ParamId::wear, ctx.model.throughRoutes(ParamId::wear, wear));
            ctx.model.set(ParamId::tilt, ctx.model.throughRoutes(ParamId::tilt, tilt));
        };
        g.addHandle(std::move(h));
    }

    const auto traces = std::make_shared<std::array<Trace, 3>>();
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, toneDbLines());
        hba::kit::drawCaption(canvas, graph, "WET TAPE TONE  \xc2\xb7  HEAD BUMP + GAP LOSS + 1 KHZ TILT");

        if (now.subLock) {
            const float cutX = graph.toX(kFreqAxis.unit(static_cast<float>(now.subAnchorHz)));
            canvas.setColor(hba::ui::colour::withAlpha(oxideColour(), 0.08f));
            canvas.rectangle(graph.plotX(), graph.plotY(), std::max(0.0f, cutX - graph.plotX()), graph.plotH());
            vline(canvas, cutX, graph.plotY(), graph.plotH(), std::max(1.0f, graph.px(1.0f)),
                  hba::ui::colour::withAlpha(oxideColour(), 0.45f));
            caps(canvas, ctx, "SUB", graph.plotX() + graph.px(36.0f), graph.plotY() + graph.px(6.0f), graph.px(10.0f),
                 0.78f, 8.0f, visage::Font::kLeft, 0.0f, oxideColour());
        }

        if (ctx.model.sounding()) {
            const auto& v = ctx.model.visuals();
            Curve spec{};
            for (int i = 0; i < kCurvePoints; ++i)
                spec[static_cast<std::size_t>(i)] = spectrumAt(v.spectrumDb, gridHz(i));
            (*traces)[2].set(spec, -84.0f, 0.0f);
            (*traces)[2].draw(canvas, graph, Look::shade, 0.0f);

            (*traces)[1].set(pictured->rest().toneDb, kFloorDb, kCeilingDb);
            (*traces)[1].draw(canvas, graph, Look::ghost);
        }

        (*traces)[0].setTint(oxideColour());
        (*traces)[0].set(now.toneDb, kFloorDb, kCeilingDb);
        (*traces)[0].draw(canvas, graph, Look::light, dbUnit(kFloorDb), 0.95f);
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const auto i = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(u.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        char buf[32];
        std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(now.toneDb[i]));
        return hzText(static_cast<double>(gridHz(static_cast<int>(i)))) + buf;
    };

    p.valueAt(ParamId::subAnchor, "SUB ANCHOR", 0, 0);
    p.valueAt(ParamId::tilt, "TILT", 1, 0);
    p.valueAt(ParamId::width, "WIDTH", 0, 1);
    p.valueAt(ParamId::wear, "TAPE WEAR", 1, 1);
    p.valueAt(ParamId::shield, "SHIELD", 0, 2);
    return page;
}

class LevelPicture final : public visage::Frame, public Live {
  public:
    explicit LevelPicture(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~LevelPicture() override { std::erase(ctx_.live, static_cast<Live*>(this)); }
    void tick() override {
        if (!isDrawing())
            return;
        const auto& v = ctx_.model.visuals();
        Key k;
        k(v.peakDbLeft)(v.peakDbRight)(v.inPeakDbLeft)(v.inPeakDbRight)(v.gainReductionDb)(
            static_cast<double>(v.latencySamples))(v.engine.duckGain)(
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
        caps(canvas, ctx_, "LEVELS  \xc2\xb7  SAMPLE PEAK, DBFS", 0.0f, ctx_.px(4.0f), ctx_.px(12.0f), 0.5f, 8.5f);
        for (float db : {-60.0f, -48.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f}) {
            vline(canvas, xAt(db), ctx_.px(24.0f), ctx_.px(148.0f), 1.0f, t.inkA(db == 0.0f ? 0.2f : 0.06f));
            char buf[8];
            std::snprintf(buf, sizeof buf, "%.0f", static_cast<double>(db));
            text(canvas, ctx_, buf, xAt(db) - ctx_.px(16.0f), ctx_.px(174.0f), ctx_.px(32.0f), ctx_.px(12.0f), 8.5f,
                 0.4f, Weight::regular, visage::Font::kCenter);
        }
        const bool limiting = ctx_.model.get(ParamId::limit) >= 0.5f;
        const float ceiling = ctx_.model.played(static_cast<int>(ParamId::ceiling));
        if (limiting) {
            vline(canvas, xAt(ceiling), ctx_.px(24.0f), ctx_.px(148.0f), std::max(1.0f, ctx_.px(1.2f)),
                  t.accentA(0.6f));
            caps(canvas, ctx_, "CEILING", xAt(ceiling) - ctx_.px(60.0f), ctx_.px(192.0f), ctx_.px(10.0f), 0.55f, 8.0f,
                 visage::Font::kRight, ctx_.px(56.0f));
        }
        const auto bar = [&](float y, float db, const char* label, bool output) {
            caps(canvas, ctx_, label, 0.0f, y + ctx_.px(1.0f), ctx_.px(10.0f), 0.5f, 8.0f);
            canvas.setColor(t.inkA(0.06f));
            canvas.rectangle(x0, y, x1 - x0, ctx_.px(10.0f));
            const bool over = output && db >= 0.0f;
            canvas.setColor(over ? t.alert : (output ? t.accentA(0.9f) : t.inkA(0.6f)));
            canvas.rectangle(x0, y, xAt(db) - x0, ctx_.px(10.0f));
        };
        bar(ctx_.px(32.0f), v.inPeakDbLeft, "IN L", false);
        bar(ctx_.px(48.0f), v.inPeakDbRight, "IN R", false);
        bar(ctx_.px(78.0f), v.peakDbLeft, "OUT L", true);
        bar(ctx_.px(94.0f), v.peakDbRight, "OUT R", true);

        caps(canvas, ctx_, "DUCK", 0.0f, ctx_.px(121.0f), ctx_.px(10.0f), 0.5f, 8.0f);
        const float ducked = std::clamp(1.0f - v.engine.duckGain, 0.0f, 1.0f);
        canvas.setColor(t.inkA(0.06f));
        canvas.rectangle(x0, ctx_.px(120.0f), x1 - x0, ctx_.px(6.0f));
        canvas.setColor(dubColour());
        canvas.rectangle(x0, ctx_.px(120.0f), (x1 - x0) * ducked, ctx_.px(6.0f));

        caps(canvas, ctx_, "GR", 0.0f, ctx_.px(139.0f), ctx_.px(10.0f), 0.5f, 8.0f);
        const float gr = std::clamp(v.gainReductionDb, 0.0f, 24.0f);
        canvas.setColor(t.inkA(0.06f));
        canvas.rectangle(x0, ctx_.px(138.0f), x1 - x0, ctx_.px(6.0f));
        canvas.setColor(t.inkA(0.75f));
        canvas.rectangle(x0, ctx_.px(138.0f), (x1 - x0) * gr / 24.0f, ctx_.px(6.0f));

        char buf[96];
        const double rate = ctx_.model.sampleRate();
        std::snprintf(buf, sizeof buf, "GAIN REDUCTION %.1f DB   \xc2\xb7   LATENCY %d SAMPLES (%.2f MS AT %.1f KHZ)",
                      static_cast<double>(gr), v.latencySamples, 1000.0 * v.latencySamples / rate, rate / 1000.0);
        caps(canvas, ctx_, buf, 0.0f, ctx_.px(210.0f), ctx_.px(12.0f), 0.55f, 8.5f);
        caps(canvas, ctx_,
             limiting ? "LIMITER ON: LOOK-AHEAD PEAK LIMITER AT THE CEILING" : "LIMITER OFF: DIRECT OUTPUT HEADROOM",
             0.0f, ctx_.px(230.0f), ctx_.px(12.0f), 0.4f, 8.5f);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
};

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
    auto page = std::make_unique<Page>(ctx, "OUTPUT  \xc2\xb7  DUCKING", [] { return std::string("Output"); });
    Page& p = *page;
    p.setRole("Wet/dry mix, sidechain ducking, look-ahead peak limiter, and Key glide.");
    glideBeside(p, p.tokens(ParamId::envSource, "FOLLOWER LISTENS TO", 11.2f, 12.0f));
    p.toggle(ParamId::mixLock, "Lock Mix (Send mode)");
    p.toggle(ParamId::limit, "Limit");
    hba::kit::voicingColumn(p, voicing());
    auto& levels = p.own<LevelPicture>(ctx);
    p.place(levels, kCentreX, 12.0f, kCentreW, 256.0f);
    p.valueAt(ParamId::mix, "MIX", 0, 0);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::duck, "DUCK", 0, 1);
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
    Deck(Context& ctx, std::shared_ptr<Pictured> pictured) : DeckPages(ctx) {
        addPage(tapePage(ctx, pictured));
        addPage(headsPage(ctx, pictured));
        addPage(dubPage(ctx, pictured));
        addPage(spacePage(ctx));
        addPage(tonePage(ctx, pictured));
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

std::unique_ptr<Panel> makeDeck(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<Deck>(context, std::move(pictured));
}

} // namespace rm::ui
