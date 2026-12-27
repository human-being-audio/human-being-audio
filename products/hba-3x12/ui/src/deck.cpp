// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "arp_rhythm.h"
#include "panels.h"

#include "hba/dsp/ensemble_space.h"
#include "hx/filter_law.h"
#include "hx/engine.h"
#include "hx/shaper_law.h"
#include "hx/spectrum.h"
#include "hx/vowel.h"

#include <hba/dsp/picture_grid.h>
#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/motion_pages.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace hx::ui {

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

std::string filterShapeLabel(FilterModel m) {
    switch (m) {
    case FilterModel::sineLp24:
        return "SINE FB";
    case FilterModel::compLp24:
        return "SATURATION";
    case FilterModel::edgeLp24:
        return "EDGE SHELF";
    case FilterModel::morph12:
        return "LP·NOTCH·HP";
    case FilterModel::diode18:
        return "DIODE BIAS";
    case FilterModel::phaseWarp:
        return "PHASER MIX";
    case FilterModel::combPos:
    case FilterModel::combNeg:
        return "COMB DAMP";
    case FilterModel::bp24:
    case FilterModel::hp24:
    case FilterModel::bypass:
    case FilterModel::count:
    default:
        return "SHAPE";
    }
}

// All handles use the same normalisation and route inversion as the tapes.
void xy(Graph& g, Context& ctx, const char* name, ParamId a, ParamId b) {
    Graph::Handle h;
    h.name = name;
    h.x = static_cast<int>(a);
    h.y = static_cast<int>(b);
    h.place = [&ctx, a, b](bool played) {
        const auto& p = played ? ctx.model.playedParams() : ctx.model.restParams();
        return visage::Point{toNormalized(spec(a), p[a]), toNormalized(spec(b), p[b])};
    };
    h.pick = [&ctx, a, b](visage::Point u) {
        ctx.model.set(a, ctx.model.throughRoutes(a, fromNormalized(spec(a), u.x)));
        ctx.model.set(b, ctx.model.throughRoutes(b, fromNormalized(spec(b), u.y)));
    };
    g.addHandle(std::move(h));
}

// Where a page's pictures end in a deck grown for fingers: as far from its foot as the design has them.
float deckFoot(const Page& page, const Context& ctx) {
    return page.height() - ctx.footPx(hba::kit::kDeckH - kPlotTop - kPlotH);
}

// The filters and the Shaper between them share a station's tab in a narrow window.
void filterTabs(Context& ctx, Page& page) {
    constexpr int kFirst = static_cast<int>(Focus::filter1);
    page.setNarrowTabs(
        {"FILTER 1", "SHAPER", "FILTER 2"}, [&ctx] { return static_cast<int>(ctx.focus) - kFirst; },
        [&ctx](int tab) { ctx.setFocus(static_cast<Focus>(kFirst + tab)); }, "Filters");
}

std::unique_ptr<Page> clockPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "HARMONIC CLOCKS", [] { return std::string("Timing"); });
    auto& p = *page;
    p.setRole("Drag across for Shear, up for Split. Colour marks where a pair drops to half power or less at ¼ bar.");
    for (const char* part : {"Rates", "Gains", "Shear", "Tune"})
        p.group(part);
    p.leftValue(ParamId::focus, "FOCUS");
    p.leftValue(ParamId::detune, "FREE DETUNE");
    p.group("Shear");
    // Placed, not the page's display(): in a narrow window the picture is the stage's ribbons.
    auto& g = p.own<Graph>(ctx);
    g.setName("Shear and Split");
    g.plotOnly = true;
    p.place(g, kCentreX, kPlotTop, kCentreW, kPlotH);
    p.toFoot(g);
    g.setInsets(42, 30, 24, 24);
    xy(g, ctx, "Shear · Split", ParamId::shear, ParamId::split);
    g.animate = {};
    g.watch = [&ctx] {
        Key k;
        const auto values = ctx.model.playedParams();
        k.add(values[ParamId::shear]);
        k.add(values[ParamId::split]);
        for (const auto id : kRateIds)
            k.add(values[id]);
        return k.asFloat();
    };
    struct Map {
        std::array<Trace, 3> contours;
        std::array<int, 3> rates{-1, -1, -1};
    };
    g.onPaint = [&ctx, map = std::make_shared<Map>()](visage::Canvas& canvas, Graph& graph) {
        const auto set = ctx.model.playedParams();
        const auto& t = ctx.theme;
        // In a narrow window the group over it has the rest of its name.
        hba::kit::drawCaption(canvas, graph, ctx.narrow ? "¼ BAR" : "SHEAR  /  SPLIT    ·    ¼ BAR");
        const float split = set[ParamId::split];
        const float shear = set[ParamId::shear];
        for (std::size_t b = 0; b < kRateIds.size(); ++b) {
            const int rate = static_cast<int>(std::lround(set[kRateIds[b]]));
            auto& line = map->contours[b];
            if (map->rates[b] != rate) {
                map->rates[b] = rate;
                std::array<float, 513> region{};
                for (std::size_t j = 0; j < region.size(); ++j) {
                    const double bend = double(j) / 256. - 1.;
                    region[j] = static_cast<float>(halfPowerSplit(beatPhase(.25, rate, bend)));
                }
                line.set(region, 0, 1);
                line.setTint(bandInk(b));
            }
            line.draw(canvas, graph, Look::light, 1.f, .74f);
            const auto gain = clockPair(beatPhase(.25, rate, shear), split).magnitude();
            const float x = graph.toX(1) - ctx.px(174.f - 64.f * static_cast<float>(b));
            const std::string value =
                gain < .0001 ? "<−80" : std::to_string(static_cast<int>(std::round(20. * std::log10(gain))));
            tabular(canvas, ctx, value + " dB", x, ctx.px(1), ctx.px(13), 10, .94f, Weight::medium,
                    visage::Font::kRight, ctx.px(46), bandInk(b));
        }
        const bool low = graph.plotH() < ctx.px(60);
        hba::kit::drawGrid(canvas, graph, Axis{-1, 1}, {{-1, "LATE"}, {0, "EVEN", true}, {1, "EARLY"}}, Axis{0, 1},
                           {{0, "FREE"}, {.5f, low ? "" : "50%"}, {1, "LOCK"}});
        vline(canvas, graph.toX(.5f + .5f * shear), graph.plotY(), graph.plotH(), ctx.px(1), t.inkA(.54f));
        hline(canvas, graph.plotX(), graph.toY(split), graph.plotW(), ctx.px(1), t.inkA(.42f));
    };
    p.valueAt(ParamId::shear, "SHEAR", 0, 0);
    p.valueAt(ParamId::split, "SPLIT", 1, 0);
    constexpr std::array rate{"LOW RATE", "MID RATE", "HIGH RATE"};
    constexpr std::array gain{"LOW GAIN", "MID GAIN", "HIGH GAIN"};
    for (std::size_t b = 0; b < 3; ++b) {
        p.group("Rates");
        p.valueAt(kRateIds[b], rate[b], 0, static_cast<int>(b + 1));
        p.group("Gains");
        p.valueAt(kGainIds[b], gain[b], 1, static_cast<int>(b + 1));
    }
    return page;
}

std::unique_ptr<Page> oscillatorsPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ADDITIVE PAIR", [] { return std::string("Oscillators"); });
    auto& p = *page;
    p.setRole("Move each spectrum from sine through saw and hollow to bell.");
    for (const char* part : {"Shape", "Level", "Pitch"})
        p.group(part);
    p.leftValue(ParamId::oscAOctave, "A OCTAVE");
    p.group("Level");
    p.leftValue(ParamId::subLevel, "SUB ANCHOR");
    auto& g = p.display();
    g.setName("Shapes of both oscillators");
    g.plotOnly = true;
    g.setInsets(38, 30, 24, 24);
    xy(g, ctx, "Shape A · B", ParamId::oscAShape, ParamId::oscBShape);
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        for (const auto id : {ParamId::oscAShape, ParamId::oscBShape, ParamId::oscALevel, ParamId::oscBLevel})
            k.add(ctx.model.get(id));
        return k.asFloat();
    };
    g.onPaint = [&ctx, traces = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& canvas, Graph& graph) {
        const auto set = ctx.model.playedParams();
        hba::kit::drawCaption(canvas, graph, "A  /  B    ·    ONE CYCLE BEFORE DETUNE");
        const std::vector<hba::kit::GridLine> stops{{0, "SINE"}, {1.0f / 3, "SAW"}, {2.0f / 3, "HOLLOW"}, {1, "BELL"}};
        hba::kit::drawGrid(canvas, graph, Axis{}, stops, Axis{}, {});
        for (std::size_t layer = 0; layer < 2; ++layer) {
            const auto shape = set[layer == 0 ? ParamId::oscAShape : ParamId::oscBShape];
            const auto gain = set[layer == 0 ? ParamId::oscALevel : ParamId::oscBLevel];
            std::array<float, 513> wave{};
            for (std::size_t i = 0; i < wave.size(); ++i) {
                const double angle = hba::dsp::kTwoPi * static_cast<double>(i) / 512.0;
                const double step = 2 * std::cos(angle);
                double z = 0.0, y = std::sin(angle), sample = 0.0;
                for (int n = 1; n <= kHarmonics; ++n) {
                    sample += partialGain(shape, n) * y;
                    const double next = step * y - z;
                    z = y;
                    y = next;
                }
                wave[i] = static_cast<float>(sample) * gain;
            }
            Trace& trace = (*traces)[layer];
            trace.set(wave, -2.1f, 2.1f);
            trace.setTint(layer == 0 ? ember() : ice());
            trace.draw(canvas, graph, Look::light, .5f, 1);
        }
        hba::kit::drawGrid(canvas, graph, Axis{}, {}, Axis{}, stops);
    };
    p.group("Shape");
    p.valueAt(ParamId::oscAShape, "SHAPE A", 0, 0);
    p.valueAt(ParamId::oscBShape, "SHAPE B", 1, 0);
    p.group("Level");
    p.valueAt(ParamId::oscALevel, "LEVEL A", 0, 1);
    p.valueAt(ParamId::oscBLevel, "LEVEL B", 1, 1);
    p.group("Pitch");
    p.valueAt(ParamId::oscBPitch, "B PITCH", 0, 2);
    p.valueAt(ParamId::oscBFine, "B FINE", 1, 2);
    p.valueAt(ParamId::detune, "FREE DETUNE", 0, 3);
    p.group("Level");
    p.valueAt(ParamId::width, "WIDTH", 1, 3);
    return page;
}

Params activeFilters(const Context& ctx) {
    auto p = ctx.model.playedParams();
    const auto& v = ctx.model.visuals();
    if (v.activeVoices > 0) {
        p[ParamId::filt1Cutoff] = v.effectiveF1Hz;
        p[ParamId::filt2Cutoff] = v.effectiveF2Hz;
    }
    return p;
}

std::unique_ptr<Page> shaperPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SHAPER", [&ctx] { return choiceText(ctx, ParamId::driveMode); });
    auto& p = *page;
    p.setRole("Drag the curve up for more drive. The fine lines show each 10% step.");
    filterTabs(ctx, p);
    for (const char* part : {"Curve", "Output", "Input"})
        p.group(part);
    p.group("Curve");
    p.tokens(ParamId::driveMode, "CURVE", 11.f, 11.f);
    p.group("Output");
    p.chooser(ParamId::filtRouting, "ROUTING").setRelevant([&ctx] {
        return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass;
    });
    p.toggle(ParamId::limit, "Output ceiling limiter");

    auto& g = p.display();
    g.setName("Drive curve");
    g.plotOnly = true;
    g.setInsets(34, 26, 14, 22);
    Graph::Handle handle;
    handle.name = "Drive";
    handle.y = static_cast<int>(ParamId::driveAmt);
    handle.follow = false;
    handle.shown = [&ctx] { return choiceOf(ctx, ParamId::driveMode) != 0; };
    handle.place = [&ctx](bool played) {
        const auto values = played ? ctx.model.playedParams() : ctx.model.restParams();
        const auto mode = static_cast<DriveMode>(values.choice(ParamId::driveMode));
        const float y = static_cast<float>(evalShaperTransfer(mode, values[ParamId::driveAmt], kShaperHandleInput));
        return visage::Point{.5f + .5f * static_cast<float>(kShaperHandleInput), .5f + .5f * y};
    };
    g.addHandle(std::move(handle));
    g.animate = {};
    g.watch = [&ctx] {
        Key k;
        const auto values = ctx.model.playedParams();
        k.add(values[ParamId::driveMode]);
        k.add(values[ParamId::driveAmt]);
        return k.asFloat();
    };
    g.onPaint = [&ctx, family = std::make_shared<std::array<Trace, 11>>(), last = DriveMode::count,
                 active = std::make_shared<Trace>()](visage::Canvas& c, Graph& graph) mutable {
        const auto values = ctx.model.playedParams();
        const auto mode = static_cast<DriveMode>(values.choice(ParamId::driveMode));
        const float drive = values[ParamId::driveAmt];
        const auto plot = [mode](Trace& trace, double amount) {
            std::array<float, 257> response{};
            for (std::size_t i = 0; i < response.size(); ++i)
                response[i] = static_cast<float>(evalShaperTransfer(mode, amount, double(i) / 128. - 1.));
            trace.set(response, -1, 1);
        };
        const auto axis = Axis{-1, 1};
        const std::vector<hba::kit::GridLine> lines{{-1, "−1"}, {-.5f, ""}, {0, "0", true}, {.5f, ""}, {1, "+1"}};
        hba::kit::drawGrid(c, graph, axis, lines, axis, lines);
        hba::kit::drawCaption(c, graph,
                              mode == DriveMode::clean ? "UNITY  /  DRIVE BYPASSED" : "STATIC TRANSFER  /  IN → OUT");
        if (mode != DriveMode::clean) {
            for (std::size_t i = 0; i < family->size(); ++i) {
                auto& line = (*family)[i];
                if (mode != last)
                    plot(line, double(i) / 10.);
                line.draw(c, graph, Look::ghost, -1, .67f);
            }
        }
        last = mode;
        plot(*active, drive);
        active->setTint(ember());
        active->draw(c, graph, Look::light, .5f);
    };
    p.group("Curve");
    p.valueAt(ParamId::driveAmt, "DRIVE", 0, 0).setRelevant([&ctx] { return choiceOf(ctx, ParamId::driveMode) != 0; });
    p.group("Output");
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.group("Input");
    p.valueAt(ParamId::filt1Cutoff, "F1 CUTOFF", 0, 1);
    p.valueAt(ParamId::filt1Res, "F1 RES", 1, 1);
    p.valueAt(ParamId::oscALevel, "LEVEL A", 0, 2);
    p.valueAt(ParamId::oscBLevel, "LEVEL B", 1, 2);
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 0, 3);
    p.group("Output");
    p.valueAt(ParamId::ceiling, "CEILING", 1, 3).setRelevant([&ctx] { return flagOf(ctx, ParamId::limit); });
    return page;
}

std::unique_ptr<Page> filter1Page(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FILTER 1  ·  DRIVE", [&ctx] { return choiceText(ctx, ParamId::filt1Model); });
    Page& p = *page;
    p.setRole("Shape the first filter and choose a curve for the Shaper.");
    filterTabs(ctx, p);
    for (const char* part : {"Filter", "Tracking", "Drive"})
        p.group(part);
    p.group("Filter");
    p.chooser(ParamId::filt1Model, "FILTER 1 MODEL");
    p.group("Drive");
    p.tokens(ParamId::driveMode, "SHAPER", 11.0f, 11.0f);
    p.toggle(ParamId::filtGainComp, "Quadratic Bass Gain Comp");

    auto& g = p.display();
    g.setName("Filter 1 response");
    g.plotOnly = true;
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    Graph::Handle fh;
    fh.name = "Filter 1 Cutoff · Res";
    fh.x = static_cast<int>(ParamId::filt1Cutoff);
    fh.y = static_cast<int>(ParamId::filt1Res);
    fh.place = [&ctx](bool played) {
        const float cut =
            played ? activeFilters(ctx)[ParamId::filt1Cutoff] : ctx.model.restParams()[ParamId::filt1Cutoff];
        const float res =
            played ? ctx.model.played(static_cast<int>(ParamId::filt1Res)) : ctx.model.restParams()[ParamId::filt1Res];
        return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
    };
    fh.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::filt1Cutoff,
                      ctx.model.throughRoutes(ParamId::filt1Cutoff, static_cast<double>(kFreqAxis.value(u.x))));
        ctx.model.set(ParamId::filt1Res, ctx.model.throughRoutes(ParamId::filt1Res, u.y));
    };
    g.addHandle(std::move(fh));

    const auto trace = std::make_shared<Trace>();
    const auto restTrace = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(static_cast<float>(ctx.model.filterRate()));
        k.add(ctx.model.visuals().effectiveF1Hz);
        k.add(ctx.model.visuals().effectiveF2Hz);
        k.add(ctx.model.get(ParamId::filt1Model));
        k.add(ctx.model.get(ParamId::filt1Cutoff));
        k.add(ctx.model.get(ParamId::filt1Res));
        k.add(ctx.model.get(ParamId::filt1Shape));
        k.add(ctx.model.get(ParamId::filtGainComp));
        k.add(ctx.model.get(ParamId::driveMode));
        k.add(ctx.model.get(ParamId::driveAmt));
        return k.asFloat();
    };
    g.onPaint = [&ctx, trace, restTrace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const Params played = activeFilters(ctx);

        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              upper(choiceText(ctx, ParamId::filt1Model)) + "  ·  " +
                                  upper(choiceText(ctx, ParamId::driveMode)) + " SHAPER");

        if (snap.active) {
            constexpr float kSpecLoHz = 24.0f;
            constexpr float kSpecHiHz = 18000.0f;
            constexpr float kHalfStep = 0.5f / static_cast<float>(kTelemetrySpecBins - 1);
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float bh = lvl * graph.plotH() * 0.85f;
                const float tBin = static_cast<float>(b) / static_cast<float>(kTelemetrySpecBins - 1);
                const float loHz = kSpecLoHz * std::pow(kSpecHiHz / kSpecLoHz, tBin - kHalfStep);
                const float hiHz = kSpecLoHz * std::pow(kSpecHiHz / kSpecLoHz, tBin + kHalfStep);
                const float x0 = graph.plotX() + kFreqAxis.unit(loHz) * graph.plotW();
                const float x1 = graph.plotX() + kFreqAxis.unit(hiHz) * graph.plotW();
                canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.14f + 0.14f * lvl));
                canvas.rectangle(x0, graph.plotY() + graph.plotH() - bh, std::max(1.0f, x1 - x0 - 1.2f), bh);
            }
        }

        constexpr int kN = hba::dsp::kPicturePoints;
        std::array<float, kN> curveDb{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(kFreqAxis.value(u));
            curveDb[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter1Db(played, hz)), kFloorDb, kCeilingDb);
        }
        if (snap.active) {
            const Params& rest = ctx.model.restParams();
            std::array<float, kN> rDb{};
            for (int i = 0; i < kN; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
                rDb[static_cast<std::size_t>(i)] = std::clamp(
                    static_cast<float>(ctx.model.probeFilter1Db(rest, static_cast<double>(kFreqAxis.value(u)))),
                    kFloorDb, kCeilingDb);
            }
            restTrace->set(rDb, kFloorDb, kCeilingDb);
            restTrace->draw(canvas, graph, Look::ghost);
        }
        trace->setTint(ember());
        trace->set(curveDb, kFloorDb, kCeilingDb);
        trace->draw(canvas, graph, Look::light, 0.0f, 1.0f);
    };

    p.group("Filter");
    p.valueAt(ParamId::filt1Cutoff, "F1 CUTOFF", 0, 0);
    p.valueAt(ParamId::filt1Res, "F1 RES", 1, 0);
    auto& shp1Tape = p.valueAt(ParamId::filt1Shape, "SINE FB", 0, 1);
    shp1Tape.setRelevant([&ctx] { return filterHasShape(filt1ModelAt(choiceOf(ctx, ParamId::filt1Model))); });
    p.group("Tracking");
    p.valueAt(ParamId::filt1EnvAmt, "F1 ENV AMT", 1, 1);
    p.valueAt(ParamId::focus, "FOCUS", 0, 2);
    p.valueAt(ParamId::filt1KeyTrack, "F1 KEY TRK", 1, 2);
    p.group("Drive");
    p.valueAt(ParamId::driveAmt, "SHAPER DRIVE", 0, 3).setRelevant([&ctx] {
        return choiceOf(ctx, ParamId::driveMode) != 0;
    });
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 1, 3);

    p.onTick = [&ctx, &shp1Tape, last = -1]() mutable {
        const int m = choiceOf(ctx, ParamId::filt1Model);
        if (m == last)
            return false;
        last = m;
        shp1Tape.setLabel(filterShapeLabel(filt1ModelAt(m)));
        return true;
    };
    return page;
}

// ============================================================================
// 4. FILTER 2 & DUAL ROUTING PAGE (Composite Dual-Filter Response + Sub Anchor)
// ============================================================================
std::unique_ptr<Page> filter2Page(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FILTER 2  ·  ROUTING", [&ctx] { return choiceText(ctx, ParamId::filt2Model); });
    Page& p = *page;
    p.setRole("Secondary resonant filter in Series, Parallel, Oscillator-Split, or Cross-Feedback.");
    filterTabs(ctx, p);
    for (const char* part : {"Filter", "Tracking", "Routing"})
        p.group(part);
    p.group("Filter");
    auto f2On = [&ctx] { return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass; };
    p.chooser(ParamId::filt2Model, "FILTER 2 MODEL");
    p.group("Routing");
    auto& routeTokens = p.tokens(ParamId::filtRouting, "DUAL ROUTING", 11.2f, 12.0f);
    routeTokens.setRelevant(f2On);
    p.toggle(ParamId::filtGainComp, "Quadratic Bass Gain Comp");

    auto& g = p.display();
    g.setName("Filter 2 response");
    g.plotOnly = true;
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    Graph::Handle fh;
    fh.name = "Filter 2 Cutoff · Res";
    fh.x = static_cast<int>(ParamId::filt2Cutoff);
    fh.y = static_cast<int>(ParamId::filt2Res);
    fh.shown = [&ctx] { return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass; };
    fh.place = [&ctx](bool played) {
        const float cut =
            played ? activeFilters(ctx)[ParamId::filt2Cutoff] : ctx.model.restParams()[ParamId::filt2Cutoff];
        const float res =
            played ? ctx.model.played(static_cast<int>(ParamId::filt2Res)) : ctx.model.restParams()[ParamId::filt2Res];
        return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
    };
    fh.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::filt2Cutoff,
                      ctx.model.throughRoutes(ParamId::filt2Cutoff, static_cast<double>(kFreqAxis.value(u.x))));
        ctx.model.set(ParamId::filt2Res, ctx.model.throughRoutes(ParamId::filt2Res, u.y));
    };
    g.addHandle(std::move(fh));

    const auto trace1 = std::make_shared<Trace>();
    const auto trace2 = std::make_shared<Trace>();
    const auto traceDual = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(static_cast<float>(ctx.model.filterRate()));
        k.add(ctx.model.visuals().effectiveF1Hz);
        k.add(ctx.model.visuals().effectiveF2Hz);
        k.add(ctx.model.get(ParamId::filt1Model));
        k.add(ctx.model.get(ParamId::filt1Cutoff));
        k.add(ctx.model.get(ParamId::filt1Res));
        k.add(ctx.model.get(ParamId::filt1Shape));
        k.add(ctx.model.get(ParamId::filt2Model));
        k.add(ctx.model.get(ParamId::filt2Cutoff));
        k.add(ctx.model.get(ParamId::filt2Res));
        k.add(ctx.model.get(ParamId::filt2Shape));
        k.add(ctx.model.get(ParamId::filtRouting));
        k.add(ctx.model.get(ParamId::filtBalance));
        k.add(ctx.model.get(ParamId::filtGainComp));
        return k.asFloat();
    };
    g.onPaint = [&ctx, trace1, trace2, traceDual](visage::Canvas& canvas, Graph& graph) {
        const Params played = activeFilters(ctx);
        const bool f2Active = (filt2ModelAt(played.choice(ParamId::filt2Model)) != FilterModel::bypass);

        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              f2Active ? (upper(choiceText(ctx, ParamId::filtRouting)) + "  ·  " +
                                          upper(choiceText(ctx, ParamId::filt2Model)))
                                       : std::string("BYPASS  ·  SELECT A FILTER 2 MODEL TO ENGAGE"));

        constexpr int kN = hba::dsp::kPicturePoints;
        std::array<float, kN> d1{}, d2{}, dBoth{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(kFreqAxis.value(u));
            d1[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter1Db(played, hz)), kFloorDb, kCeilingDb);
            d2[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter2Db(played, hz)), kFloorDb, kCeilingDb);
            dBoth[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeDualFilterDb(played, hz)), kFloorDb, kCeilingDb);
        }
        trace1->setTint(ember());
        trace1->set(d1, kFloorDb, kCeilingDb);
        trace1->draw(canvas, graph, Look::ghost);
        if (f2Active) {
            trace2->setTint(ice());
            trace2->set(d2, kFloorDb, kCeilingDb);
            trace2->draw(canvas, graph, Look::light, 0.0f, 0.85f);
        }
        traceDual->set(dBoth, kFloorDb, kCeilingDb);
        traceDual->draw(canvas, graph, Look::ink);
    };

    p.group("Filter");
    p.valueAt(ParamId::filt2Cutoff, "F2 CUTOFF", 0, 0).setRelevant(f2On);
    p.valueAt(ParamId::filt2Res, "F2 RES", 1, 0).setRelevant(f2On);
    auto& shp2Tape = p.valueAt(ParamId::filt2Shape, "SHAPE", 0, 1);
    shp2Tape.setRelevant([&ctx] { return filterHasShape(filt2ModelAt(choiceOf(ctx, ParamId::filt2Model))); });
    p.group("Tracking");
    p.valueAt(ParamId::filt2EnvAmt, "F2 ENV AMT", 1, 1).setRelevant(f2On);
    p.valueAt(ParamId::filt2KeyTrack, "F2 KEY TRK", 0, 2).setRelevant(f2On);
    p.group("Routing");
    p.valueAt(ParamId::filtBalance, "F1 / F2 BAL", 1, 2).setRelevant([&ctx, f2On] {
        return f2On() && static_cast<FilterRouting>(choiceOf(ctx, ParamId::filtRouting)) != FilterRouting::series;
    });
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 0, 3);
    p.valueAt(ParamId::driveAmt, "SHAPER DRIVE", 1, 3).setRelevant([&ctx] {
        return choiceOf(ctx, ParamId::driveMode) != 0;
    });

    p.onTick = [&ctx, &shp2Tape, last = -1]() mutable {
        const int m = choiceOf(ctx, ParamId::filt2Model);
        if (m == last)
            return false;
        last = m;
        shp2Tape.setLabel(filterShapeLabel(filt2ModelAt(m)));
        return true;
    };
    return page;
}

// ============================================================================
// 5. ENVELOPES & VOICING PAGE (Canonical Voicing + Triple EnvGraph + GlideGraph)
// ============================================================================
std::unique_ptr<Page> envelopesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "ENVELOPES  ·  VOICING", [&ctx] { return choiceText(ctx, ParamId::voiceMode); });
    Page& p = *page;
    p.setRole("Shape how each note responds.");
    static constexpr std::array<const char*, 3> kEnvelopes{"Amp", kFilterEnvelope, kModEnvelope};
    for (const char* envelope : kEnvelopes)
        p.group(envelope);
    hba::kit::voicingColumn(p, voicing());

    // Three side-by-side interactive ADSR EnvGraphs across kCentreW (488 px = 3 * 156 + 2 * 10)
    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& fltGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::fltAttack, ParamId::fltDecay, ParamId::fltSustain,
                                               ParamId::fltRelease, [&ctx] { return ctx.model.visuals().fltEnvPeak; });
    auto& modGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::modAttack, ParamId::modDecay, ParamId::modSustain,
                                               ParamId::modRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.group(kEnvelopes[0]);
    p.place(ampGraph, kCentreX, 28.0f, 156.0f, 114.0f);
    p.group(kEnvelopes[1]);
    p.place(fltGraph, kCentreX + 166.0f, 28.0f, 156.0f, 114.0f);
    p.group(kEnvelopes[2]);
    p.place(modGraph, kCentreX + 332.0f, 28.0f, 156.0f, 114.0f);

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 166.0f, kCentreW, 98.0f);
    glide.setName("Glide");
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    // The deck has room for eight of the stages' values, two columns of four. Two stages close together are one place
    // to a finger, so with fingers every stage has its value: a column an envelope, a row a stage, and what velocity
    // does under them. One the deck leaves out stands there hidden, between those a narrow window lists it between.
    struct Stage {
        ParamId id;
        int envelope, row;
        const char* name;
        float x, y;
        const char* deckName;
    };
    constexpr float kSecond = kRightX + hba::kit::kValueW + hba::kit::kValueGap;
    constexpr auto deckY = [](int row) {
        return hba::kit::kValueTop + static_cast<float>(row) * hba::kit::kValuePitch;
    };
    static constexpr std::array<Stage, 14> kStages{{
        {ParamId::ampAttack, 0, 0, "ATTACK", kRightX, deckY(0), "AMP ATTACK"},
        {ParamId::ampDecay, 0, 1, "DECAY", kRightX + 1.0f, deckY(0), nullptr},
        {ParamId::ampSustain, 0, 2, "SUSTAIN", kRightX + 2.0f, deckY(0), nullptr},
        {ParamId::ampRelease, 0, 3, "RELEASE", kSecond, deckY(0), "AMP RELEASE"},
        {ParamId::fltAttack, 1, 0, "ATTACK", kRightX, deckY(1), "FLT ATTACK"},
        {ParamId::fltDecay, 1, 1, "DECAY", kSecond, deckY(1), "FLT DECAY"},
        {ParamId::fltSustain, 1, 2, "SUSTAIN", kSecond + 1.0f, deckY(1), nullptr},
        {ParamId::fltRelease, 1, 3, "RELEASE", kSecond + 2.0f, deckY(1), nullptr},
        {ParamId::modAttack, 2, 0, "ATTACK", kRightX - 1.0f, deckY(2), nullptr},
        {ParamId::modDecay, 2, 1, "DECAY", kRightX, deckY(2), "MOD DECAY"},
        {ParamId::modSustain, 2, 2, "SUSTAIN", kRightX + 1.0f, deckY(2), nullptr},
        {ParamId::modRelease, 2, 3, "RELEASE", kSecond, deckY(2), "MOD RELEASE"},
        {ParamId::velToAmp, 0, 4, "VELOCITY", kRightX, deckY(3), "VEL -> AMP"},
        {ParamId::velToFilt, 1, 4, "VELOCITY", kSecond, deckY(3), "VEL -> FILT"},
    }};
    static constexpr float kColumnW = 88.0f, kColumnPitch = 104.0f;
    std::array<hba::kit::Tape*, kStages.size()> tapes{};
    for (std::size_t i = 0; i < kStages.size(); ++i) {
        const Stage& stage = kStages[i];
        p.group(kEnvelopes[static_cast<std::size_t>(stage.envelope)]);
        tapes[i] = &p.value(stage.id, stage.deckName ? stage.deckName : stage.name, stage.x, stage.y);
    }
    const auto dress = [&p, tapes](bool touch) {
        for (std::size_t i = 0; i < kStages.size(); ++i) {
            const Stage& stage = kStages[i];
            p.setShown(*tapes[i], touch || stage.deckName != nullptr);
            tapes[i]->setLabel(touch || stage.deckName == nullptr ? stage.name : stage.deckName);
        }
    };
    dress(ctx.touch);
    p.onTick = [&ctx, dress, last = ctx.touch]() mutable {
        if (std::exchange(last, ctx.touch) == ctx.touch)
            return false;
        dress(ctx.touch);
        return true;
    };
    p.onLayout = [&p, &ctx, tapes, graphs = std::array<visage::Frame*, 3>{&ampGraph, &fltGraph, &modGraph}, &glide,
                  before = std::move(p.onLayout)] {
        before();
        if (!ctx.touch)
            return;
        const float more = std::max(0.0f, deckFoot(p, ctx) - glide.bottom()), envelopes = std::round(0.55f * more);
        for (visage::Frame* graph : graphs)
            graph->setBounds(graph->x(), graph->y(), graph->width(), graph->height() + envelopes);
        glide.setBounds(glide.x(), glide.y() + envelopes, glide.width(), glide.height() + more - envelopes);
        const float pitch = std::max(p.px(50.0f), hba::ui::TouchRouter::kTarget + 1.0f);
        for (std::size_t i = 0; i < kStages.size(); ++i)
            tapes[i]->setBounds(p.px(kRightX + static_cast<float>(kStages[i].envelope) * kColumnPitch),
                                p.px(27.0f) + static_cast<float>(kStages[i].row) * pitch, p.px(kColumnW), p.px(46.0f));
    };

    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        if (ctx.narrow) // there each envelope's group has its name
            return;
        static constexpr std::array<const char*, 3> kGraphs{"AMP ENVELOPE", "FILTER ENVELOPE", "MOD ENVELOPE"};
        static constexpr std::array<const char*, 3> kColumns{"AMP", "FILTER", "MOD"};
        const std::array<unsigned, 3> tints{ctx.theme.ink, ember(), ice()};
        for (std::size_t i = 0; i < kGraphs.size(); ++i) {
            const auto at = static_cast<float>(i);
            caps(canvas, ctx, kGraphs[i], p.px(kCentreX + 166.0f * at), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f,
                 visage::Font::kLeft, 0.0f, tints[i]);
            if (ctx.touch)
                caps(canvas, ctx, kColumns[i], p.px(kRightX + kColumnPitch * at), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f,
                     visage::Font::kLeft, 0.0f, tints[i]);
        }
    };
    return page;
}

// ============================================================================
// 6. SPACE & OUTPUT PAGE (Symphonic Ensemble, 6-Stage Phaser, Hadamard Crystal Echo)
// ============================================================================
std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  ·  OUTPUT", [] { return std::string("Crystal Space"); });
    Page& p = *page;
    p.setRole("Three-phase ensemble, 6-stage stereo phaser, and 8-tap Hadamard crystal echo.");
    for (const char* part : {"Echo", "Ensemble", "Phaser", "Output"})
        p.group(part);
    p.group("Echo");
    p.toggle(ParamId::echoSync, "Sync Echo to Tempo");
    auto& divChooser = p.chooser(ParamId::echoDiv, "ECHO DIVISION");
    divChooser.setRelevant([&ctx] { return flagOf(ctx, ParamId::echoSync); });
    p.group("Output");
    p.toggle(ParamId::limit, "Output Ceiling Limiter");
    p.toggle(ParamId::touchPlay, "Stage Touch Play");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setName("Echo time and feedback");
    g.plotOnly = true;
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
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
            return visage::Point{toNormalized(spec(ParamId::echoTime), tm), std::clamp(fb / 0.90f, 0.0f, 1.0f)};
        };
        eh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::echoTime,
                          ctx.model.throughRoutes(
                              ParamId::echoTime, fromNormalized(spec(ParamId::echoTime), std::clamp(u.x, 0.0f, 1.0f))));
            ctx.model.set(ParamId::echoFeedback,
                          ctx.model.throughRoutes(ParamId::echoFeedback, std::clamp(u.y * 0.90f, 0.0f, 0.90f)));
        };
        g.addHandle(std::move(eh));
    }
    {
        Graph::Handle sh;
        sh.name = "Diffusion · Feedback";
        sh.x = static_cast<int>(ParamId::echoDiffusion);
        sh.y = static_cast<int>(ParamId::echoFeedback);
        sh.shown = [&ctx] { return flagOf(ctx, ParamId::echoSync); };
        sh.place = [&ctx](bool played) {
            const float diff = played ? ctx.model.played(static_cast<int>(ParamId::echoDiffusion))
                                      : ctx.model.restParams()[ParamId::echoDiffusion];
            const float fb = played ? ctx.model.played(static_cast<int>(ParamId::echoFeedback))
                                    : ctx.model.restParams()[ParamId::echoFeedback];
            return visage::Point{std::clamp(diff, 0.0f, 1.0f), std::clamp(fb / 0.90f, 0.0f, 1.0f)};
        };
        sh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::echoDiffusion,
                          ctx.model.throughRoutes(ParamId::echoDiffusion, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::echoFeedback,
                          ctx.model.throughRoutes(ParamId::echoFeedback, std::clamp(u.y * 0.90f, 0.0f, 0.90f)));
        };
        g.addHandle(std::move(sh));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::echoMix));
        k.add(ctx.model.get(ParamId::echoTime));
        k.add(ctx.model.get(ParamId::echoFeedback));
        k.add(ctx.model.get(ParamId::echoDiffusion));
        k.add(ctx.model.get(ParamId::echoDamp));
        k.add(ctx.model.get(ParamId::echoSync));
        k.add(ctx.model.get(ParamId::echoDiv));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        using Echo = hba::dsp::HadamardCrystalEcho;
        const float mix = played[ParamId::echoMix];
        const auto feedback = static_cast<float>(Echo::decayingFeedback(
            played[ParamId::echoFeedback], played[ParamId::echoDiffusion], played[ParamId::echoDamp]));
        const float direct = 1.f - static_cast<float>(Echo::kDirectFade) * played[ParamId::echoDiffusion];
        const bool sync = played.on(ParamId::echoSync);
        const auto div = static_cast<std::size_t>(played.choice(ParamId::echoDiv));
        const float period = sync ? static_cast<float>(kEchoDivQuarters[div]) : played[ParamId::echoTime];
        const float window = sync ? std::exp2(std::ceil(std::log2(4.f * period))) : 4800.f;
        const float interval = period / window;
        const auto time =
            sync ? upper(choices::echoDiv[div]) : ctx.model.format(ParamId::echoTime, played[ParamId::echoTime]);
        const std::string mode =
            sync ? std::to_string(static_cast<int>(window)) + (window == 1.f ? " BEAT" : " BEATS") + "  ·  DIFF / FB"
                 : "4.8 S  ·  TIME / FB";
        hba::kit::drawCaption(canvas, graph, "DIRECT ECHO  ·  " + time + "  ·  " + (mix > 1.e-5f ? mode : "DRY"));

        const float x = graph.plotX(), y = graph.plotY(), w = graph.plotW(), h = graph.plotH();
        for (int i = 0; i <= 4; ++i) {
            hline(canvas, x, y + h * .25f * static_cast<float>(i), w, graph.px(1.f), t.inkA(.09f));
            canvas.setColor(t.inkA(.06f));
            canvas.rectangle(x + w * .25f * static_cast<float>(i), y, graph.px(1.f), h);
        }
        // Small-signal direct component, before the diffusion network and feedback damping.
        for (bool startsRight : {false, true}) {
            float position = 0.f;
            float level = mix * static_cast<float>(Echo::kReturnGain) * direct;
            float prevX = x, prevY = y;
            bool right = startsRight;
            for (int i = 0; i < 64 && level > .001f; ++i) {
                position += interval * (right ? static_cast<float>(Echo::kRightTime) : 1.f);
                if (position > 1.f)
                    break;
                const float tipX = x + position * w + graph.px(right ? -1.6f : 1.6f);
                const float tipY = y - h * std::log10(level) / 3.f;
                const unsigned col = right ? ice() : ember();
                if (i > 0) {
                    canvas.setColor(hba::ui::colour::withAlpha(col, .29f));
                    canvas.segment(prevX, prevY, tipX, tipY, graph.px(1.1f), true);
                }
                canvas.setColor(hba::ui::colour::withAlpha(col, .54f));
                canvas.rectangle(tipX - graph.px(1.f), tipY, graph.px(2.f), y + h - tipY);
                canvas.setColor(col);
                canvas.circle(tipX - graph.px(1.6f), tipY - graph.px(1.6f), graph.px(3.2f));
                prevX = tipX;
                prevY = tipY;
                level *= feedback * direct;
                right = !right;
            }
        }
    };

    constexpr float kSubW = 91.0f;
    constexpr float kSubPitch = 99.2f;
    constexpr float kSubY = 214.0f;
    std::array<hba::kit::Tape*, 5> under{};
    p.group("Ensemble");
    under[0] = &p.value(ParamId::chorusRate, "ENS RATE", kCentreX, kSubY, kSubW);
    p.group("Phaser");
    under[1] = &p.value(ParamId::phaserFeedback, "PHS FB", kCentreX + kSubPitch, kSubY, kSubW);
    p.group("Echo");
    under[2] = &p.value(ParamId::echoDiffusion, "DIFFUSE", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    under[3] = &p.value(ParamId::echoDamp, "DAMP", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);
    p.group("Output");
    under[4] = &p.value(ParamId::ceiling, "CEILING", kCentreX + 4.0f * kSubPitch, kSubY, kSubW);
    under[4]->setRelevant([&ctx] { return flagOf(ctx, ParamId::limit); });
    p.onLayout = [&p, &ctx, &g, under, before = std::move(p.onLayout)] {
        before();
        if (!ctx.touch)
            return;
        const float more = std::max(0.0f, deckFoot(p, ctx) - p.px(10.0f) - under[0]->bottom());
        g.setBounds(g.x(), g.y(), g.width(), g.height() + more);
        for (auto* value : under)
            value->setBounds(value->x(), value->y() + more, value->width(), value->height());
    };

    p.group("Ensemble");
    p.valueAt(ParamId::chorusMix, "ENSEMBLE", 0, 0);
    p.valueAt(ParamId::chorusDepth, "ENS DEPTH", 1, 0);
    p.group("Phaser");
    p.valueAt(ParamId::phaserMix, "PHASER", 0, 1);
    p.valueAt(ParamId::phaserRate, "PHASER RATE", 1, 1);
    p.group("Echo");
    p.valueAt(ParamId::echoMix, "ECHO MIX", 0, 2);
    auto& echoTimeTape = p.valueAt(ParamId::echoTime, "ECHO TIME", 1, 2);
    echoTimeTape.setRelevant([&ctx] { return !flagOf(ctx, ParamId::echoSync); });
    p.valueAt(ParamId::echoFeedback, "ECHO FB", 0, 3);
    p.group("Output");
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ============================================================================
// 7. SHARED MOTION MODULATOR & MATRIX PAGES
// ============================================================================
void motionTabs(Context& ctx, hba::kit::Page& page) {
    page.setTabs(
        {"M1", "M2", "M3", "M4", "MATRIX"}, [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); }, "Motion");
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

// The arp's rates under their name, which in a narrow window is their group's: as many rows as the width takes.
class RateTokens final : public hba::kit::Panel {
  public:
    explicit RateTokens(Context& ctx)
        : Panel(ctx), tokens_(add<hba::kit::TokenRow>(ctx, ParamId::arpRate, 12.f, 18.f, 24.f)) {}
    void resized() override {
        if (context_.narrow)
            tokens_.setBounds(0.f, px(kOver), width(), tokens_.preferredHeight(width()));
        else
            tokens_.setBounds(0.f, px(kCaption), width(), px(54.f));
    }
    hba::kit::Span narrowHeight(float width) const override {
        const float tall = kOver + tokens_.preferredHeight(px(width)) / context_.scale + kUnder;
        return {tall, tall};
    }
    void draw(visage::Canvas& canvas) override {
        if (!context_.narrow)
            caps(canvas, context_, "STEP RATE", 0.f, 0.f, px(13.f));
    }

    static constexpr float kCaption = 18.f;
    static constexpr float kOver = 8.f, kUnder = 12.f; // clear of the leaves' tabs, and of the row under them

  private:
    hba::kit::TokenRow& tokens_;
};

std::unique_ptr<Page> arpPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "HELD KEYS", [] { return std::string("Arpeggiator"); });
    auto& p = *page;
    p.setRole("Drag notes to set Gate. Paint velocity below.");
    for (const char* part : {"Pattern", "Steps", "Edit", "Rate", "Tone"})
        p.group(part);
    p.group("Pattern");
    p.tokens(ParamId::arpMode, "ORDER", 11.f, 14.f);
    p.tokens(ParamId::arpOctaves, "OCTAVES", 12.f, 25.f);
    p.toggle(ParamId::arpLatch, "Latch MIDI chord").setRelevant([&ctx] {
        return choiceOf(ctx, ParamId::arpMode) != 0;
    });
    p.group("Rate");
    p.place(p.own<RateTokens>(ctx), kRightX, 18.f, kRightW, RateTokens::kCaption + 54.f);
    p.valueAt(ParamId::arpGate, "GATE", 0, 0, 104.f);
    auto& length = p.own<hba::kit::Chooser>(ctx, ParamId::arpLength, "STEPS");
    p.place(length, kRightX + 160.f, 113.f, 136.f, 28.f);
    p.group("Tone");
    p.valueAt(ParamId::ampAttack, "ATTACK", 0, 0, 164.f);
    p.valueAt(ParamId::ampRelease, "RELEASE", 1, 0, 164.f);
    p.valueAt(ParamId::echoMix, "ECHO", 0, 0, 222.f);
    p.valueAt(ParamId::echoFeedback, "FEEDBACK", 1, 0, 222.f);
    p.group("Steps");
    const auto rhythm = rhythm::add(p, ctx);
    p.group("Steps");
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 136.f);
    g.setName("Arpeggio and gate");
    // A deck grown for fingers shares its room between the notes and the steps, over a finger's row of buttons.
    p.onLayout = [&p, &ctx, &g, rhythm, before = std::move(p.onLayout)] {
        before();
        if (!ctx.touch)
            return;
        constexpr float kFinger = hba::ui::TouchRouter::kSquare;
        const float buttons = deckFoot(p, ctx) - kFinger;
        for (auto* button : rhythm.buttons)
            button->setBounds(button->x(), buttons + 0.5f * (kFinger - button->height()), button->width(),
                              button->height());
        auto& lane = *rhythm.lane;
        const float room = buttons - p.px(14.0f) - g.y();
        const float least = p.px(lane.narrowHeight(g.width() / ctx.scale).least);
        const float steps = std::max(least, std::round(0.48f * room));
        g.setBounds(g.x(), g.y(), g.width(), room - steps);
        lane.setBounds(g.x(), buttons - p.px(4.0f) - steps, g.width(), steps);
    };
    g.setInsets(21.f, 21.f, 18.f, 14.f);
    g.plotOnly = true;
    Graph::Handle h;
    h.x = static_cast<int>(ParamId::arpGate);
    h.name = "Gate";
    h.place = [&ctx](bool live) {
        const auto& values = live ? ctx.model.playedParams() : ctx.model.restParams();
        return visage::Point{toNormalized(spec(ParamId::arpGate), values[ParamId::arpGate]), 0.f};
    };
    h.pick = [&ctx](visage::Point u) {
        const auto gate = fromNormalized(spec(ParamId::arpGate), u.x);
        ctx.model.set(ParamId::arpGate, ctx.model.throughRoutes(ParamId::arpGate, gate));
    };
    g.addHandle(std::move(h));
    g.watch = [&ctx] {
        Key k;
        const auto set = ctx.model.playedParams();
        k.add(set[ParamId::arpMode]);
        k.add(set[ParamId::arpOctaves]);
        k.add(set[ParamId::arpRate]);
        k.add(set[ParamId::arpGate]);
        k.add(set[ParamId::arpLength]);
        for (int i = 0; i < kArpSteps; ++i)
            k.add(set[arpStep(i)]);
        const auto& a = ctx.model.visuals().arp;
        k.add(static_cast<float>(a.length));
        k.add(static_cast<float>(a.column));
        k.add(a.phase);
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& c, Graph& graph) {
        using hba::ui::colour::withAlpha;
        const auto& theme = ctx.theme;
        const auto params = ctx.model.playedParams();
        const auto& a = ctx.model.visuals().arp;
        const bool enabled = params.choice(ParamId::arpMode) != 0;
        const bool live = enabled && a.length != 0;
        const auto plan = live ? a : Engine::arpExample(params);
        const float gate = params[ParamId::arpGate];
        const auto [lo, hi] = std::minmax_element(plan.pitches.begin(), plan.pitches.end());
        const float span = static_cast<float>(std::max(1, *hi - *lo));
        const float top = graph.toY(1.f), height = graph.plotH() * .78f;
        const float dx = graph.plotW() / ArpReport::columns;
        const int current = live ? a.column : -1;
        const float level = enabled ? 1.f : .52f;
        const std::string caption =
            live      ? "LIVE   /   " + std::to_string(a.length) + (a.length == 1 ? " NOTE" : " NOTES")
            : enabled ? "PREVIEW   /   Cmaj9"
                      : "PREVIEW   /   UP   ·   Cmaj9";
        hba::kit::drawCaption(c, graph, caption);
        const std::string right = live ? std::to_string(a.step + 1) + "    " +
                                             (a.note >= 0  ? hba::core::midiNoteName(a.note)
                                              : a.velocity ? "RELEASE"
                                                           : "REST")
                                       : choiceText(ctx, ParamId::arpRate);
        text(c, ctx, right, graph.toX(.65f), ctx.px(0), graph.plotW() * .35f, ctx.px(15), 11.f, .93f, Weight::medium,
             visage::Font::kRight, ice());
        for (int i = 0; i < ArpReport::columns; ++i) {
            const int pitch = plan.pitches[static_cast<std::size_t>(i)];
            const float tone = *lo == *hi ? .5f : static_cast<float>(pitch - *lo) / span;
            const float x = graph.plotX() + dx * static_cast<float>(i);
            const float y = top + ctx.px(10) + (1.f - tone) * (height - ctx.px(20));
            const auto colour = hba::ui::colour::lerpArgb(ember(), ice(), tone);
            const bool selected = i == current;
            const int v = plan.velocityAt(i, params);
            const float w = dx * (selected ? a.gate : gate);
            if (selected) {
                c.setColor(withAlpha(colour, .13f));
                c.roundedRectangle(x, top, dx, height, ctx.px(3.f));
            }
            vline(c, x, top, height, ctx.px(1), theme.inkA(i % 4 == 0 ? .21f : .07f));
            const float bottom = top + height;
            if (!v) {
                hline(c, x + dx * .25f, y, dx * .5f, ctx.px(1.5f), theme.inkA(.38f));
                continue;
            }
            const float reach = bottom - y;
            c.setColor(withAlpha(colour, .065f * level));
            c.rectangle(x, y, w, reach);
            c.setColor(withAlpha(colour, .13f * level));
            c.roundedRectangle(x, y - ctx.px(8), w, ctx.px(16), ctx.px(3));
            c.setColor(withAlpha(colour, (selected ? 1.f : .35f + .125f * static_cast<float>(v)) * level));
            c.roundedRectangle(x, y - ctx.px(4), w, ctx.px(8), ctx.px(2));
            text(c, ctx, hba::core::midiNoteName(pitch), x, bottom + ctx.px(4), dx, ctx.px(15), 9.5f,
                 (selected ? 1.f : .76f) * level, Weight::medium, visage::Font::kCenter, colour);
        }
        if (live) {
            const float x = graph.plotX() + dx * (static_cast<float>(current) + a.phase);
            vline(c, x, top, height, ctx.px(1.5f), theme.inkA(.94f));
        }
        hline(c, graph.plotX(), graph.toY(0), graph.plotW(), ctx.px(1), theme.inkA(.20f));
        hline(c, graph.plotX(), graph.toY(0), graph.plotW() * graph.unitOf(0).x, ctx.px(2), ember());
    };
    return page;
}

std::unique_ptr<Page> vowelPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PARALLEL FORMANTS", [] { return std::string("Vowel"); });
    auto& p = *page;
    p.setRole("Add vowels without colouring the Sub Anchor.");
    for (const char* part : {"Vowel", "Gain"})
        p.group(part);
    p.group("Vowel");
    p.leftValue(ParamId::vowelMix, "MIX", 235);
    p.leftValue(ParamId::vowelPosition, "VOWEL", 235);
    p.leftValue(ParamId::vowelFocus, "FOCUS", 235);
    p.group("Gain");
    // Placed, not a display(): a page has one picture in a narrow window, and that is the pad.
    auto& g = p.own<Graph>(ctx);
    g.setName("Vowel gain");
    g.plotOnly = true;
    p.place(g, kCentreX, kPlotTop, kCentreW, kPlotH);
    p.toFoot(g);
    g.setInsets(38, 28, 14, 24);
    Graph::Handle gain;
    gain.name = "Vowel mix";
    gain.y = static_cast<int>(ParamId::vowelMix);
    gain.follow = false;
    const auto frequencyAxis = [&ctx] {
        return Axis{100.f, static_cast<float>(std::min(6000., .49 * ctx.model.sampleRate())), true};
    };
    constexpr float ceiling = 12.f;
    gain.place = [&ctx, frequencyAxis](bool playing) {
        const auto hzAxis = frequencyAxis();
        const auto& values = playing ? ctx.model.playedParams() : ctx.model.restParams();
        const double rate = ctx.model.filterRate();
        const VowelLaw law{values[ParamId::vowelPosition], values[ParamId::vowelFocus], values[ParamId::vowelMix]};
        const auto c = law.coefficients(rate);
        const double hz = rate * std::atan(c.formants[0].g) / hba::dsp::kPi;
        return visage::Point{hzAxis.unit(static_cast<float>(hz)),
                             static_cast<float>(VowelLaw::gainDb(c, law.mix, hz, rate)) / ceiling};
    };
    g.addHandle(std::move(gain));
    auto watch = [&ctx] {
        Key k;
        const auto& p = ctx.model.playedParams();
        k.add(p[ParamId::vowelMix]);
        k.add(p[ParamId::vowelFocus]);
        k.add(p[ParamId::vowelPosition]);
        k.add(static_cast<float>(ctx.model.filterRate()));
        return k.asFloat();
    };
    g.animate = {};
    g.watch = watch;
    g.onPaint = [&ctx, frequencyAxis, curves = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& canvas,
                                                                                         Graph& graph) {
        const auto& played = ctx.model.playedParams();
        const double rate = ctx.model.filterRate();
        const VowelLaw law{played[ParamId::vowelPosition], played[ParamId::vowelFocus], played[ParamId::vowelMix]};
        const auto hzAxis = frequencyAxis();
        const auto coefs = law.coefficients(rate);
        hba::kit::drawCaption(canvas, graph, ctx.narrow ? "DRAG UP FOR MIX" : "GAIN   /   DRAG UP FOR MIX");
        caps(canvas, ctx, "GUIDE  ·  100%", graph.plotX(), ctx.px(1), ctx.px(14), .72f, 9.f, visage::Font::kRight,
             graph.plotW(), ice());
        const bool low = graph.plotH() < ctx.px(90), lowest = graph.plotH() < ctx.px(50);
        hba::kit::drawGrid(
            canvas, graph, hzAxis, hba::kit::frequencyLines(hzAxis.min, hzAxis.max), Axis{0, ceiling},
            {{0, "0 dB", true}, {3, low ? "" : "3"}, {6, lowest ? "" : "6"}, {9, low ? "" : "9"}, {12, "12"}});
        std::array<float, 513> full{}, actual{};
        for (std::size_t i = 0; i < full.size(); ++i) {
            const auto hz = hzAxis.value(static_cast<float>(i) / 512.f);
            full[i] = static_cast<float>(VowelLaw::gainDb(coefs, 1., hz, rate));
            actual[i] = static_cast<float>(VowelLaw::gainDb(coefs, law.mix, hz, rate));
        }
        auto& guide = (*curves)[0];
        guide.set(full, 0.f, ceiling);
        guide.setTint(ice());
        guide.draw(canvas, graph, Look::light, 0.f, .39f);
        auto& line = (*curves)[1];
        line.set(actual, 0.f, ceiling);
        line.setTint(ember());
        line.draw(canvas, graph, Look::light);
    };
    auto& pad = p.display(kRightX, kPlotTop, kRightW, kPlotH);
    pad.setName("Vowel and focus");
    pad.plotOnly = true;
    pad.setInsets(40, 28, 12, 24);
    xy(pad, ctx, "Vowel · Focus", ParamId::vowelPosition, ParamId::vowelFocus);
    pad.animate = {};
    pad.watch = watch;
    pad.onPaint = [&ctx](visage::Canvas& c, Graph& graph) {
        hba::kit::drawCaption(c, graph, "VOWEL   /   FOCUS");
        const auto& params = ctx.model.playedParams();
        const auto x = params[ParamId::vowelPosition], y = params[ParamId::vowelFocus];
        hba::kit::drawGrid(c, graph, Axis{}, {{0, "A"}, {.25f, "E"}, {.5f, "I"}, {.75f, "O"}, {1.f, "U"}}, Axis{},
                           {{0, "Wide"}, {.5f, ""}, {1.f, "Tight"}});
        for (int i = 0; i < 5; ++i) {
            const auto vx = static_cast<float>(i) * .25f;
            const float weight = std::max(0.f, 1.f - 4.f * std::abs(x - vx));
            vline(c, graph.toX(vx), graph.plotY(), graph.plotH(), ctx.px(2),
                  hba::ui::colour::withAlpha(ice(), .52f * weight));
        }
        vline(c, graph.toX(x), graph.plotY(), graph.plotH(), ctx.px(1), ctx.theme.inkA(.55f));
        hline(c, graph.plotX(), graph.toY(y), graph.plotW(), ctx.px(1), ctx.theme.inkA(.55f));
    };
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(clockPage(ctx));
        addPage(oscillatorsPage(ctx));
        addPage(filter1Page(ctx));
        addPage(shaperPage(ctx));
        addPage(filter2Page(ctx));
        addPage(envelopesPage(ctx));
        addPage(spacePage(ctx));
        addPage(arpPage(ctx));
        addPage(vowelPage(ctx));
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
        if (!context_.narrow) // there it reaches only as far as the leaf open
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

} // namespace hx::ui
