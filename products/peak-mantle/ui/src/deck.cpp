// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Peak Mantle's deck: five station pages in the studio's three-column grammar (choices left, the picture that is the
// control in the centre, compact values right), drawing exclusively from cr/crest.h:
//   - Chirp     (exact bilinear group delay curve, Sub Anchor protected zone, Focus/Dispersion/Spread handles)
//   - Multiband (Xover magnitude, LR4 or linear-phase, + 3-band OTT upward/downward transfer curves with live dots)
//   - Clip      (static waveshaper transfer curve + full-size 24-Band Bark Masking headroom inspector)
//   - Limit     (4x oversampled ceiling limiter transfer curve + live operating point + dual-stage release)
//   - Output    (IN/OUT sample peaks, Chirp Delta, Clip Shave, Limiter GR, BS.1770-4 loudness, Key glide)
// Followed by the four Motion modulators, the 32-slot Matrix (with via), Responses, and the Library.
#include "panels.h"
#include "pictures.h"

#include <hba/dsp/bark_masking.h>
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
#include <cstddef>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace cr::ui {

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

std::unique_ptr<Page> chirpPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "STAGE 1  \xc2\xb7  DISPERSIVE CHIRP", [&ctx] {
        if (!flagOf(ctx, ParamId::chirpOn))
            return std::string("Bypassed");
        return choiceText(ctx, ParamId::chirpOrder) + "-Order " + choiceText(ctx, ParamId::chirpPolarity);
    });
    Page& p = *page;
    p.setRole("Unity-magnitude allpass chirp that lowers crest factor without altering tone.");
    p.tokens(ParamId::chirpOrder, "ALLPASS ORDER", 11.0f, 14.0f);
    p.tokens(ParamId::chirpPolarity, "CHIRP DIRECTION", 11.0f, 14.0f);
    p.toggle(ParamId::chirpOn, "Enable Chirp stage");

    auto& g = p.display();
    g.setInsets(38.0f, 24.0f, 14.0f, 20.0f);

    // Handle 1: Focus (X) x Dispersion (Y)
    {
        auto h = hba::kit::handle(ctx.model, "Chirp Focus & Dispersion", ParamId::chirpFocus, ParamId::dispersion);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.chirpFocusHz)),
                                 static_cast<float>(now.dispersion)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 80.0, 6000.0);
            ctx.model.set(ParamId::chirpFocus, ctx.model.throughRoutes(ParamId::chirpFocus, hz));
            ctx.model.set(ParamId::dispersion, ctx.model.throughRoutes(ParamId::dispersion, u.y));
        };
        g.addHandle(std::move(h));
    }

    // Handle 2: Sub Anchor (X) x Spread (Y)
    {
        auto h = hba::kit::handle(ctx.model, "Sub Anchor & Spread", ParamId::subAnchor, ParamId::chirpSpread);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.subAnchorHz)),
                                 static_cast<float>(now.chirpSpread)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double sub = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 20.0, 250.0);
            ctx.model.set(ParamId::subAnchor, ctx.model.throughRoutes(ParamId::subAnchor, sub));
            ctx.model.set(ParamId::chirpSpread, ctx.model.throughRoutes(ParamId::chirpSpread, u.y));
        };
        g.addHandle(std::move(h));
    }

    const auto traces = std::make_shared<std::array<Trace, 2>>();
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [&ctx, pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const float maxMs = now.chirpMaxGdMs;
        const Axis gdAxis{0.0f, maxMs};
        const std::vector<hba::kit::GridLine> ys{
            {0.0f, "0ms", true},
            {maxMs * 0.5f, std::to_string(static_cast<int>(std::lround(maxMs * 0.5f))) + "ms", false},
            {maxMs, std::to_string(static_cast<int>(std::lround(maxMs))) + "ms", true}};
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), gdAxis, ys);
        hba::kit::drawCaption(canvas, graph, "GROUP DELAY (MS)  \xc2\xb7  |H(F)| = 0.00 DB FLAT");

        // Sub Anchor protected zone shading (sub frequencies stay phase-intact)
        const float subX = graph.toX(kFreqAxis.unit(static_cast<float>(now.subAnchorHz)));
        canvas.setColor(hba::ui::colour::withAlpha(maskColour(), 0.08f));
        canvas.rectangle(graph.plotX(), graph.plotY(), std::max(0.0f, subX - graph.plotX()), graph.plotH());
        vline(canvas, subX, graph.plotY(), graph.plotH(), std::max(1.0f, graph.px(1.0f)),
              hba::ui::colour::withAlpha(maskColour(), 0.52f));
        caps(canvas, ctx, "SUB ANCHOR", graph.plotX() + graph.px(6.0f), graph.plotY() + graph.px(18.0f),
             graph.px(10.0f), 0.80f, 7.8f, visage::Font::kLeft, 0.0f, maskColour());

        if (ctx.model.sounding()) {
            (*traces)[1].set(pictured->rest().chirpGdMs, 0.0f, maxMs);
            (*traces)[1].draw(canvas, graph, Look::ghost);
        }

        (*traces)[0].setTint(now.chirpOn ? chirpColour() : t.inkA(0.45f));
        (*traces)[0].set(now.chirpGdMs, 0.0f, maxMs);
        (*traces)[0].draw(canvas, graph, Look::light, 0.0f, 0.95f);

        if (ctx.model.sounding()) {
            const float delta = std::max(0.0f, ctx.model.visuals().engine.chirpCrestReductionDb);
            char buf[48];
            std::snprintf(buf, sizeof buf, "CREST %s%.1f DB", delta >= 0.05f ? "-" : "", static_cast<double>(delta));
            caps(canvas, ctx, buf, graph.plotX() + graph.plotW() - graph.px(110.0f), graph.plotY() + graph.px(6.0f),
                 graph.px(10.0f), 0.92f, 8.2f, visage::Font::kRight, graph.px(106.0f), chirpColour());
        }
    };
    g.describe = [&ctx, pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const double hz = static_cast<double>(kFreqAxis.value(u.x));
        const double gd = law::chirpGroupDelayMs(hz, now.chirpPlan, ctx.model.sampleRate());
        const auto resp = law::chirpResponse(hz, now.chirpPlan, ctx.model.sampleRate());
        const double deg = std::atan2(resp.imag(), resp.real()) * (180.0 / std::numbers::pi);
        char buf[64];
        std::snprintf(buf, sizeof buf, "  %.2f ms  \xc2\xb7  %+.0f\xc2\xb0", gd, deg);
        return hzText(hz) + buf;
    };

    p.valueAt(ParamId::dispersion, "DISPERSION", 0, 0);
    p.valueAt(ParamId::chirpFocus, "FOCUS", 1, 0);
    p.valueAt(ParamId::chirpSpread, "SPREAD", 0, 1);
    p.valueAt(ParamId::subAnchor, "SUB ANCHOR", 1, 1);
    p.valueAt(ParamId::inputGain, "INPUT", 0, 2);
    p.valueAt(ParamId::motion, "MOTION", 1, 2);
    return page;
}

std::unique_ptr<Page> multibandPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "STAGE 2  \xc2\xb7  3-BAND OTT", [&ctx] {
        return choiceOf(ctx, ParamId::latencyMode) == static_cast<int>(LatencyMode::precision)
                   ? std::string("Precision FIR")
                   : std::string("Direct LR4");
    });
    Page& p = *page;
    p.setRole("Phase-coherent upward and downward 3-band dynamics with zero-floor gating.");
    p.tokens(ParamId::latencyMode, "CROSSOVER TOPOLOGY", 10.4f, 10.0f);

    const auto view = std::make_shared<int>(0); // 0 = Xover, 1 = Low, 2 = Mid, 3 = High
    const auto traces = std::make_shared<std::array<Trace, 4>>();

    // Graph 0: 3-Band Crossover Response (LR4 or linear-phase)
    auto& gXover = p.display();
    gXover.setInsets(38.0f, 24.0f, 14.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Low Crossover & Gain", ParamId::lowXover, ParamId::lowGain);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.lowXoverHz)),
                                 Axis{kXoverFloorDb, kXoverCeilDb}.unit(static_cast<float>(now.bandGainDb[0]))};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 60.0, 500.0);
            const double gDb =
                std::clamp(static_cast<double>(Axis{kXoverFloorDb, kXoverCeilDb}.value(u.y)), -12.0, 12.0);
            ctx.model.set(ParamId::lowXover, ctx.model.throughRoutes(ParamId::lowXover, hz));
            ctx.model.set(ParamId::lowGain, ctx.model.throughRoutes(ParamId::lowGain, gDb));
        };
        gXover.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handle(ctx.model, "High Crossover & Gain", ParamId::highXover, ParamId::highGain);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.highXoverHz)),
                                 Axis{kXoverFloorDb, kXoverCeilDb}.unit(static_cast<float>(now.bandGainDb[2]))};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 1000.0, 10000.0);
            const double gDb =
                std::clamp(static_cast<double>(Axis{kXoverFloorDb, kXoverCeilDb}.value(u.y)), -12.0, 12.0);
            ctx.model.set(ParamId::highXover, ctx.model.throughRoutes(ParamId::highXover, hz));
            ctx.model.set(ParamId::highGain, ctx.model.throughRoutes(ParamId::highGain, gDb));
        };
        gXover.addHandle(std::move(h));
    }
    gXover.animate = [&ctx] { return ctx.model.sounding(); };
    gXover.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    gXover.onPaint = [&ctx, pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const Axis dbAxis{kXoverFloorDb, kXoverCeilDb};
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), dbAxis, xoverDbLines());
        hba::kit::drawCaption(canvas, graph, now.precisionMode ? "FIR CROSSOVER" : "DYNAMIC LR4 CROSSOVER");

        const std::array<unsigned, 3> bandCols{chirpColour(), amberColour(), maskColour()};
        const auto& eng = ctx.model.visuals().engine;
        const bool sounding = ctx.model.sounding();

        for (int b = 0; b < 3; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            Curve liveCurve = now.xoverDb[ub];
            if (sounding) {
                const float tiltShift = b == 0 ? -0.5f * static_cast<float>(now.ottTilt)
                                               : (b == 2 ? 0.5f * static_cast<float>(now.ottTilt) : 0.0f);
                const float dynDelta = eng.ottGainDb[ub] - (static_cast<float>(now.bandGainDb[ub]) + tiltShift);
                for (float& v : liveCurve)
                    v = std::clamp(v + dynDelta, kXoverFloorDb - 6.0f, kXoverCeilDb);
            }
            (*traces)[ub].setTint(bandCols[ub]);
            (*traces)[ub].set(liveCurve, kXoverFloorDb, kXoverCeilDb);
            (*traces)[ub].draw(canvas, graph, Look::light, dbAxis.unit(kXoverFloorDb), 0.90f);
        }

        // Crossover vertical reference lines
        for (double xHz : {now.lowXoverHz, now.highXoverHz}) {
            const float x = graph.toX(kFreqAxis.unit(static_cast<float>(xHz)));
            vline(canvas, x, graph.plotY(), graph.plotH(), 1.0f, ctx.theme.inkA(0.22f));
        }
    };
    gXover.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const auto idx = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(u.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        char buf[64];
        std::snprintf(buf, sizeof buf, "  L %+.1f  M %+.1f  H %+.1f dB", static_cast<double>(now.xoverDb[0][idx]),
                      static_cast<double>(now.xoverDb[1][idx]), static_cast<double>(now.xoverDb[2][idx]));
        return hzText(static_cast<double>(gridHz(static_cast<int>(idx)))) + buf;
    };

    // Graphs 1..3: Dedicated OTT Transfer Curves for Low (0), Mid (1), High (2) so handles have fixed ParamIds!
    constexpr std::array<ParamId, 3> kDownIds{ParamId::lowDownThresh, ParamId::midDownThresh, ParamId::highDownThresh};
    constexpr std::array<ParamId, 3> kUpIds{ParamId::lowUpThresh, ParamId::midUpThresh, ParamId::highUpThresh};
    constexpr std::array<const char*, 3> kBandNames{"LOW BAND OTT TRANSFER", "MID BAND OTT TRANSFER",
                                                    "HIGH BAND OTT TRANSFER"};
    const std::array<unsigned, 3> kBandCols{chirpColour(), amberColour(), maskColour()};

    std::array<Graph*, 3> bandGraphs{};
    for (int b = 0; b < 3; ++b) {
        auto& gb = p.own<Graph>(ctx);
        gb.setInsets(38.0f, 24.0f, 14.0f, 20.0f);
        gb.setVisible(false);
        gb.animate = [&ctx] { return ctx.model.sounding(); };
        p.place(gb, kCentreX, hba::kit::kPlotTop, kCentreW, hba::kit::kPlotH);

        // Downward threshold x ratio handle
        {
            auto h = hba::kit::handle(ctx.model, "Downward Threshold & Ratio", kDownIds[static_cast<std::size_t>(b)],
                                      ParamId::ottDownRatio);
            h.follow = true;
            const Axis downRatioAxis{1.0f, 20.0f, true};
            h.place = [pictured, b, downRatioAxis](bool played) {
                const Pictures& now = played ? pictured->now() : pictured->rest();
                return visage::Point{kOttAxis.unit(static_cast<float>(now.bandDownThresh[static_cast<std::size_t>(b)])),
                                     downRatioAxis.unit(static_cast<float>(now.downRatio))};
            };
            h.pick = [&ctx, b, downRatioAxis, kDownIds](visage::Point u) {
                const double th = std::clamp(static_cast<double>(kOttAxis.value(u.x)), -48.0, 0.0);
                const double r = std::clamp(static_cast<double>(downRatioAxis.value(u.y)), 1.0, 20.0);
                ctx.model.set(kDownIds[static_cast<std::size_t>(b)],
                              ctx.model.throughRoutes(kDownIds[static_cast<std::size_t>(b)], th));
                ctx.model.set(ParamId::ottDownRatio, ctx.model.throughRoutes(ParamId::ottDownRatio, r));
            };
            gb.addHandle(std::move(h));
        }
        // Upward threshold x ratio handle
        {
            auto h = hba::kit::handle(ctx.model, "Upward Threshold & Ratio", kUpIds[static_cast<std::size_t>(b)],
                                      ParamId::ottUpRatio);
            h.follow = true;
            const Axis upRatioAxis{1.0f, 8.0f, true};
            h.place = [pictured, b, upRatioAxis](bool played) {
                const Pictures& now = played ? pictured->now() : pictured->rest();
                return visage::Point{kOttAxis.unit(static_cast<float>(now.bandUpThresh[static_cast<std::size_t>(b)])),
                                     upRatioAxis.unit(static_cast<float>(now.upRatio))};
            };
            h.pick = [&ctx, b, upRatioAxis, kUpIds](visage::Point u) {
                const double th = std::clamp(static_cast<double>(kOttAxis.value(u.x)), -64.0, -8.0);
                const double r = std::clamp(static_cast<double>(upRatioAxis.value(u.y)), 1.0, 8.0);
                ctx.model.set(kUpIds[static_cast<std::size_t>(b)],
                              ctx.model.throughRoutes(kUpIds[static_cast<std::size_t>(b)], th));
                ctx.model.set(ParamId::ottUpRatio, ctx.model.throughRoutes(ParamId::ottUpRatio, r));
            };
            gb.addHandle(std::move(h));
        }

        gb.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
        gb.onPaint = [&ctx, pictured, traces, b, kBandNames, kBandCols](visage::Canvas& canvas, Graph& graph) {
            const auto& t = ctx.theme;
            const Pictures& now = pictured->now();
            hba::kit::drawGrid(canvas, graph, kOttAxis, ottDbLines(), kOttAxis, ottDbLines());
            hba::kit::drawCaption(canvas, graph, kBandNames[static_cast<std::size_t>(b)]);

            // Unity diagonal 1:1 line
            canvas.setColor(t.inkA(0.16f));
            canvas.segment(graph.toX(0.0f), graph.toY(0.0f), graph.toX(1.0f), graph.toY(1.0f), 1.0f, true);

            // Other two bands subtle ghost, active band bright
            for (int k = 0; k < 3; ++k) {
                if (k == b)
                    continue;
                (*traces)[static_cast<std::size_t>(k)].set(now.ottTransferDb[static_cast<std::size_t>(k)], kOttMinDb,
                                                           kOttMaxDb);
                (*traces)[static_cast<std::size_t>(k)].draw(canvas, graph, Look::ghost);
            }
            const auto ub = static_cast<std::size_t>(b);
            (*traces)[ub].setTint(kBandCols[ub]);
            (*traces)[ub].set(now.ottTransferDb[ub], kOttMinDb, kOttMaxDb);
            (*traces)[ub].draw(canvas, graph, Look::light, 0.0f, 0.95f);

            // Live operating point dot for this band when audio is playing
            if (ctx.model.sounding()) {
                const auto& eng = ctx.model.visuals().engine;
                const float inDb = std::clamp(eng.ottBandDb[ub], kOttMinDb, kOttMaxDb);
                const float outDb = std::clamp(inDb + eng.ottGainDb[ub], kOttMinDb, kOttMaxDb);
                const float dx = graph.toX(kOttAxis.unit(inDb));
                const float dy = graph.toY(kOttAxis.unit(outDb));
                canvas.setColor(kBandCols[ub]);
                canvas.circle(dx - graph.px(4.5f), dy - graph.px(4.5f), graph.px(9.0f));
                char buf[40];
                std::snprintf(buf, sizeof buf, "%+.1f DB", static_cast<double>(eng.ottGainDb[ub]));
                caps(canvas, ctx, buf, graph.plotX() + graph.plotW() - graph.px(88.0f), graph.plotY() + graph.px(6.0f),
                     graph.px(10.0f), 0.92f, 8.2f, visage::Font::kRight, graph.px(84.0f), kBandCols[ub]);
            }
        };
        gb.describe = [pictured, b](visage::Point u) {
            const Pictures& now = pictured->now();
            const auto ub = static_cast<std::size_t>(b);
            const double inDb = static_cast<double>(kOttAxis.value(u.x));
            const double delta = law::ottBandGainDb(inDb, now.bandDownThresh[ub], now.downRatio, now.bandUpThresh[ub],
                                                    now.upRatio, now.ottDepth, now.bandGainDb[ub], now.ottTilt, b);
            char buf[64];
            std::snprintf(buf, sizeof buf, "in %.1f dB  \xe2\x86\x92  out %.1f dB (%+.1f)", inDb, inDb + delta, delta);
            return std::string(buf);
        };
        bandGraphs[static_cast<std::size_t>(b)] = &gb;
    }

    // Top 4 always-visible OTT global tapes
    p.valueAt(ParamId::ottDepth, "DEPTH", 0, 0);
    p.valueAt(ParamId::ottTime, "TIME", 1, 0);
    p.valueAt(ParamId::ottTilt, "TILT", 0, 1);
    p.valueAt(ParamId::ottDownRatio, "DOWN RATIO", 1, 1);

    // Per-view dedicated bottom 4 tapes (never mutating a tape's param ID!)
    std::array<hba::kit::Tape*, 4> xoverTapes{
        &p.valueAt(ParamId::lowXover, "LOW XOVER", 0, 2),
        &p.valueAt(ParamId::highXover, "HIGH XOVER", 1, 2),
        &p.valueAt(ParamId::ottAttack, "ATTACK", 0, 3),
        &p.valueAt(ParamId::ottRelease, "RELEASE", 1, 3),
    };
    std::array<hba::kit::Tape*, 4> lowTapes{
        &p.valueAt(ParamId::lowDownThresh, "LOW DOWN", 0, 2),
        &p.valueAt(ParamId::lowUpThresh, "LOW UP", 1, 2),
        &p.valueAt(ParamId::lowGain, "LOW GAIN", 0, 3),
        &p.valueAt(ParamId::ottUpRatio, "UP RATIO", 1, 3),
    };
    std::array<hba::kit::Tape*, 4> midTapes{
        &p.valueAt(ParamId::midDownThresh, "MID DOWN", 0, 2),
        &p.valueAt(ParamId::midUpThresh, "MID UP", 1, 2),
        &p.valueAt(ParamId::midGain, "MID GAIN", 0, 3),
        &p.valueAt(ParamId::ottUpRatio, "UP RATIO", 1, 3),
    };
    std::array<hba::kit::Tape*, 4> highTapes{
        &p.valueAt(ParamId::highDownThresh, "HIGH DOWN", 0, 2),
        &p.valueAt(ParamId::highUpThresh, "HIGH UP", 1, 2),
        &p.valueAt(ParamId::highGain, "HIGH GAIN", 0, 3),
        &p.valueAt(ParamId::ottUpRatio, "UP RATIO", 1, 3),
    };

    const auto setView = [view, &gXover, bandGraphs, xoverTapes, lowTapes, midTapes, highTapes](int i) {
        *view = i;
        gXover.setVisible(i == 0);
        for (int b = 0; b < 3; ++b)
            bandGraphs[static_cast<std::size_t>(b)]->setVisible(i == b + 1);
        for (auto* tp : xoverTapes)
            tp->setVisible(i == 0);
        for (auto* tp : lowTapes)
            tp->setVisible(i == 1);
        for (auto* tp : midTapes)
            tp->setVisible(i == 2);
        for (auto* tp : highTapes)
            tp->setVisible(i == 3);
        gXover.redraw();
        for (auto* gb : bandGraphs)
            gb->redraw();
    };
    setView(0);

    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Xover", "Low", "Mid", "High"}; }, [view] { return *view; }, setView,
        10.2f, 9.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 146.0f, 4.0f, 146.0f, 20.0f);

    return page;
}

std::unique_ptr<Page> clipPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "STAGE 3  \xc2\xb7  24-BAND BARK CLIP", [&ctx] {
        if (!flagOf(ctx, ParamId::clipOn))
            return std::string("Bypassed");
        return choiceText(ctx, ParamId::clipMode);
    });
    Page& p = *page;
    p.setRole("Psychoacoustic Bark-masked clipper with 8x ADAA2 anti-aliased ceiling.");
    p.tokens(ParamId::clipMode, "CLIP MODE", 10.6f, 10.0f);
    p.tokens(ParamId::oversample, "OVERSAMPLING", 11.0f, 14.0f);
    if (auto* render = hba::kit::renderQualityChooser(p, ParamId::oversample))
        p.leftFrame(*render, 22.0f);
    p.toggle(ParamId::clipOn, "Enable Bark Clipper");

    const auto view = std::make_shared<int>(0); // 0 = Transfer, 1 = Bark 24
    const auto trace = std::make_shared<Trace>();

    // Graph 0: Static Transfer Curve (-1..+1 -> -1..+1)
    auto& g = p.display();
    g.setInsets(38.0f, 24.0f, 14.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Drive & Threshold", ParamId::clipDrive, ParamId::clipThresh);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const float ux = std::clamp(0.12f + 0.76f * static_cast<float>(now.clipDriveDb / 24.0), 0.08f, 0.92f);
            const float linThresh = static_cast<float>(hba::dsp::dbToGain(now.clipThreshDb));
            const float uy = std::clamp(0.5f + 0.5f * linThresh, 0.52f, 0.98f);
            return visage::Point{ux, uy};
        };
        h.pick = [&ctx](visage::Point u) {
            const double drive = std::clamp((static_cast<double>(u.x) - 0.12) / 0.76 * 24.0, 0.0, 24.0);
            const double lin = std::clamp((static_cast<double>(u.y) - 0.5) * 2.0, 0.12589, 1.0);
            const double thDb = std::clamp(20.0 * std::log10(lin), -18.0, 0.0);
            ctx.model.set(ParamId::clipDrive, ctx.model.throughRoutes(ParamId::clipDrive, drive));
            ctx.model.set(ParamId::clipThresh, ctx.model.throughRoutes(ParamId::clipThresh, thDb));
        };
        g.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handle(ctx.model, "Knee & Masking", ParamId::clipKnee, ParamId::clipMasking);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{std::clamp(0.15f + 0.70f * static_cast<float>(now.clipKnee), 0.10f, 0.90f),
                                 std::clamp(0.10f + 0.36f * static_cast<float>(now.clipMasking), 0.08f, 0.48f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double knee = std::clamp((static_cast<double>(u.x) - 0.15) / 0.70, 0.0, 1.0);
            const double msk = std::clamp((static_cast<double>(u.y) - 0.10) / 0.36, 0.0, 1.0);
            ctx.model.set(ParamId::clipKnee, ctx.model.throughRoutes(ParamId::clipKnee, knee));
            ctx.model.set(ParamId::clipMasking, ctx.model.throughRoutes(ParamId::clipMasking, msk));
        };
        g.addHandle(std::move(h));
    }

    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key() + ctx.model.get(ParamId::oversample); };
    g.onPaint = [&ctx, pictured, trace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const Axis bi{-1.0f, 1.0f};
        const std::vector<hba::kit::GridLine> lines{{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "+1", false}};
        hba::kit::drawGrid(canvas, graph, bi, lines, bi, lines);
        const char* clipTag = !now.precisionMode
                                  ? "WAVESHAPER TRANSFER  \xc2\xb7  DIRECT 0-LATENCY"
                                  : (choiceOf(ctx, ParamId::oversample) == static_cast<int>(OversampleChoice::x8)
                                         ? "WAVESHAPER TRANSFER  \xc2\xb7  8\xc3\x97 HIIR ADAA2"
                                         : (choiceOf(ctx, ParamId::oversample) == static_cast<int>(OversampleChoice::x4)
                                                ? "WAVESHAPER TRANSFER  \xc2\xb7  4\xc3\x97 HIIR ADAA2"
                                                : "WAVESHAPER TRANSFER  \xc2\xb7  1\xc3\x97 ADAA2"));
        hba::kit::drawCaption(canvas, graph, clipTag);

        // Unity 1:1 diagonal
        canvas.setColor(t.inkA(0.14f));
        canvas.segment(graph.toX(0.0f), graph.toY(0.0f), graph.toX(1.0f), graph.toY(1.0f), 1.0f, true);

        // Threshold lines
        const float thLin = static_cast<float>(hba::dsp::dbToGain(now.clipThreshDb));
        for (float sign : {-1.0f, 1.0f}) {
            const float yTh = graph.toY(bi.unit(sign * thLin));
            hline(canvas, graph.plotX(), yTh, graph.plotW(), 1.0f, hba::ui::colour::withAlpha(amberColour(), 0.25f));
        }

        trace->setTint(now.clipOn ? amberColour() : t.inkA(0.45f));
        trace->set(now.clipTransfer, -1.0f, 1.0f);
        trace->draw(canvas, graph, Look::light, -1.0f, 0.96f);

        if (ctx.model.sounding()) {
            const float shave = std::max(0.0f, ctx.model.visuals().engine.clipShaveDb);
            char buf[48];
            std::snprintf(buf, sizeof buf, "SHAVE -%.1f DB", static_cast<double>(shave));
            // Under the zero line: the curve ends in the corner above it, whatever the drive and threshold.
            caps(canvas, ctx, buf, graph.plotX() + graph.plotW() - graph.px(108.0f),
                 graph.toY(bi.unit(0.0f)) + graph.px(6.0f), graph.px(10.0f), 0.92f, 8.2f, visage::Font::kRight,
                 graph.px(104.0f), amberColour());
        }
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const double x = -1.0 + 2.0 * static_cast<double>(u.x);
        const double wet =
            now.clipOn ? law::evalClipTransfer(x, now.clipMode, now.clipDriveDb, now.clipThreshDb, now.clipKnee) : x;
        const double y = x + (wet - x) * now.clipMix;
        char buf[64];
        std::snprintf(buf, sizeof buf, "in %+.2f  \xe2\x86\x92  out %+.2f", x, y);
        return std::string(buf);
    };

    // Graph 1: Full-size 24-Band Bark Masking Inspector
    auto& gBark = p.own<Graph>(ctx);
    gBark.setInsets(38.0f, 24.0f, 14.0f, 20.0f);
    gBark.setVisible(false);
    gBark.animate = [&ctx] { return ctx.model.sounding(); };
    p.place(gBark, kCentreX, hba::kit::kPlotTop, kCentreW, hba::kit::kPlotH);
    {
        auto h = hba::kit::handle(ctx.model, "Masking & Clip Tone", ParamId::clipMasking, ParamId::clipPostTilt);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{static_cast<float>(now.clipMasking),
                                 Axis{-6.0f, 6.0f}.unit(static_cast<float>(now.clipPostTiltDb))};
        };
        h.pick = [&ctx](visage::Point u) {
            const double tilt = std::clamp(static_cast<double>(Axis{-6.0f, 6.0f}.value(u.y)), -6.0, 6.0);
            ctx.model.set(ParamId::clipMasking, ctx.model.throughRoutes(ParamId::clipMasking, u.x));
            ctx.model.set(ParamId::clipPostTilt, ctx.model.throughRoutes(ParamId::clipPostTilt, tilt));
        };
        gBark.addHandle(std::move(h));
    }
    gBark.watch = [&ctx, pictured] {
        const bool active = ctx.model.sounding();
        return ctx.model.wiredKey() + pictured->key() + (active ? 1.0f : 0.0f) +
               (active ? static_cast<float>(ctx.model.visuals().engine.horizonSeq % 10000u) : 0.0f);
    };
    gBark.onPaint = [&ctx, pictured](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Axis bandAxis{0.0f, 24.0f};
        const Axis dbAxis{-78.0f, 0.0f};
        const std::vector<hba::kit::GridLine> xs{{0.0f, "20Hz", true},
                                                 {6.0f, "630", false},
                                                 {13.0f, "2k", false},
                                                 {19.0f, "5.3k", false},
                                                 {24.0f, "20k", true}};
        const std::vector<hba::kit::GridLine> ys{
            {-78.0f, "-78", false}, {-52.0f, "-52", false}, {-26.0f, "-26", false}, {0.0f, "0", true}};
        hba::kit::drawGrid(canvas, graph, bandAxis, xs, dbAxis, ys);
        hba::kit::drawCaption(canvas, graph, "24-BAND BARK MASKING  \xc2\xb7  EMERALD = MASKED");

        const auto& eng = ctx.model.visuals().engine;
        const bool sounding = ctx.model.sounding();
        const float gap = graph.px(3.0f);
        const float barW = std::max(3.0f, (graph.plotW() - gap * 23.0f) / 24.0f);
        const float yZero = graph.toY(0.0f);

        for (int b = 0; b < hba::dsp::kBarkCount; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const float x = graph.plotX() + static_cast<float>(b) * (barW + gap);
            if (sounding) {
                const float sigY = graph.toY(dbAxis.unit(std::clamp(eng.barkBandDb[ub], -78.0f, 0.0f)));
                const float mskY = graph.toY(dbAxis.unit(std::clamp(eng.barkMaskDb[ub], -78.0f, 0.0f)));
                const float headDb = eng.barkHeadroomDb[ub];
                canvas.setColor(t.inkA(0.22f));
                canvas.rectangle(x, sigY, barW, std::max(1.0f, yZero - sigY));

                unsigned col = maskColour();
                if (headDb < 0.0f)
                    col = hba::ui::colour::lerpArgb(amberColour(), t.alert, std::clamp(-headDb / 10.0f, 0.0f, 1.0f));
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.56f));
                canvas.rectangle(x, mskY, barW, std::max(1.0f, yZero - mskY));
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.96f));
                canvas.rectangle(x, mskY - graph.px(1.0f), barW, std::max(1.5f, graph.px(2.0f)));
            } else {
                const double athDb = hba::dsp::terhardtAthDbfs(hba::dsp::kBarkCentersHz[ub]);
                const float y = graph.toY(dbAxis.unit(std::clamp(static_cast<float>(athDb), -78.0f, 0.0f)));
                canvas.setColor(hba::ui::colour::withAlpha(maskColour(), 0.25f));
                canvas.rectangle(x, y, barW, std::max(1.0f, yZero - y));
            }
        }
        if (sounding) {
            char buf[48];
            std::snprintf(buf, sizeof buf, "TONALITY %.0f%%", static_cast<double>(eng.barkTonality * 100.0f));
            caps(canvas, ctx, buf, graph.plotX() + graph.plotW() - graph.px(108.0f), graph.plotY() + graph.px(6.0f),
                 graph.px(10.0f), 0.85f, 8.2f, visage::Font::kRight, graph.px(104.0f), maskColour());
        }
        (void)pictured;
    };
    gBark.describe = [&ctx](visage::Point u) {
        const int b = std::clamp(static_cast<int>(std::floor(u.x * 24.0f)), 0, 23);
        const auto ub = static_cast<std::size_t>(b);
        const auto& eng = ctx.model.visuals().engine;
        char buf[72];
        if (ctx.model.sounding())
            std::snprintf(buf, sizeof buf, "Bark %d (%s)  \xc2\xb7  Mask %.1f dB  \xc2\xb7  Headroom %+.1f dB", b + 1,
                          hzText(hba::dsp::kBarkCentersHz[ub]).c_str(), static_cast<double>(eng.barkMaskDb[ub]),
                          static_cast<double>(eng.barkHeadroomDb[ub]));
        else
            std::snprintf(buf, sizeof buf, "Bark %d (%s)  \xc2\xb7  ATH %.1f dBFS", b + 1,
                          hzText(hba::dsp::kBarkCentersHz[ub]).c_str(),
                          hba::dsp::terhardtAthDbfs(hba::dsp::kBarkCentersHz[ub]));
        return std::string(buf);
    };

    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Transfer", "Bark 24"}; }, [view] { return *view; },
        [view, &g, &gBark](int i) {
            *view = i;
            g.setVisible(i == 0);
            gBark.setVisible(i == 1);
            g.redraw();
            gBark.redraw();
        },
        10.5f, 10.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 112.0f, 4.0f, 112.0f, 20.0f);

    p.valueAt(ParamId::clipDrive, "DRIVE", 0, 0);
    p.valueAt(ParamId::clipThresh, "THRESHOLD", 1, 0);
    p.valueAt(ParamId::clipKnee, "KNEE", 0, 1);
    p.valueAt(ParamId::clipMasking, "MASKING", 1, 1);
    p.valueAt(ParamId::clipMix, "CLIP MIX", 0, 2);
    p.valueAt(ParamId::clipPostTilt, "CLIP TONE", 1, 2);
    return page;
}

std::unique_ptr<Page> limitPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "STAGE 4  \xc2\xb7  SAFETY LIMITER", [&ctx] {
        if (!flagOf(ctx, ParamId::limitOn))
            return std::string("Bypassed");
        const bool prec = choiceOf(ctx, ParamId::latencyMode) == static_cast<int>(LatencyMode::precision);
        const std::string mode = prec ? "4\xc3\x97" : "Direct";
        return (flagOf(ctx, ParamId::limAutoRel) ? "Adaptive " : "Manual ") + mode;
    });
    Page& p = *page;
    p.setRole("4x oversampled lookahead ceiling limiter with adaptive dual-stage release.");
    p.tokens(ParamId::latencyMode, "LATENCY MODE", 10.4f, 10.0f);
    p.toggle(ParamId::limitOn, "Enable Safety Limiter");
    p.toggle(ParamId::limAutoRel, "Adaptive dual-stage release");

    auto& g = p.display();
    g.setInsets(38.0f, 24.0f, 14.0f, 20.0f);
    const Axis relAxis{10.0f, 500.0f, true};
    {
        auto h = hba::kit::handle(ctx.model, "Release & Ceiling", ParamId::limRelease, ParamId::ceiling);
        h.follow = true;
        h.place = [pictured, relAxis](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{relAxis.unit(static_cast<float>(now.limReleaseMs)),
                                 kLimAxis.unit(static_cast<float>(now.ceilingDb))};
        };
        h.pick = [&ctx, relAxis](visage::Point u) {
            const double rel = std::clamp(static_cast<double>(relAxis.value(u.x)), 10.0, 500.0);
            const double ceil = std::clamp(static_cast<double>(kLimAxis.value(u.y)), -12.0, 0.0);
            ctx.model.set(ParamId::limRelease, ctx.model.throughRoutes(ParamId::limRelease, rel));
            ctx.model.set(ParamId::ceiling, ctx.model.throughRoutes(ParamId::ceiling, ceil));
        };
        g.addHandle(std::move(h));
    }

    const auto trace = std::make_shared<Trace>();
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [&ctx, pictured, trace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const std::vector<hba::kit::GridLine> xLines{
            {-36.0f, "-36", false}, {-24.0f, "-24", false}, {-12.0f, "-12", false}, {0.0f, "0", true}};
        const std::vector<hba::kit::GridLine> yLines{
            {-36.0f, "", false}, {-24.0f, "-24", false}, {-12.0f, "-12", false}, {0.0f, "0", true}};
        hba::kit::drawGrid(canvas, graph, kLimAxis, xLines, kLimAxis, yLines);
        hba::kit::drawCaption(canvas, graph,
                              now.precisionMode ? "LIMITER TRANSFER  \xc2\xb7  4\xc3\x97 OVERSAMPLED CEILING"
                                                : "LIMITER TRANSFER  \xc2\xb7  DIRECT 0-LATENCY CEILING");

        // Unity diagonal
        canvas.setColor(t.inkA(0.14f));
        canvas.segment(graph.toX(0.0f), graph.toY(0.0f), graph.toX(1.0f), graph.toY(1.0f), 1.0f, true);

        // Shaded ceiling safety zone above ceiling
        const float yCeil = graph.toY(kLimAxis.unit(static_cast<float>(now.ceilingDb)));
        if (now.limitOn) {
            canvas.setColor(hba::ui::colour::withAlpha(t.alert, 0.06f));
            canvas.rectangle(graph.plotX(), graph.plotY(), graph.plotW(), std::max(0.0f, yCeil - graph.plotY()));
            hline(canvas, graph.plotX(), yCeil, graph.plotW(), std::max(1.2f, graph.px(1.3f)),
                  hba::ui::colour::withAlpha(amberColour(), 0.78f));
        }

        trace->setTint(now.limitOn ? amberColour() : t.inkA(0.45f));
        trace->set(now.limiterTransferDb, kLimMinDb, kLimMaxDb);
        trace->draw(canvas, graph, Look::light, 0.0f, 0.96f);

        // Live gain-reduction bar along bottom of plot
        const float gr = std::clamp(ctx.model.visuals().gainReductionDb, 0.0f, 18.0f);
        const float barY = graph.plotY() + graph.plotH() - graph.px(12.0f);
        const float barW = graph.px(140.0f);
        const float barX = graph.plotX() + graph.plotW() - barW - graph.px(6.0f);
        caps(canvas, ctx, "GR", barX - graph.px(28.0f), barY - graph.px(2.0f), graph.px(10.0f), 0.55f, 8.0f,
             visage::Font::kRight, graph.px(24.0f));
        canvas.setColor(t.inkA(0.10f));
        canvas.rectangle(barX, barY, barW, graph.px(4.0f));
        canvas.setColor(amberColour());
        canvas.rectangle(barX, barY, barW * (gr / 18.0f), graph.px(4.0f));
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const double inDb = static_cast<double>(kLimAxis.value(u.x));
        const double outDb = now.limitOn ? law::limiterTransferDb(inDb, now.ceilingDb) : inDb;
        char buf[64];
        std::snprintf(buf, sizeof buf, "in %.1f dB  \xe2\x86\x92  out %.1f dB (GR -%.1f)", inDb, outDb,
                      std::max(0.0, inDb - outDb));
        return std::string(buf);
    };

    p.valueAt(ParamId::ceiling, "CEILING", 0, 0);
    p.valueAt(ParamId::limRelease, "RELEASE", 1, 0);
    p.valueAt(ParamId::limLink, "STEREO LINK", 0, 1);
    p.valueAt(ParamId::inputGain, "INPUT", 1, 1);
    p.valueAt(ParamId::outputGain, "OUTPUT", 0, 2);
    p.valueAt(ParamId::mix, "MIX", 1, 2);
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
        k(v.peakDbLeft)(v.peakDbRight)(v.inPeakDbLeft)(v.inPeakDbRight)(v.gainReductionDb)(static_cast<double>(
            v.latencySamples))(v.engine.chirpCrestReductionDb)(v.engine.clipShaveDb)(v.engine.momentaryLufs)(
            v.engine.shortTermLufs)(v.engine.integratedLufs)(v.engine.psrDb)(v.engine.active ? 1.0 : 0.0)(
            v.engine.autoGainDb)(ctx_.model.sampleRate())(ctx_.model.played(static_cast<int>(ParamId::ceiling)))(
            ctx_.model.get(ParamId::limitOn))(ctx_.model.get(ParamId::autoGain));
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const float lo = -60.0f, hi = 6.0f;
        const float x0 = ctx_.px(50.0f), x1 = width() - ctx_.px(10.0f);
        const auto xAt = [&](float db) { return x0 + (x1 - x0) * (std::clamp(db, lo, hi) - lo) / (hi - lo); };

        caps(canvas, ctx_, "LEVELS  \xc2\xb7  SAMPLE PEAK, STAGE REDUCTIONS & BS.1770-4", 0.0f, ctx_.px(4.0f),
             ctx_.px(12.0f), 0.5f, 8.2f);
        for (float db : {-60.0f, -48.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f}) {
            vline(canvas, xAt(db), ctx_.px(22.0f), ctx_.px(142.0f), 1.0f, t.inkA(db == 0.0f ? 0.2f : 0.06f));
            char buf[8];
            std::snprintf(buf, sizeof buf, "%.0f", static_cast<double>(db));
            text(canvas, ctx_, buf, xAt(db) - ctx_.px(16.0f), ctx_.px(166.0f), ctx_.px(32.0f), ctx_.px(12.0f), 8.2f,
                 0.4f, Weight::regular, visage::Font::kCenter);
        }

        const bool limiting = ctx_.model.get(ParamId::limitOn) >= 0.5f;
        const float ceiling = ctx_.model.played(static_cast<int>(ParamId::ceiling));
        if (limiting) {
            vline(canvas, xAt(ceiling), ctx_.px(22.0f), ctx_.px(142.0f), std::max(1.0f, ctx_.px(1.2f)),
                  t.accentA(0.65f));
        }

        const auto bar = [&](float y, float db, const char* label, bool output) {
            caps(canvas, ctx_, label, 0.0f, y + ctx_.px(1.0f), ctx_.px(10.0f), 0.5f, 7.8f);
            canvas.setColor(t.inkA(0.06f));
            canvas.rectangle(x0, y, x1 - x0, ctx_.px(9.0f));
            const bool over = output && db >= 0.0f;
            canvas.setColor(over ? t.alert : (output ? t.accentA(0.92f) : t.inkA(0.6f)));
            canvas.rectangle(x0, y, xAt(db) - x0, ctx_.px(9.0f));
        };
        bar(ctx_.px(28.0f), v.inPeakDbLeft, "IN L", false);
        bar(ctx_.px(42.0f), v.inPeakDbRight, "IN R", false);
        bar(ctx_.px(64.0f), v.peakDbLeft, "OUT L", true);
        bar(ctx_.px(78.0f), v.peakDbRight, "OUT R", true);

        const auto meterBar = [&](float y, float dbVal, float maxDb, const char* label, unsigned col) {
            caps(canvas, ctx_, label, 0.0f, y - ctx_.px(1.0f), ctx_.px(10.0f), 0.52f, 7.8f);
            canvas.setColor(t.inkA(0.06f));
            canvas.rectangle(x0, y, x1 - x0, ctx_.px(6.0f));
            canvas.setColor(col);
            canvas.rectangle(x0, y, (x1 - x0) * std::clamp(dbVal / maxDb, 0.0f, 1.0f), ctx_.px(6.0f));
        };
        meterBar(ctx_.px(104.0f), v.engine.chirpCrestReductionDb, 12.0f, "CHIRP", chirpColour());
        meterBar(ctx_.px(120.0f), v.engine.clipShaveDb, 18.0f, "SHAVE", amberColour());
        meterBar(ctx_.px(136.0f), v.gainReductionDb, 18.0f, "LIM GR", t.inkA(0.75f));

        char buf1[112];
        const double rate = ctx_.model.sampleRate();
        const auto fmtL = [](float val, char* dst, std::size_t cap) {
            if (val <= -70.0f)
                std::snprintf(dst, cap, "--");
            else
                std::snprintf(dst, cap, "%.1f", static_cast<double>(val));
        };
        char mBuf[12], sBuf[12], iBuf[12], pBuf[12];
        fmtL(v.engine.momentaryLufs, mBuf, sizeof mBuf);
        fmtL(v.engine.shortTermLufs, sBuf, sizeof sBuf);
        fmtL(v.engine.integratedLufs, iBuf, sizeof iBuf);
        if (v.engine.active)
            std::snprintf(pBuf, sizeof pBuf, "%.1f", static_cast<double>(std::max(v.engine.psrDb, 0.0f)));
        else
            std::snprintf(pBuf, sizeof pBuf, "--");
        std::snprintf(buf1, sizeof buf1, "M %s  \xc2\xb7  S %s  \xc2\xb7  I %s LUFS  \xc2\xb7  PSR %s DB", mBuf, sBuf,
                      iBuf, pBuf);
        caps(canvas, ctx_, buf1, 0.0f, ctx_.px(192.0f), ctx_.px(12.0f), 0.68f, 8.4f);

        char buf2[112];
        std::snprintf(buf2, sizeof buf2, "AUTO-GAIN %+.1f DB   \xc2\xb7   LATENCY %d SAMPLES (%.2f MS AT %.1f KHZ)",
                      static_cast<double>(v.engine.autoGainDb), v.latencySamples, 1000.0 * v.latencySamples / rate,
                      rate / 1000.0);
        caps(canvas, ctx_, buf2, 0.0f, ctx_.px(214.0f), ctx_.px(12.0f), 0.50f, 8.2f);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
};

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT  \xc2\xb7  LOUDNESS & ROUTING", [&ctx] {
        return flagOf(ctx, ParamId::delta) ? std::string("Delta") : std::string("Output");
    });
    Page& p = *page;
    p.setRole("Wet/dry balance, follower and Key glide.");
    p.tokens(ParamId::envSource, "FOLLOWER LISTENS TO", 11.0f, 12.0f);
    p.toggle(ParamId::mixLock, "Lock Mix across presets");
    p.leftValue(ParamId::glide, "KEY GLIDE", 170.0f);

    auto& levels = p.own<LevelPicture>(ctx);
    p.place(levels, kCentreX, 12.0f, kCentreW, 256.0f);

    p.valueAt(ParamId::mix, "MIX", 0, 0);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::inputGain, "INPUT", 0, 1);
    p.valueAt(ParamId::ceiling, "CEILING", 1, 1);
    p.valueAt(ParamId::envSens, "ENV SENS", 0, 2);
    p.valueAt(ParamId::motion, "MOTION", 1, 2);
    p.valueAt(ParamId::envAttack, "ENV ATK", 0, 3);
    p.valueAt(ParamId::envRelease, "ENV REL", 1, 3);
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
        addPage(chirpPage(ctx, pictured));
        addPage(multibandPage(ctx, pictured));
        addPage(clipPage(ctx, pictured));
        addPage(limitPage(ctx, pictured));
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

} // namespace cr::ui
