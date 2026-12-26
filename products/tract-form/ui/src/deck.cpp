// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"

#include "hba/dsp/ensemble_space.h"
#include "tf/filter_law.h"
#include "tf/engine.h"
#include "tf/shaper_law.h"
#include "tf/spectrum.h"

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

namespace tf::ui {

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

using Id = ParamId;

float articulationKey(const Model& model) {
    Key k;
    for (float value : model.restParams().values)
        k.add(value);
    for (const auto& lane : model.sequence()) {
        k.add(static_cast<float>(lane.count));
        for (int i = 0; i < lane.count; i++) {
            const auto& a = lane.points[static_cast<std::size_t>(i)];
            k.add(a.x);
            k.add(a.y);
            k.add(a.tension);
            k.add(static_cast<float>(a.segment));
        }
    }
    if (model.get(Id::follow) > 0.f) {
        const auto& a = model.visuals().live;
        k.add(a.jaw);
        k.add(a.tongue);
        k.add(a.level);
        k.add(a.breath);
    }
    return k.asFloat();
}
struct Stroke {
    Context& ctx;
    int row = -1, last = -1;
    float value = 0.f;
    bool enabled = false;
    void paint(visage::Point pos) {
        if (row < 0)
            return;
        auto seq = ctx.model.sequence();
        auto& c = seq[static_cast<std::size_t>(row)];
        const int cell = std::clamp(static_cast<int>(pos.x * 64.f), 0, 63);
        const float y = 2.f * std::clamp(4.f * pos.y - 3.f + static_cast<float>(row), 0.f, 1.f) - 1.f;
        if (last < 0) {
            const auto old = c;
            c.count = 64;
            for (int i = 0; i < 64; i++) {
                const auto phase = static_cast<float>(i) / 64.f;
                const bool once = choiceOf(ctx, Id::seqMode) == static_cast<int>(SequenceMode::once);
                const float sample = once ? hba::dsp::evaluateOneShot(old, phase) : hba::dsp::evaluate(old, phase);
                c.points[static_cast<std::size_t>(i)] = {phase, sample, 0.f, hba::dsp::Segment::smooth};
            }
            last = cell;
        }
        for (int i = std::min(cell, last); i <= std::max(cell, last); ++i)
            c.points[static_cast<std::size_t>(i)].y =
                cell == last ? y : lerp(value, y, static_cast<float>(i - last) / static_cast<float>(cell - last));
        value = y;
        last = cell;
        ctx.model.setSequence(seq);
    }
    void start(int lane, visage::Point pos) {
        row = lane;
        last = -1;
        enabled = ctx.model.get(Id::sequence) == 0.f;
        if (enabled) {
            ctx.model.begin(Id::sequence);
            ctx.model.set(Id::sequence, 1.f);
        } else
            ctx.model.beginCurveEdit();
        paint(pos);
    }
    void finish() {
        if (row >= 0 && enabled)
            ctx.model.end(Id::sequence);
        else if (row >= 0)
            ctx.model.endCurveEdit();
        row = -1;
    }
};

std::unique_ptr<Page> sequencePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ARTICULATION", [] { return std::string("Fseq"); });
    auto& p = *page;
    p.setRole("Draw four lanes or capture a cycle from the sidechain.");
    p.tokens(Id::seqMode, "PLAYBACK");
    p.tokens(Id::seqLength, "LENGTH", 11.f, 10.f);
    auto& capture = p.own<hba::kit::TextButton>(ctx, "Capture", [&ctx] { ctx.model.commitCapture(); });
    p.leftFrame(capture, 26.f);
    p.onTick = [&capture, &ctx] {
        const auto& snap = ctx.model.visuals();
        const bool available = snap.sidechain && snap.capture.ready() && snap.capture.audible();
        capture.setEnabled(available);
        capture.setActive(available);
        capture.setLabel(available
                             ? (ctx.model.followRouted() ? "Capture + unlink Follow" : "Capture last cycle")
                             : (!snap.sidechain ? "Sidechain off"
                                                : (snap.live.level > .01f ? "Capturing…" : "No sidechain signal")));
        return false;
    };
    auto& g = p.display();
    g.setInsets(52, 11, 8, 13);
    auto pen = std::make_shared<Stroke>(Stroke{ctx});
    g.setParts({[](visage::Point u) { return std::clamp(static_cast<int>((1.f - u.y) * 4.f), 0, 3); },
                [pen](int l, visage::Point u) { pen->start(l, u); }, [pen](visage::Point u) { pen->paint(u); },
                [pen] { pen->finish(); }});
    g.watch = [&ctx] { return articulationKey(ctx.model); };
    g.onPaint = [&ctx, lines = std::make_shared<std::array<visage::GraphData, 4>>()](visage::Canvas& c, Graph& plot) {
        const auto seq = ctx.model.sequence();
        const auto& snap = ctx.model.visuals();
        const auto h = plot.plotH() / 4.f;
        const bool once = choiceOf(ctx, Id::seqMode) == static_cast<int>(SequenceMode::once);
        const float now = snap.active ? snap.seqPhase : ctx.model.get(Id::seqPhase);
        for (int i = 0; i <= 16; ++i)
            vline(c, plot.toX(static_cast<float>(i) / 16.f), plot.plotY(), plot.plotH(), plot.px(1),
                  ctx.theme.inkA(i % 4 == 0 ? .15f : .042f));
        for (std::size_t i = 0; i < seq.size(); i++) {
            const float y = plot.plotY() + h * static_cast<float>(i);
            auto& line = (*lines)[i];
            if (line.numPoints() != 257)
                line.setNumPoints(257);
            for (int j = 0; j <= 256; j++) {
                const double t = j / 256.;
                line[j] = .5f - .5f * (once ? hba::dsp::evaluateOneShot(seq[i], t) : hba::dsp::evaluate(seq[i], t));
            }
            const auto col = std::array{0xff68ffdbu, 0xff70cfeeu, 0xffbcabffu, 0xffc0d2d7u}[i];
            const bool hot = plot.hoveredPart() == static_cast<int>(i) || plot.heldPart() == static_cast<int>(i);
            caps(c, ctx, upper(kLanes[i]), 0, y + .5f * h - plot.px(6), plot.px(12), hot ? 1.f : .7f, 8.5f,
                 visage::Font::kLeft, 0, col);
            c.setColor(hba::ui::colour::withAlpha(col, hot ? .18f : .085f));
            c.graphFill(line, plot.plotX(), y, plot.plotW(), h, 1.f);
            c.graphLine(line, plot.plotX(), y, plot.plotW(), h, plot.px(5));
            c.setColor(hba::ui::colour::withAlpha(col, hot ? 1.f : .88f));
            c.graphLine(line, plot.plotX(), y, plot.plotW(), h, plot.px(1.6f));
            const auto level = line[std::clamp(static_cast<int>(now * 256.f), 0, 256)];
            c.circle(plot.toX(now) - plot.px(3), y + h * level - plot.px(3), plot.px(6));
        }
        vline(c, plot.toX(now), plot.plotY(), plot.plotH(), plot.px(1.3f), ctx.theme.inkA(.83f));
    };
    p.valueAt(Id::sequence, "DEPTH", 0, 0);
    p.valueAt(Id::follow, "FOLLOW", 1, 0);
    p.valueAt(Id::seqPhase, "PHASE", 0, 1);
    p.valueAt(Id::attackNoise, "ONSET", 1, 1);
    p.valueAt(Id::jaw, "JAW", 0, 2);
    p.valueAt(Id::tongue, "TONGUE", 1, 2);
    p.valueAt(Id::breath, "BREATH", 0, 3);
    p.valueAt(Id::subLevel, "SUB", 1, 3);
    return page;
}

std::unique_ptr<Page> mouthPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "VOICE", [] { return std::string("Mouth"); });
    auto& p = *page;
    p.setRole("Move between vowels or blend in the drawn phrase.");
    p.leftValue(Id::sequence, "FSEQ DEPTH");
    p.leftValue(Id::follow, "FOLLOW");
    auto& g = p.display();
    g.setInsets(26, 25, 25, 24);
    xy(g, ctx, "Tongue · Jaw", Id::tongue, Id::jaw);
    g.watch = [&ctx] { return articulationKey(ctx.model); };
    g.onPaint = [&ctx](visage::Canvas& c, Graph& plot) {
        hba::kit::drawCaption(c, plot, "TONGUE  /  JAW");
        for (int i = 0; i <= 8; i++) {
            const float u = static_cast<float>(i) / 8;
            vline(c, plot.toX(u), plot.plotY(), plot.plotH(), plot.px(1), ctx.theme.inkA(.07f));
            hline(c, plot.plotX(), plot.toY(u), plot.plotW(), plot.px(1), ctx.theme.inkA(.07f));
        }
        const auto seq = ctx.model.sequence();
        const auto p = ctx.model.playedParams();
        const auto& v = ctx.model.visuals();
        auto art = articulate(p, seq, 0., v.live);
        for (int i = 1; i <= 128; i++) {
            const auto a = articulate(p, seq, i / 128., v.live);
            c.setColor(ctx.theme.inkA(.31f));
            c.segment(plot.toX(art.tongue), plot.toY(art.jaw), plot.toX(a.tongue), plot.toY(a.jaw), plot.px(1.3f),
                      true);
            art = a;
        }
        constexpr std::array labels{"OO", "OH", "AH", "EH", "EE"};
        constexpr std::array jaw{.08f, .53f, .95f, .52f, .07f}, tongue{.09f, .03f, .24f, .73f, .95f};
        for (std::size_t i = 0; i < 5; ++i)
            text(c, ctx, labels[i], plot.toX(tongue[i]) - plot.px(20), plot.toY(jaw[i]) - plot.px(10), plot.px(40),
                 plot.px(20), 14, .83f, Weight::medium, visage::Font::kCenter);
        const auto point = v.active ? v.played : articulate(p, seq, p[Id::seqPhase], v.live);
        c.setColor(ice());
        c.circle(plot.toX(point.tongue) - plot.px(4), plot.toY(point.jaw) - plot.px(4), plot.px(8));
    };
    p.valueAt(Id::jaw, "JAW", 0, 0);
    p.valueAt(Id::tongue, "TONGUE", 1, 0);
    p.valueAt(Id::buzz, "BUZZ", 0, 1);
    p.valueAt(Id::breath, "BREATH", 1, 1);
    p.valueAt(Id::air, "AIR", 0, 2);
    p.valueAt(Id::friction, "FRICTION", 1, 2);
    p.valueAt(Id::width, "WIDTH", 0, 3);
    p.valueAt(Id::vibrato, "VIBRATO", 1, 3);
    return page;
}

std::unique_ptr<Page> operatorPage(Context& ctx, int pair) {
    auto page = std::make_unique<Page>(ctx, "OPERATOR", [pair] { return "Pair " + std::to_string(pair + 1); });
    auto& p = *page;
    p.setTabs({"1", "2", "3", "4", "5", "6", "7", "8"}, [&ctx] { return ctx.pair; }, [&ctx](int i) { ctx.pair = i; });
    p.setRole("Tune the voiced peak and its noise partner.");
    p.leftValue(Id::algorithm, "ALGORITHM");
    p.leftValue(Id::index, "FM INDEX");
    const auto id = [pair](OperatorField f) { return operatorParam(pair, f); };
    using F = OperatorField;
    auto& g = p.display();
    g.setInsets(36, 27, 19, 22);
    const auto index = static_cast<std::size_t>(pair);
    Graph::Handle h;
    h.name = "Center · Voiced";
    h.x = static_cast<int>(id(F::center));
    h.y = static_cast<int>(id(F::voiced));
    h.place = [&ctx, index, id](bool played) {
        const auto values = played ? ctx.model.playedParams() : ctx.model.restParams();
        const auto a = played && ctx.model.sounding()
                           ? ctx.model.visuals().played
                           : articulate(values, ctx.model.sequence(), values[Id::seqPhase], ctx.model.visuals().live);
        const auto hz = formants(values, a)[index].hz;
        return visage::Point{static_cast<float>(std::log2(hz / 50.) / 9.), values[id(F::voiced)]};
    };
    h.pick = [&ctx, index, id](visage::Point u) {
        auto values = ctx.model.restParams();
        values[id(F::center)] = 0.f;
        const auto peak = formants(
            values, articulate(values, ctx.model.sequence(), values[Id::seqPhase], ctx.model.visuals().live))[index];
        ctx.model.set(
            id(F::center),
            ctx.model.throughRoutes(
                id(F::center),
                std::clamp(static_cast<float>(12. * std::log2(50. * std::exp2(u.x * 9.) / peak.hz)), -24.f, 24.f)));
        ctx.model.set(id(F::voiced), ctx.model.throughRoutes(id(F::voiced), u.y));
    };
    g.addHandle(std::move(h));
    g.watch = [&ctx] { return articulationKey(ctx.model); };
    g.onPaint = [&ctx, index, curves = std::make_shared<std::array<Trace, 8>>()](visage::Canvas& c, Graph& plot) {
        const auto params = ctx.model.playedParams();
        const auto& snap = ctx.model.visuals();
        const auto art =
            snap.active ? snap.played : articulate(params, ctx.model.sequence(), params[Id::seqPhase], snap.live);
        const auto peaks = formants(params, art);
        hba::kit::drawCaption(c, plot,
                              "VOICED  /  " + std::to_string(static_cast<int>(std::round(peaks[index].hz))) + " Hz");
        hba::kit::drawGrid(c, plot, {50, 25600, true}, {{100, "100"}, {400, "400"}, {1600, "1.6k"}, {6400, "6.4k"}},
                           {0, 1}, {{0, "0"}, {.5f, "50"}, {1, "100"}});
        for (std::size_t i = 0; i < 8; ++i) {
            auto& trace = (*curves)[i];
            const auto gain = params[operatorParam(static_cast<int>(i), OperatorField::voiced)];
            std::array<float, 513> values{};
            for (std::size_t j = 0; j < values.size(); j++)
                values[j] =
                    gain * static_cast<float>(profile(peaks[i], 50. * std::exp2(static_cast<double>(j) * 9. / 512.)));
            trace.set(values, 0, 1);
            trace.draw(c, plot, i == index ? Look::light : Look::ghost, i == index ? 0.f : -1.f);
        }
    };
    p.valueAt(id(F::center), "CENTER", 0, 0);
    p.valueAt(id(F::bandwidth), "BANDWIDTH", 1, 0);
    p.valueAt(id(F::skirt), "SKIRT", 0, 1);
    p.valueAt(Id::metal, "METAL", 1, 1);
    p.valueAt(id(F::voiced), "VOICED", 0, 2);
    p.valueAt(id(F::noise), "NOISE", 1, 2);
    p.valueAt(Id::friction, "FRICTION", 0, 3);
    p.valueAt(Id::attackNoise, "ONSET", 1, 3);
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
    p.tokens(ParamId::driveMode, "CURVE", 11.f, 11.f);
    p.chooser(ParamId::filtRouting, "ROUTING").setRelevant([&ctx] {
        return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass;
    });
    p.toggle(ParamId::limit, "Output ceiling limiter");

    auto& g = p.display();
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
    p.valueAt(ParamId::driveAmt, "DRIVE", 0, 0).setRelevant([&ctx] { return choiceOf(ctx, ParamId::driveMode) != 0; });
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::filt1Cutoff, "F1 CUTOFF", 0, 1);
    p.valueAt(ParamId::filt1Res, "F1 RES", 1, 1);
    p.valueAt(Id::buzz, "BUZZ", 0, 2);
    p.valueAt(Id::air, "AIR", 1, 2);
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 0, 3);
    p.valueAt(ParamId::ceiling, "CEILING", 1, 3).setRelevant([&ctx] { return flagOf(ctx, ParamId::limit); });
    return page;
}

std::unique_ptr<Page> filter1Page(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FILTER 1  ·  DRIVE", [&ctx] { return choiceText(ctx, ParamId::filt1Model); });
    Page& p = *page;
    p.setRole("Shape the first filter and choose a curve for the Shaper.");
    p.chooser(ParamId::filt1Model, "FILTER 1 MODEL");
    p.tokens(ParamId::driveMode, "SHAPER", 11.0f, 11.0f);
    p.toggle(ParamId::filtGainComp, "Quadratic Bass Gain Comp");

    auto& g = p.display();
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

    p.valueAt(ParamId::filt1Cutoff, "F1 CUTOFF", 0, 0);
    p.valueAt(ParamId::filt1Res, "F1 RES", 1, 0);
    auto& shp1Tape = p.valueAt(ParamId::filt1Shape, "SINE FB", 0, 1);
    shp1Tape.setRelevant([&ctx] { return filterHasShape(filt1ModelAt(choiceOf(ctx, ParamId::filt1Model))); });
    p.valueAt(ParamId::filt1EnvAmt, "F1 ENV AMT", 1, 1);
    p.valueAt(ParamId::focus, "FOCUS", 0, 2);
    p.valueAt(ParamId::filt1KeyTrack, "F1 KEY TRK", 1, 2);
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
    p.setRole("Split sends voiced peaks to Filter 1 and noise to Filter 2.");
    auto f2On = [&ctx] { return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass; };
    p.chooser(ParamId::filt2Model, "FILTER 2 MODEL");
    auto& routeTokens = p.tokens(ParamId::filtRouting, "DUAL ROUTING", 11.2f, 12.0f);
    routeTokens.setRelevant(f2On);
    p.toggle(ParamId::filtGainComp, "Quadratic Bass Gain Comp");

    auto& g = p.display();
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

    p.valueAt(ParamId::filt2Cutoff, "F2 CUTOFF", 0, 0).setRelevant(f2On);
    p.valueAt(ParamId::filt2Res, "F2 RES", 1, 0).setRelevant(f2On);
    auto& shp2Tape = p.valueAt(ParamId::filt2Shape, "SHAPE", 0, 1);
    shp2Tape.setRelevant([&ctx] { return filterHasShape(filt2ModelAt(choiceOf(ctx, ParamId::filt2Model))); });
    p.valueAt(ParamId::filt2EnvAmt, "F2 ENV AMT", 1, 1).setRelevant(f2On);
    p.valueAt(ParamId::filt2KeyTrack, "F2 KEY TRK", 0, 2).setRelevant(f2On);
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
    hba::kit::voicingColumn(p, voicing());

    // Three side-by-side interactive ADSR EnvGraphs across kCentreW (488 px = 3 * 156 + 2 * 10)
    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& fltGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::fltAttack, ParamId::fltDecay, ParamId::fltSustain,
                                               ParamId::fltRelease, [&ctx] { return ctx.model.visuals().fltEnvPeak; });
    auto& modGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::modAttack, ParamId::modDecay, ParamId::modSustain,
                                               ParamId::modRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.place(ampGraph, kCentreX, 28.0f, 156.0f, 114.0f);
    p.place(fltGraph, kCentreX + 166.0f, 28.0f, 156.0f, 114.0f);
    p.place(modGraph, kCentreX + 332.0f, 28.0f, 156.0f, 114.0f);

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 166.0f, kCentreW, 98.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "AMP ENVELOPE", p.px(kCentreX), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f);
        caps(canvas, ctx, "FILTER ENVELOPE", p.px(kCentreX + 166.0f), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f,
             visage::Font::kLeft, 0.0f, ember());
        caps(canvas, ctx, "MOD ENVELOPE", p.px(kCentreX + 332.0f), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f,
             visage::Font::kLeft, 0.0f, ice());
    };

    p.valueAt(ParamId::ampAttack, "AMP ATTACK", 0, 0);
    p.valueAt(ParamId::ampRelease, "AMP RELEASE", 1, 0);
    p.valueAt(ParamId::fltAttack, "FLT ATTACK", 0, 1);
    p.valueAt(ParamId::fltDecay, "FLT DECAY", 1, 1);
    p.valueAt(ParamId::modDecay, "MOD DECAY", 0, 2);
    p.valueAt(ParamId::modRelease, "MOD RELEASE", 1, 2);
    p.valueAt(ParamId::velToAmp, "VEL -> AMP", 0, 3);
    p.valueAt(ParamId::velToFilt, "VEL -> FILT", 1, 3);
    return page;
}

// ============================================================================
// 6. SPACE & OUTPUT PAGE (Symphonic Ensemble, 6-Stage Phaser, Hadamard Crystal Echo)
// ============================================================================
std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  ·  OUTPUT", [] { return std::string("Crystal Space"); });
    Page& p = *page;
    p.setRole("Three-phase ensemble, 6-stage stereo phaser, and 8-tap Hadamard crystal echo.");
    p.toggle(ParamId::echoSync, "Sync Echo to Tempo");
    auto& divChooser = p.chooser(ParamId::echoDiv, "ECHO DIVISION");
    divChooser.setRelevant([&ctx] { return flagOf(ctx, ParamId::echoSync); });
    p.toggle(ParamId::limit, "Output Ceiling Limiter");
    p.toggle(ParamId::touchPlay, "Stage Touch Play");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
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
    p.value(ParamId::chorusRate, "ENS RATE", kCentreX, kSubY, kSubW);
    p.value(ParamId::phaserFeedback, "PHS FB", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::echoDiffusion, "DIFFUSE", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::echoDamp, "DAMP", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::ceiling, "CEILING", kCentreX + 4.0f * kSubPitch, kSubY, kSubW).setRelevant([&ctx] {
        return flagOf(ctx, ParamId::limit);
    });

    p.valueAt(ParamId::chorusMix, "ENSEMBLE", 0, 0);
    p.valueAt(ParamId::chorusDepth, "ENS DEPTH", 1, 0);
    p.valueAt(ParamId::phaserMix, "PHASER", 0, 1);
    p.valueAt(ParamId::phaserRate, "PHASER RATE", 1, 1);
    p.valueAt(ParamId::echoMix, "ECHO MIX", 0, 2);
    auto& echoTimeTape = p.valueAt(ParamId::echoTime, "ECHO TIME", 1, 2);
    echoTimeTape.setRelevant([&ctx] { return !flagOf(ctx, ParamId::echoSync); });
    p.valueAt(ParamId::echoFeedback, "ECHO FB", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ============================================================================
// 7. SHARED MOTION MODULATOR & MATRIX PAGES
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

struct StepPencil {
    Context& ctx;
    int selected = 0;
    int previous = -1;
    float height = 0;
    bool pitch = false;
    std::array<bool, kPatternSteps> touched{};

    static int column(float x) { return std::clamp(static_cast<int>(x * kPatternSteps), 0, kPatternSteps - 1); }
    Id target(int i) const { return pitch ? stepPitch(i) : stepVelocity(i); }
    void draw(visage::Point u) {
        selected = column(u.x);
        if (previous < 0)
            previous = selected;
        int count = std::abs(selected - previous);
        for (int n = count ? 1 : 0; n <= count; ++n) {
            int i = previous + (selected < previous ? -n : n);
            const float v = count ? std::lerp(height, u.y, static_cast<float>(n) / static_cast<float>(count)) : u.y;
            auto& open = touched[static_cast<std::size_t>(i)];
            const auto id = target(i);
            if (!open) {
                ctx.settle(static_cast<int>(id));
                ctx.model.beginJoined(id);
                open = true;
            }
            ctx.model.set(id, pitch ? std::round(48.f * v - 24.f) : (v < .075f ? 0.f : v));
        }
        height = u.y;
        previous = selected;
    }
    void press(bool isPitch, visage::Point u) {
        pitch = isPitch;
        ctx.model.beginMatrixEdit();
        draw(u);
    }
    void release() {
        if (previous < 0)
            return;
        for (int i = 0; i < kPatternSteps; ++i)
            if (touched[static_cast<std::size_t>(i)])
                ctx.model.end(target(i));
        touched = {};
        ctx.model.endMatrixEdit();
        previous = -1;
    }
};

void stepLane(Page& p, Context& ctx, const std::shared_ptr<StepPencil>& pen, bool pitch) {
    auto& g = p.display(kCentreX, pitch ? 14.f : 203.f, kCentreW, pitch ? 184.f : 64.f);
    g.setInsets(0, pitch ? 18.f : 8.f, 0, pitch ? 18.f : 8.f);
    g.plotOnly = true;
    g.animate = {};
    g.watch = [&ctx, pen, pitch] {
        Key key;
        key.add(ctx.model.get(Id::patternLength));
        key.add(ctx.model.get(Id::patternMode));
        key.add(static_cast<float>(ctx.model.visuals().patternStep));
        key.add(static_cast<float>(pen->selected));
        for (int i = 0; i < kPatternSteps; i++) {
            key.add(ctx.model.get(stepVelocity(i)));
            if (pitch)
                key.add(ctx.model.get(stepPitch(i)));
        }
        return key.asFloat();
    };
    g.setParts({[](visage::Point u) { return StepPencil::column(u.x); },
                [pen, pitch](int, visage::Point u) { pen->press(pitch, u); }, [pen](visage::Point u) { pen->draw(u); },
                [pen] { pen->release(); }});
    g.describe = [&ctx, pitch](visage::Point u) {
        const int i = StepPencil::column(u.x);
        const auto id = pitch ? stepPitch(i) : stepVelocity(i);
        return "Step " + std::to_string(i + 1) + (pitch ? " pitch " : " velocity ") +
               ctx.model.format(id, ctx.model.get(id)) +
               (pitch ? " · Drag across steps to write a tune." : " · Drag to zero for a rest.");
    };
    g.onPaint = [&ctx, pitch, pen](visage::Canvas& c, Graph& plot) {
        const int length = static_cast<int>(ctx.model.get(Id::patternLength));
        const float w = plot.plotW() / kPatternSteps, h = plot.plotH(), top = plot.plotY();
        const auto& theme = ctx.theme;
        for (int j = 0; j <= 4; j++)
            hline(c, plot.plotX(), plot.toY(static_cast<float>(j) / 4), plot.plotW(), plot.px(1),
                  theme.inkA(j == 2 ? .16f : .06f));
        for (int i = 0; i < kPatternSteps; ++i) {
            const float x = plot.plotX() + w * static_cast<float>(i);
            const bool current = i == ctx.model.visuals().patternStep;
            const bool selected = i == pen->selected;
            const auto color = pitch ? ember() : ice();
            const float vel = ctx.model.get(stepVelocity(i));
            const float a = i < length ? 1.f : .2f;
            const int offset = static_cast<int>(ctx.model.get(stepPitch(i)));
            const float y = plot.toY(.5f + static_cast<float>(offset) / 48.f);
            vline(c, x, top, h, plot.px(1), theme.inkA(i % 4 ? .06f : .20f));
            if (selected || current || i == plot.hoveredPart()) {
                c.setColor(hba::ui::colour::withAlpha(color, current ? .19f : .08f));
                c.rectangle(x, top, w, h);
            }
            if (pitch) {
                tabular(c, ctx, std::to_string(i + 1), x, 0, plot.px(13), 9.5f, selected || current ? 1.f : .51f,
                        Weight::regular, visage::Font::kCenter, w, selected || current ? color : theme.ink);
                tabular(c, ctx, vel == 0.f ? "–" : (offset > 0 ? "+" : "") + std::to_string(offset), x,
                        top + h + plot.px(5), plot.px(12), 10.f, .84f * a, Weight::regular, visage::Font::kCenter, w);
                c.setColor(hba::ui::colour::withAlpha(color, a * vel * .12f));
                c.rectangle(x + plot.px(3), std::min(y, plot.toY(.5f)), w - plot.px(6), std::abs(y - plot.toY(.5f)));
            }
            c.setColor(
                hba::ui::colour::withAlpha(current ? theme.ink : color, a * (vel == 0.f ? .16f : .56f + .44f * vel)));
            const auto bar = pitch ? plot.px(6) : std::max(plot.px(2), vel * h);
            c.roundedRectangle(x + plot.px(3), pitch ? y - bar * .5f : top + h - bar, w - plot.px(6), bar,
                               plot.px(1.5f));
        }
        vline(c, plot.plotX() + w * static_cast<float>(length), top, h, plot.px(1), theme.inkA(.5f));
    };
}

std::unique_ptr<Page> patternPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "NOTES", [] { return std::string("Pattern"); });
    auto& p = *page;
    p.setRole("Hold a key for a sequence or a chord for an arp. Draw pitch above and velocity below. Zero rests.");
    p.tokens(Id::patternMode, "PLAYBACK", 10.5f, 9.f);
    p.tokens(Id::patternRate, "STEP RATE", 11.f, 11.f);
    auto pen = std::make_shared<StepPencil>(StepPencil{ctx});
    stepLane(p, ctx, pen, true);
    stepLane(p, ctx, pen, false);
    p.valueAt(Id::patternLength, "STEPS", 0, 0);
    p.valueAt(Id::patternGate, "GATE", 1, 0);
    p.valueAt(Id::patternSwing, "SWING", 0, 1);
    p.valueAt(Id::sequence, "FSEQ DEPTH", 1, 1);
    for (int j = 0; j < 2; ++j) {
        auto& b = p.own<hba::kit::TextButton>(ctx, j ? "Next step  →" : "←  Prev step", [pen, j] {
            pen->selected = (pen->selected + (j ? 1 : -1) + kPatternSteps) % kPatternSteps;
        });
        p.place(b, hba::kit::kRightX + (j ? 160.f : 0.f), 141.f, 136.f, 28.f);
    }
    std::array<std::array<hba::kit::Tape*, 2>, kPatternSteps> editors{};
    for (int i = 0; i < kPatternSteps; ++i) {
        const auto num = std::to_string(i + 1);
        auto& pair = editors[static_cast<std::size_t>(i)];
        pair = {&p.valueAt(stepPitch(i), ("PITCH  " + num).c_str(), 0, 3),
                &p.valueAt(stepVelocity(i), ("VELOCITY  " + num).c_str(), 1, 3)};
        for (auto* t : pair)
            t->setVisible(i == 0);
    }
    p.onTick = [editors, pen, shown = 0]() mutable {
        if (shown == pen->selected)
            return false;
        for (auto* t : editors[static_cast<std::size_t>(shown)])
            t->setVisible(false);
        shown = pen->selected;
        for (auto* t : editors[static_cast<std::size_t>(shown)])
            t->setVisible(true);
        return true;
    };
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(sequencePage(ctx));
        addPage(mouthPage(ctx));
        for (int i = 0; i < 8; i++)
            addPage(operatorPage(ctx, i));
        addPage(filter1Page(ctx));
        addPage(shaperPage(ctx));
        addPage(filter2Page(ctx));
        addPage(envelopesPage(ctx));
        addPage(spacePage(ctx));
        addPage(patternPage(ctx));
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
            return static_cast<std::size_t>(kStationCount + 7 + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pageCount() - 1;
        case Focus::operators:
            return static_cast<std::size_t>(2 + context_.pair);
        default:
            return static_cast<std::size_t>(context_.focus) + (context_.focus > Focus::operators ? 7u : 0u);
        }
    }
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace tf::ui
