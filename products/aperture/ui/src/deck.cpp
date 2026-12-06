// SPDX-License-Identifier: AGPL-3.0-or-later
// Aperture's deck: five station pages in the studio's three-column grammar (choices left, the picture that is the
// control in the centre, compact values right), drawing exclusively from ap/space.h:
//   - Envelope (Dark Velvet Noise contour & exact boxcar darkness spectrum, Choke door, Pre-Delay, Balance)
//   - Space    (8-line Kronecker FDN coprime tap map & RT60 law, Doppler wall inertia, Chorus, Freeze)
//   - Shimmer  (DAFx-26 nonlinear shimmer interval, exact Drive transfer curve, Passive Energy Tank readout)
//   - Tone     (exact bilinear LR4 HP + SVF LP + 1 kHz Tilt response, Mono Sub Shield, Width, Transient Shield)
//   - Output   (IN/OUT sample peak meters, Limiter GR, Ducking envelope, Latency, Voicing glide)
// Followed by the four Motion modulators, the 32-slot Matrix (with via), Responses, and the Library.
#include "panels.h"
#include "pictures.h"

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

namespace ap::ui {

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

std::unique_ptr<Page> envelopePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "ENVELOPE  \xc2\xb7  DARK VELVET NOISE", [&ctx] {
        const float sh = ctx.model.get(ParamId::shape);
        return sh > 0.25f ? std::string("Suction") : (sh < -0.25f ? std::string("Decay") : std::string("Plate"));
    });
    Page& p = *page;
    p.setRole("Non-exponential velvet chamber: morphs from tight decay to reverse suction.");
    p.tokens(ParamId::midiDoor, "MIDI DOOR", 11.0f, 12.0f);
    p.toggle(ParamId::dvnSync, "Sync window to tempo");
    p.toggle(ParamId::preDelaySync, "Sync pre-delay");

    auto& beatWin = p.own<hba::kit::Chooser>(ctx, ParamId::dvnBeats, "WINDOW");
    auto& beatPre = p.own<hba::kit::Chooser>(ctx, ParamId::preDelayBeats, "PRE-DELAY");
    beatWin.setRelevant([&ctx] { return flagOf(ctx, ParamId::dvnSync); });
    beatPre.setRelevant([&ctx] { return flagOf(ctx, ParamId::preDelaySync); });
    p.onLayout = [&p, &beatWin, &beatPre] {
        const float half = (hba::kit::kLeftW - 16.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        beatWin.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        beatPre.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };

    const auto view = std::make_shared<int>(0); // 0 = Contour, 1 = Darkness spectrum
    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Contour", ParamId::dvnLength, ParamId::shape);
        h.follow = true;
        const Axis lenAxis{60.0f, 2000.0f, true};
        h.place = [pictured, lenAxis](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{lenAxis.unit(static_cast<float>(now.dvnLengthSec * 1000.0)),
                                 std::clamp(0.5f + 0.44f * static_cast<float>(now.shape), 0.06f, 0.94f)};
        };
        h.pick = [&ctx, lenAxis](visage::Point u) {
            const double ms = static_cast<double>(lenAxis.value(u.x));
            const double sh = std::clamp((static_cast<double>(u.y) - 0.5) / 0.44, -1.0, 1.0);
            ctx.model.set(ParamId::dvnLength, ctx.model.throughRoutes(ParamId::dvnLength, ms));
            ctx.model.set(ParamId::shape, ctx.model.throughRoutes(ParamId::shape, sh));
        };
        g.addHandle(std::move(h));
    }

    auto& gDark = p.own<Graph>(ctx);
    gDark.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    gDark.setVisible(false);
    p.place(gDark, kCentreX, hba::kit::kPlotTop, kCentreW, hba::kit::kPlotH);
    {
        auto h = hba::kit::handle(ctx.model, "Darkness", ParamId::darkness, ParamId::dvnDensity);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{static_cast<float>(now.darkness), static_cast<float>(now.density)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::darkness, ctx.model.throughRoutes(ParamId::darkness, u.x));
            ctx.model.set(ParamId::dvnDensity, ctx.model.throughRoutes(ParamId::dvnDensity, u.y));
        };
        gDark.addHandle(std::move(h));
    }

    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Contour", "Darkness"}; }, [view] { return *view; },
        [view, &g, &gDark](int i) {
            *view = i;
            g.setVisible(i == 0);
            gDark.setVisible(i == 1);
            g.redraw();
            gDark.redraw();
        },
        10.5f, 10.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 156.0f, 4.0f, 156.0f, 20.0f);

    const auto traces = std::make_shared<std::array<Trace, 2>>();
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const Axis uAxis{0.0f, 1.0f};
        const std::vector<hba::kit::GridLine> xs{{0.0f, "0%", true}, {0.5f, "50%", false}, {1.0f, "100%", true}};
        const std::vector<hba::kit::GridLine> ys{{0.0f, "0", true}, {0.5f, "50%", false}, {1.0f, "100%", true}};
        hba::kit::drawGrid(canvas, graph, uAxis, xs, Axis{0.0f, 1.08f}, ys);
        hba::kit::drawCaption(canvas, graph, "DVN CONTOUR  \xc2\xb7  128 PULSES");

        const double active = dvnActivePulses(now.density);
        const float yZero = graph.toY(0.0f);
        const float barW = std::max(1.0f, graph.px(1.2f + 2.2f * static_cast<float>(now.darkness)));
        for (std::size_t i = 0; i < kDvnPulseCount; ++i) {
            const double pres = std::clamp(active - static_cast<double>(i), 0.0, 1.0);
            if (pres <= 0.02)
                continue;
            const auto& pulse = kDvnTable[i];
            const double c = dvnContour(pulse.normTime, now.shape);
            const float x = graph.toX(static_cast<float>(pulse.normTime));
            const float yTop = graph.toY(std::clamp(static_cast<float>(c) / 1.08f, 0.0f, 1.0f));
            canvas.setColor(hba::ui::colour::withAlpha(dvnColour(), static_cast<float>(pres) * 0.45f));
            canvas.rectangle(x - barW * 0.5f, yTop, barW, std::max(1.0f, yZero - yTop));
        }
        Curve contour{};
        for (int i = 0; i < kCurvePoints; ++i) {
            const double u = static_cast<double>(i) / static_cast<double>(kCurvePoints - 1);
            contour[static_cast<std::size_t>(i)] = static_cast<float>(dvnContour(u, now.shape));
        }
        (*traces)[0].setTint(dvnColour());
        (*traces)[0].set(contour, 0.0f, 1.08f);
        (*traces)[0].draw(canvas, graph, Look::light, 0.0f, 0.95f);
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        char buf[64];
        const double tMs = static_cast<double>(u.x) * now.dvnLengthSec * 1000.0;
        const double c = dvnContour(static_cast<double>(u.x), now.shape);
        std::snprintf(buf, sizeof buf, "%.0f ms  \xc2\xb7  contour %.0f%%", tMs, c * 100.0);
        return std::string(buf);
    };

    gDark.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    gDark.onPaint = [pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, toneDbLines());
        hba::kit::drawCaption(canvas, graph, "BOXCAR SPECTRUM  \xc2\xb7  SINC ROLLOFF");
        (*traces)[1].setTint(dvnColour());
        (*traces)[1].set(now.dvnSpecDb, kFloorDb, kCeilingDb);
        (*traces)[1].draw(canvas, graph, Look::light, dbUnit(kFloorDb), 0.95f);
    };
    gDark.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        char buf[64];
        const auto i = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(u.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(now.dvnSpecDb[i]));
        return hzText(static_cast<double>(gridHz(static_cast<int>(i)))) + buf;
    };

    auto& winVal = p.valueAt(ParamId::dvnLength, "WINDOW", 0, 0);
    p.valueAt(ParamId::shape, "SHAPE", 1, 0);
    p.valueAt(ParamId::darkness, "DARKNESS", 0, 1);
    p.valueAt(ParamId::dvnDensity, "DENSITY", 1, 1);
    auto& preVal = p.valueAt(ParamId::preDelay, "PRE-DELAY", 0, 2);
    p.valueAt(ParamId::chokeTime, "DOOR", 1, 2);
    p.valueAt(ParamId::balance, "BALANCE", 0, 3);
    winVal.setRelevant([&ctx] { return !flagOf(ctx, ParamId::dvnSync); });
    preVal.setRelevant([&ctx] { return !flagOf(ctx, ParamId::preDelaySync); });
    return page;
}

std::unique_ptr<Page> spacePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(
        ctx,
        "SPACE  \xc2\xb7  8\xc3\x97"
        "8 KRONECKER FDN",
        [&ctx] { return flagOf(ctx, ParamId::freeze) ? std::string("Frozen") : choiceText(ctx, ParamId::geometry); });
    Page& p = *page;
    p.setRole("Four 8-line acoustic geometries with Givens scattering and Jot Decay Tilt.");
    p.tokens(ParamId::geometry, "GEOMETRY", 10.6f, 9.0f);
    p.toggle(ParamId::freeze, "Freeze chamber cloud");

    const auto view = std::make_shared<int>(0); // 0 = Delay Lines, 1 = Jot Decay EQ
    const Axis sizeAxis{0.20f, 3.00f, true};
    const Axis decAxis{150.0f, 24000.0f, true};
    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Chamber Geometry", ParamId::size, ParamId::decay);
        h.follow = true;
        h.place = [pictured, sizeAxis, decAxis](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{sizeAxis.unit(static_cast<float>(now.size)),
                                 decAxis.unit(static_cast<float>(now.decaySec * 1000.0))};
        };
        h.pick = [&ctx, sizeAxis, decAxis](visage::Point u) {
            ctx.model.set(ParamId::size, ctx.model.throughRoutes(ParamId::size, sizeAxis.value(u.x)));
            ctx.model.set(ParamId::decay, ctx.model.throughRoutes(ParamId::decay, decAxis.value(u.y)));
        };
        g.addHandle(std::move(h));
    }

    auto& gEq = p.own<Graph>(ctx);
    gEq.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    gEq.setVisible(false);
    p.place(gEq, kCentreX, hba::kit::kPlotTop, kCentreW, hba::kit::kPlotH);
    {
        auto h = hba::kit::handle(ctx.model, "Decay Tilt", ParamId::decayTilt, ParamId::decay);
        h.follow = true;
        h.place = [pictured, decAxis](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{std::clamp(0.5f + 0.44f * static_cast<float>(now.decayTilt), 0.06f, 0.94f),
                                 decAxis.unit(static_cast<float>(now.decaySec * 1000.0))};
        };
        h.pick = [&ctx, decAxis](visage::Point u) {
            const double tilt = std::clamp((static_cast<double>(u.x) - 0.5) / 0.44, -1.0, 1.0);
            ctx.model.set(ParamId::decayTilt, ctx.model.throughRoutes(ParamId::decayTilt, tilt));
            ctx.model.set(ParamId::decay, ctx.model.throughRoutes(ParamId::decay, decAxis.value(u.y)));
        };
        gEq.addHandle(std::move(h));
    }

    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Lines", "Decay EQ"}; }, [view] { return *view; },
        [view, &g, &gEq](int i) {
            *view = i;
            g.setVisible(i == 0);
            gEq.setVisible(i == 1);
            g.redraw();
            gEq.redraw();
        },
        10.5f, 10.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 148.0f, 4.0f, 148.0f, 20.0f);

    const auto traces = std::make_shared<std::array<Trace, 2>>();
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [&ctx, pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const auto& geomMs = fdnGeometryMs(now.geometry);
        const float maxMs = now.geometry == FdnGeometry::cathedral ? 460.0f : 300.0f;
        const Axis msAxis{0.0f, maxMs};
        const std::vector<hba::kit::GridLine> xs{
            {0.0f, "0", true},
            {maxMs * 0.25f, std::to_string(static_cast<int>(maxMs * 0.25f)) + "m", false},
            {maxMs * 0.50f, std::to_string(static_cast<int>(maxMs * 0.50f)) + "m", false},
            {maxMs * 0.75f, std::to_string(static_cast<int>(maxMs * 0.75f)) + "m", false},
            {maxMs, std::to_string(static_cast<int>(maxMs)) + "m", true}};
        const std::vector<hba::kit::GridLine> ys{{0.0f, "0", true}, {0.5f, "0.5", false}, {1.0f, "1.0", true}};
        hba::kit::drawGrid(canvas, graph, msAxis, xs, Axis{0.0f, 1.08f}, ys);
        hba::kit::drawCaption(canvas, graph, "8 FDN DELAY LINES  \xc2\xb7  LOOP GAIN");

        const float yZero = graph.toY(0.0f);
        for (std::size_t i = 0; i < kFdnLines; ++i) {
            const double delayMs = std::max(2.5, geomMs[i] * now.size);
            const double fb = fdnLineFeedbackGain(delayMs * 0.001, now.decaySec, now.freeze);
            const float x = graph.toX(msAxis.unit(static_cast<float>(delayMs)));
            const float yTop = graph.toY(std::clamp(static_cast<float>(fb) / 1.08f, 0.0f, 1.0f));
            const float w = std::max(2.0f, graph.px(4.5f));
            canvas.setColor(hba::ui::colour::withAlpha(fdnColour(), 0.30f + 0.55f * static_cast<float>(now.diffusion)));
            canvas.rectangle(x - w * 0.5f, yTop, w, std::max(1.0f, yZero - yTop));
            canvas.setColor(fdnColour());
            canvas.circle(x - graph.px(2.5f), yTop - graph.px(2.5f), graph.px(5.0f));
        }
        Curve rt{};
        for (int i = 0; i < kCurvePoints; ++i) {
            const double sec =
                static_cast<double>(i) / static_cast<double>(kCurvePoints - 1) * static_cast<double>(maxMs) * 0.001;
            rt[static_cast<std::size_t>(i)] = static_cast<float>(fdnEnvelopeAt(sec, now.decaySec, now.freeze));
        }
        (*traces)[0].setTint(fdnColour());
        (*traces)[0].set(rt, 0.0f, 1.08f);
        (*traces)[0].draw(canvas, graph, Look::light, -1.0f, 0.8f);

        const float vel = ctx.model.visuals().engine.wallVelocity;
        if (std::abs(vel) > 0.03f) {
            char buf[48];
            std::snprintf(buf, sizeof buf, "WALL DOPPLER %+.0f%%", static_cast<double>(vel * 100.0f));
            caps(canvas, ctx, buf, graph.plotX() + graph.plotW() - graph.px(120.0f), graph.plotY() + graph.px(4.0f),
                 graph.px(10.0f), 0.9f, 8.0f, visage::Font::kRight, graph.px(116.0f), t.accent);
        }
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        char buf[64];
        const double maxMs = now.geometry == FdnGeometry::cathedral ? 460.0 : 300.0;
        const double ms = static_cast<double>(u.x) * maxMs;
        const double gVal = fdnLineFeedbackGain(ms * 0.001, now.decaySec, now.freeze);
        std::snprintf(buf, sizeof buf, "%.1f ms  \xc2\xb7  loop gain %.3f", ms, gVal);
        return std::string(buf);
    };

    gEq.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    gEq.onPaint = [pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const Axis rtAxis{0.10f, 24.0f, true};
        const std::vector<hba::kit::GridLine> ys{{0.15f, "0.15s", false},
                                                 {0.5f, "0.5s", false},
                                                 {2.0f, "2s", true},
                                                 {6.0f, "6s", false},
                                                 {24.0f, "24s", true}};
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), rtAxis, ys);
        hba::kit::drawCaption(canvas, graph, "JOT MULTIBAND RT60  \xc2\xb7  DECAY TILT");

        Curve logRt{};
        for (int i = 0; i < kCurvePoints; ++i)
            logRt[static_cast<std::size_t>(i)] = rtAxis.unit(now.rt60Hz[static_cast<std::size_t>(i)]);
        (*traces)[1].setTint(fdnColour());
        (*traces)[1].set(logRt, 0.0f, 1.0f);
        (*traces)[1].draw(canvas, graph, Look::light, 0.0f, 0.95f);
    };
    gEq.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        char buf[64];
        const auto i = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(u.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        std::snprintf(buf, sizeof buf, "  RT60 %s", timeText(static_cast<double>(now.rt60Hz[i])).c_str());
        return hzText(static_cast<double>(gridHz(static_cast<int>(i)))) + buf;
    };

    p.valueAt(ParamId::size, "SIZE", 0, 0);
    p.valueAt(ParamId::decay, "DECAY", 1, 0);
    p.valueAt(ParamId::decayTilt, "DECAY TILT", 0, 1);
    p.valueAt(ParamId::diffusion, "DIFFUSION", 1, 1);
    p.valueAt(ParamId::doppler, "DOPPLER", 0, 2);
    p.valueAt(ParamId::modDepth, "CHORUS", 1, 2);
    p.valueAt(ParamId::modRate, "RATE", 0, 3);
    return page;
}

std::unique_ptr<Page> shimmerPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "SHIMMER  \xc2\xb7  NONLINEAR LOOP",
                                       [&ctx] { return choiceText(ctx, ParamId::shimmerShift); });
    Page& p = *page;
    p.setRole("In-loop quadrature shimmer and drive bounded by a passive energy tank.");
    p.tokens(ParamId::shimmerShift, "INTERVAL", 11.2f, 11.0f);

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);
    {
        auto h = hba::kit::handle(ctx.model, "Shimmer & Drive", ParamId::shimmer, ParamId::drive);
        h.follow = true;
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{static_cast<float>(now.shimmer), static_cast<float>(now.drive)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::shimmer, ctx.model.throughRoutes(ParamId::shimmer, u.x));
            ctx.model.set(ParamId::drive, ctx.model.throughRoutes(ParamId::drive, u.y));
        };
        g.addHandle(std::move(h));
    }

    const auto trace = std::make_shared<Trace>();
    g.watch = [&ctx, pictured] {
        return ctx.model.wiredKey() + pictured->key() + ctx.model.get(ParamId::shimmerShift) * 5.0f;
    };
    g.onPaint = [&ctx, pictured, trace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const Axis bi{-1.0f, 1.0f};
        const std::vector<hba::kit::GridLine> lines{{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "+1", false}};
        hba::kit::drawGrid(canvas, graph, bi, lines, bi, lines);
        hba::kit::drawCaption(canvas, graph, "NONLINEAR TRANSFER  \xc2\xb7  PASSIVE ENERGY TANK");

        // Linear unity diagonal reference
        canvas.setColor(t.inkA(0.14f));
        canvas.segment(graph.toX(0.0f), graph.toY(0.0f), graph.toX(1.0f), graph.toY(1.0f), 1.0f, true);

        // Exact evalBusDrive transfer curve
        const unsigned col = hba::ui::colour::lerpArgb(dvnColour(), shimmerColour(), static_cast<float>(now.shimmer));
        trace->setTint(col);
        trace->set(now.driveTransfer, -1.0f, 1.0f);
        trace->draw(canvas, graph, Look::light, -1.0f, 0.95f);

        // Passive energy tank status bar along bottom of plot
        const float tank = std::clamp(ctx.model.visuals().engine.tankGain, 0.0f, 1.0f);
        const float barY = graph.plotY() + graph.plotH() - graph.px(12.0f);
        const float barW = graph.px(132.0f);
        const float barX = graph.plotX() + graph.plotW() - barW - graph.px(6.0f);
        caps(canvas, ctx, "TANK", barX - graph.px(36.0f), barY - graph.px(2.0f), graph.px(10.0f), 0.5f, 8.0f,
             visage::Font::kRight, graph.px(32.0f));
        canvas.setColor(t.inkA(0.10f));
        canvas.rectangle(barX, barY, barW, graph.px(4.0f));
        canvas.setColor(fdnColour());
        canvas.rectangle(barX, barY, barW * tank, graph.px(4.0f));
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const double x = -1.0 + 2.0 * static_cast<double>(u.x);
        const double y = evalBusDrive(x, now.drive);
        char buf[64];
        std::snprintf(buf, sizeof buf, "in %+.2f  \xe2\x86\x92  out %+.2f", x, y);
        return std::string(buf);
    };

    p.valueAt(ParamId::shimmer, "SHIMMER", 0, 0);
    p.valueAt(ParamId::shimmerSpread, "SPREAD", 1, 0);
    p.valueAt(ParamId::drive, "DRIVE", 0, 1);
    p.valueAt(ParamId::diffusion, "DIFFUSION", 1, 1);
    p.valueAt(ParamId::motion, "MOTION", 0, 2);
    return page;
}

std::unique_ptr<Page> tonePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "TONE  \xc2\xb7  GUARDRAILS", [&ctx] {
        return flagOf(ctx, ParamId::subLock) ? std::string("Sub Shield") : std::string("Full Stereo");
    });
    Page& p = *page;
    p.setRole("Wet-tail LR4 high-pass, air damping, 1 kHz tilt, Sub and Transient Shield.");
    p.toggle(ParamId::subLock, "Mono Sub Shield (LR4)");

    auto& g = p.display();
    g.setInsets(36.0f, 24.0f, 12.0f, 20.0f);

    // Handle 1: Low Cut (Mono Below) x Transient Shield
    {
        auto h = hba::kit::handle(ctx.model, "Low Cut", ParamId::lowCut, ParamId::shield);
        h.follow = true;
        h.place = [&ctx, pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const float db = static_cast<float>(wetToneDb(
                now.lowCutHz, played ? ctx.model.playedParams() : ctx.model.restParams(), ctx.model.sampleRate()));
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.lowCutHz)), dbUnit(db)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 20.0, 800.0);
            ctx.model.set(ParamId::lowCut, ctx.model.throughRoutes(ParamId::lowCut, hz));
        };
        g.addHandle(std::move(h));
    }
    // Handle 2: High Damp x Tilt
    {
        auto h = hba::kit::handle(ctx.model, "High Damp", ParamId::highCut, ParamId::tilt);
        h.follow = true;
        h.place = [&ctx, pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const float db = static_cast<float>(wetToneDb(
                now.highCutHz, played ? ctx.model.playedParams() : ctx.model.restParams(), ctx.model.sampleRate()));
            return visage::Point{kFreqAxis.unit(static_cast<float>(now.highCutHz)), dbUnit(db)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double hz = std::clamp(static_cast<double>(kFreqAxis.value(u.x)), 800.0, 20000.0);
            const double tilt = std::clamp((static_cast<double>(u.y) - 0.5) * 24.0, -12.0, 12.0);
            ctx.model.set(ParamId::highCut, ctx.model.throughRoutes(ParamId::highCut, hz));
            ctx.model.set(ParamId::tilt, ctx.model.throughRoutes(ParamId::tilt, tilt));
        };
        g.addHandle(std::move(h));
    }

    const auto traces = std::make_shared<std::array<Trace, 3>>();
    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [&ctx, pictured, traces](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, toneDbLines());
        hba::kit::drawCaption(canvas, graph, "WET TONE RESPONSE  \xc2\xb7  LR4 HP + SVF LP + 1 KHZ TILT");

        // Mono Sub Shield zone shading below lowCut
        if (now.subLock) {
            const float cutX = graph.toX(kFreqAxis.unit(static_cast<float>(now.lowCutHz)));
            canvas.setColor(hba::ui::colour::withAlpha(dvnColour(), 0.08f));
            canvas.rectangle(graph.plotX(), graph.plotY(), std::max(0.0f, cutX - graph.plotX()), graph.plotH());
            vline(canvas, cutX, graph.plotY(), graph.plotH(), std::max(1.0f, graph.px(1.0f)),
                  hba::ui::colour::withAlpha(dvnColour(), 0.45f));
            caps(canvas, ctx, "MONO SUB", graph.plotX() + graph.px(36.0f), graph.plotY() + graph.px(6.0f),
                 graph.px(10.0f), 0.78f, 8.0f, visage::Font::kLeft, 0.0f, dvnColour());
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

        (*traces)[0].setTint(dvnColour());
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

    p.valueAt(ParamId::lowCut, "MONO BELOW", 0, 0);
    p.valueAt(ParamId::highCut, "HIGH DAMP", 1, 0);
    p.valueAt(ParamId::tilt, "TILT", 0, 1);
    p.valueAt(ParamId::width, "WIDTH", 1, 1);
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

        // Duck attenuation meter
        caps(canvas, ctx_, "DUCK", 0.0f, ctx_.px(121.0f), ctx_.px(10.0f), 0.5f, 8.0f);
        const float ducked = std::clamp(1.0f - v.engine.duckGain, 0.0f, 1.0f);
        canvas.setColor(t.inkA(0.06f));
        canvas.rectangle(x0, ctx_.px(120.0f), x1 - x0, ctx_.px(6.0f));
        canvas.setColor(fdnColour());
        canvas.rectangle(x0, ctx_.px(120.0f), (x1 - x0) * ducked, ctx_.px(6.0f));

        // Limiter gain reduction meter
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
             limiting ? "LIMITER ON: LOOK-AHEAD PEAK LIMITER AT THE CEILING"
                      : "LIMITER OFF: SOFT CLIP SAFETY FROM +6 DBFS",
             0.0f, ctx_.px(230.0f), ctx_.px(12.0f), 0.4f, 8.5f);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
};

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT  \xc2\xb7  DUCKING", [] { return std::string("Output"); });
    Page& p = *page;
    p.setRole("Wet/dry mix, sidechain ducking, look-ahead peak limiter, and Key glide.");
    p.tokens(ParamId::envSource, "FOLLOWER LISTENS TO", 11.2f, 12.0f);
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
        auto pictured = std::make_shared<Pictured>(ctx);
        pages_.push_back(envelopePage(ctx, pictured));
        pages_.push_back(spacePage(ctx, pictured));
        pages_.push_back(shimmerPage(ctx, pictured));
        pages_.push_back(tonePage(ctx, pictured));
        pages_.push_back(outputPage(ctx));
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

} // namespace ap::ui
