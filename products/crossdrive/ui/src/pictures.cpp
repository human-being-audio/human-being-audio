// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"
#include "panels.h"

#include <array>
#include <numbers>

namespace xd::ui {
using hba::kit::Trace;
using Look = Trace::Look;
using P = ParamId;

float pictureKey(const Context& ctx) {
    Key k;
    k(ctx.model.wiredKey())(ctx.model.sounding() ? 1.0 : 0.0)(ctx.model.filterRate());
    for (auto i = static_cast<int>(P::lowMid); i <= static_cast<int>(P::mix); ++i)
        k(ctx.model.get(static_cast<P>(i)));
    k(ctx.model.get(P::shape))(ctx.model.get(P::inputGain));
    for (auto id : kPoints)
        k(ctx.model.get(id));
    for (auto id : kBandWet)
        k(ctx.model.get(id));
    return k.asFloat();
}

namespace {
void follow(Context& ctx, Graph& graph) {
    graph.watch = [&ctx] { return pictureKey(ctx); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
}

float played(const Context& ctx, P id, bool live) {
    return live ? ctx.model.played(static_cast<int>(id)) : ctx.model.restParams()[id];
}

// Each spine passes through the played amount. Its ribbon opens with that pair's
// pre-return peak, travelling to the right one reading per visible frame.
struct Bridges {
    static constexpr int kRibs = 17;
    static constexpr int kPoints = 129;
    using Row = std::array<float, kPoints>;
    struct Pair {
        std::array<visage::GraphData, kRibs> threads;
        Row peaks{};
        Smooth pulse;
    };
    std::array<Pair, 3> pairs{};
    std::array<Smooth, 3> bands{};
    Row arch{};
    Smooth presence;
    std::array<std::array<Row, kRibs>, 2> twist{};

    Bridges() {
        for (auto& pair : pairs)
            for (auto& line : pair.threads)
                line.setNumPoints(kPoints);
        for (std::size_t j = 0; j < arch.size(); ++j) {
            const float u = static_cast<float>(j) / (kPoints - 1);
            arch[j] = std::pow(4 * u * (1 - u), 0.67f);
            for (std::size_t i = 0; i < twist.size(); ++i)
                for (std::size_t n = 1; n < twist[i].size(); ++n) {
                    const float t = static_cast<float>(n - 1) / (kRibs - 2);
                    const float phase = 2 * std::numbers::pi_v<float> * ((i == 1 ? 1.55f : 1.0f) * u + 0.34f * t);
                    twist[i][n][j] = 0.50f + 0.48f * std::cos(phase);
                }
        }
    }

    bool advance(Context& ctx) {
        const bool live = ctx.model.sounding();
        presence.target = live ? 1.0f : 0.0f;
        const bool fading = presence.step(ctx.dt, 0.065f);
        if (!live && !fading)
            return false;
        const auto& levels = ctx.model.visuals().engine.stemPeaks;
        const auto followPeak = [&](Smooth& p, float peak) {
            if (!live)
                p.snap(0);
            else {
                p.target = std::min(1.0f, std::sqrt(peak));
                p.step(ctx.dt, p.target > p.value ? 0.022f : 0.095f);
            }
        };
        for (std::size_t i = 0; i < pairs.size(); ++i) {
            auto& pair = pairs[i];
            followPeak(bands[i], levels[i]);
            followPeak(pair.pulse, levels[i + 3]);
            if (presence.value == 0.0f)
                pair.peaks.fill(0);
            else {
                std::move_backward(pair.peaks.begin(), pair.peaks.end() - 1, pair.peaks.end());
                pair.peaks.front() = pair.pulse.value;
            }
        }
        return live || fading;
    }

    void paint(visage::Canvas& c, Context& ctx, const Graph& g) {
        using hba::ui::colour::lerpArgb;
        using hba::ui::colour::withAlpha;
        const auto now = ctx.model.playedParams();
        const auto& rest = ctx.model.restParams();
        const int solo = now.choice(P::solo);
        const auto px = [&g](float size) { return g.px(size); };
        const auto& t = ctx.theme;
        const float y = g.toY(0);
        hline(c, g.plotX(), y, g.plotW(), px(1), t.inkA(0.12f));
        for (int mark = 1; mark < 32; ++mark) {
            const float x = g.toX(static_cast<float>(mark) / 32), h = px(mark % 4 == 0 ? 8 : 4);
            vline(c, x, y - h * 0.5f, h, 1, t.inkA(0.20f));
        }
        for (const std::size_t i : {1u, 0u, 2u}) {
            const float centre = kLinkX[i], half = i == 1 ? 0.50f : 0.25f;
            const float amount = now[kLinks[i]];
            const float x = g.toX(centre - half), w = g.plotW() * 2 * half;
            auto& pair = pairs[i];
            const float top = g.toY(heightOf(i, amount)), h = y - top;
            const float weight = solo == 0 || solo == static_cast<int>(i + 4) ? 1.0f : 0.20f;
            const unsigned colour = linkColour(i);
            const float light = weight * (0.55f + amount * 0.28f + pair.pulse.value * 0.16f);
            const auto& ribbons = twist[i == 1 ? 1 : 0];
            for (std::size_t n = 0; n < pair.threads.size(); ++n) {
                auto& line = pair.threads[n];
                for (int j = 0; j < kPoints; ++j) {
                    const auto k = static_cast<std::size_t>(j);
                    const float depth = 0.50f + 0.40f * pair.peaks[k] * presence.value;
                    line[j] = 1.0f - arch[k] * (1.0f - depth * ribbons[n][k]);
                }
                if (n == 0) {
                    c.setColor(withAlpha(colour, light * 0.085f));
                    c.graphFill(line, x, top, w, h, 1.0f);
                    continue;
                }
                const float edge = std::abs(1.0f - 2.0f * static_cast<float>(n - 1) / (kRibs - 2));
                c.setColor(withAlpha(lerpArgb(colour, t.ink, edge * 0.28f), light * (0.25f + 0.53f * edge * edge)));
                c.graphLine(line, x, top, w, h, px(1.05f));
            }
            for (const auto& [width, alpha] : {std::pair{17.0f, 0.06f}, {7.0f, 0.18f}, {1.8f, 1.0f}}) {
                c.setColor(withAlpha(colour, light * alpha));
                c.graphLine(pair.threads.front(), x, top, w, h, px(width));
            }
        }
        for (std::size_t i = 0; i < pairs.size(); ++i) {
            const float cx = g.toX(kLinkX[i]);
            const auto id = kLinks[i];
            const float labelY = g.toY(heightOf(i, std::max(now[id], rest[id]))) - px(33);
            const unsigned colour = linkColour(i);
            const float alpha = solo == 0 || solo == static_cast<int>(i + 4) ? 1.0f : 0.55f;
            c.setColor(t.bgA(0.94f));
            c.roundedRectangle(cx - px(63), labelY, px(126), px(24), px(5));
            c.setColor(withAlpha(colour, (0.18f + 0.65f * g.glow(i)) * alpha));
            c.roundedRectangleBorder(cx - px(63), labelY, px(126), px(24), px(5), px(1));
            text(c, ctx, std::string(spec(id).name), cx - px(52), labelY, px(68), px(24), 11.5f, alpha, Weight::medium);
            tabular(c, ctx, ctx.model.format(id, now[id]), cx + px(11), labelY, px(24), 12.2f, alpha, Weight::semibold,
                    visage::Font::kRight, px(41), colour);
            const float rx = g.toX(static_cast<float>(i) * 0.5f);
            const float pulse = bands[i].value;
            const bool selected = solo == static_cast<int>(i + 1);
            const auto tint = linkColour(i);
            c.setColor(t.bg);
            c.roundedRectangle(rx - px(30), y - px(12), px(60), px(24), px(6));
            c.setColor(withAlpha(tint, selected ? .40f : .06f + .15f * pulse));
            c.roundedRectangle(rx - px(30), y - px(12), px(60), px(24), px(6));
            c.setColor(withAlpha(tint, selected ? 1.f : .35f + .38f * pulse));
            c.roundedRectangleBorder(rx - px(30), y - px(12), px(60), px(24), px(6), px(selected ? 1.7f : 1.f));
        }
    }
};
} // namespace

void linksGraph(Context& ctx, Graph& g) {
    g.setInsets(48, 36, 48, 18);
    for (std::size_t i = 0; i < 3; ++i) {
        const auto id = kLinks[i];
        auto h = hba::kit::handleY(ctx.model, {}, id);
        h.grabOnly = true;
        h.place = [&ctx, i, id](bool live) { return visage::Point{kLinkX[i], heightOf(i, played(ctx, id, live))}; };
        h.pick = [&ctx, i, id](visage::Point u) {
            const float value = (u.y - heightOf(i, 0)) / (heightOf(i, 1) - heightOf(i, 0));
            ctx.model.set(id, ctx.model.throughRoutes(id, std::clamp(value, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h));
    }
    auto b = std::make_shared<Bridges>();
    g.watch = [&ctx] { return pictureKey(ctx); };
    g.animate = [&ctx, b] { return b->advance(ctx); };
    g.onPaint = [&ctx, b](visage::Canvas& c, Graph& graph) { b->paint(c, ctx, graph); };
}

void TransferPlot::refine(const CurveShape& shape, Vertex a, Vertex b, int depth) {
    const double mid = .5 * (a.x + b.x);
    const double value = shape(mid);
    if (depth && std::abs(value - .5 * (a.y + b.y)) > .0012) {
        refine(shape, a, {mid, value}, depth - 1);
        refine(shape, {mid, value}, b, depth - 1);
        return;
    }
    // Saturated tails can cover hundreds of samples with one straight line.
    if (line.size() > 1 && std::abs(b.y - a.y) < 1.e-8 && std::abs(b.y - line[line.size() - 2].y) < 1.e-8)
        line.back() = b;
    else
        line.push_back(b);
}

void TransferPlot::set(const Circuit& circuit) {
    line.clear();
    const auto& shape = circuit.shape;
    const double end = std::min(circuit.drive, shape.mode == Shape::draw ? 1. : 16.);
    line.push_back({-circuit.drive, shape(-circuit.drive)});
    if (circuit.drive > end)
        line.push_back({-end, shape(-end)});
    const int stop = static_cast<int>(std::ceil(end * 8));
    for (int k = 1 - stop; k <= stop; ++k) {
        const double x = std::min(end, static_cast<double>(k) / 8);
        refine(shape, line.back(), {x, shape(x)}, 9);
    }
    if (circuit.drive > end)
        line.push_back({circuit.drive, shape(circuit.drive)});
    for (auto& point : line)
        point.x = .5 + .5 * point.x / circuit.drive;
}

double TransferPlot::at(double unit) const {
    auto next = std::lower_bound(line.begin(), line.end(), unit, [](Vertex p, double u) { return p.x < u; });
    if (next == line.begin())
        return next->y;
    if (next == line.end())
        return line.back().y;
    const auto& a = *(next - 1);
    return std::lerp(a.y, next->y, (unit - a.x) / (next->x - a.x));
}

void TransferPlot::miniature(visage::Canvas& c, float x, float y, float w, float h, float thickness,
                             unsigned colour) const {
    const auto px = [&](Vertex point) {
        return visage::Point{x + w * static_cast<float>(point.x), y + h * (.5f - static_cast<float>(point.y / 3.4))};
    };
    c.setColor(colour);
    auto last = px(line.front());
    for (std::size_t i = 1; i < line.size(); ++i) {
        const auto cur = px(line[i]);
        c.segment(last.x, last.y, cur.x, cur.y, thickness, true);
        last = cur;
    }
}

void TransferPlot::draw(visage::Canvas& c, const Graph& graph) {
    const auto& t = graph.context().theme;
    const float x = graph.plotX(), y = graph.plotY(), w = graph.plotW(), h = graph.plotH();
    if (shade_.numPoints() != 513)
        shade_.setNumPoints(513);
    for (int i = 0; i < 513; ++i)
        shade_[i] = .5f - static_cast<float>(at(static_cast<double>(i) / 512) / 3.4);
    c.setColor(t.accentA(.07f));
    c.graphFill(shade_, x, y, w, h, .5f);
    miniature(c, x, y, w, h, graph.px(4.f), t.accentA(.12f));
    miniature(c, x, y, w, h, graph.px(1.6f), hba::ui::colour::lerpArgb(t.accent, t.ink, .45f));
}

void transferGraph(Context& ctx, Graph& g, bool compact) {
    g.setInsets(12, 23, 12, compact ? 9 : 24);
    // Marker at a shaper input of 0.84 after Drive. Its abscissa moves inversely with the gain.
    auto drive = hba::kit::handleX(ctx.model, "Drive", P::drive);
    drive.grabOnly = true;
    drive.shown = [&ctx, compact] { return compact || !isDrawingShape(ctx); };
    drive.place = [&ctx](bool live) {
        const auto p = live ? ctx.model.playedParams() : ctx.model.restParams();
        const Circuit shaper(p);
        return visage::Point{0.5f + static_cast<float>(0.42 / shaper.drive),
                             0.5f + static_cast<float>(shaper.shape(0.84) / 3.4)};
    };
    drive.pick = [&ctx](visage::Point u) {
        const double d = hba::dsp::gainToDb(0.42 / std::max(0.001, static_cast<double>(u.x) - 0.5));
        ctx.model.set(P::drive, ctx.model.throughRoutes(P::drive, std::clamp(d, 0.0, 36.0)));
    };
    g.addHandle(std::move(drive));
    // At a fixed negative input the transfer is affine in either Fold or Bias. Use the
    // two endpoints of the real transfer to invert that axis, including the current Edge.
    for (const P id : {P::fold, P::bias}) {
        auto h = hba::kit::handleY(ctx.model, std::string(spec(id).name), id);
        h.grabOnly = true;
        h.shown = [&ctx] { return ctx.model.get(P::shape) == static_cast<float>(Shape::classic); };
        const double x = id == P::fold ? -0.9 : -0.6;
        h.place = [&ctx, x](bool live) {
            const Circuit circuit(live ? ctx.model.playedParams() : ctx.model.restParams());
            return visage::Point{static_cast<float>(0.5 + 0.5 * x),
                                 static_cast<float>(0.5 + circuit.shape(x * circuit.drive) / 3.4)};
        };
        // On a folding law the same point can pass through zero, or move
        // backwards. Keep the dot on the law, and use a relative vertical drag.
        auto relative = h;
        relative.follow = false;
        relative.shown = [&ctx] {
            return !isDrawingShape(ctx) && ctx.model.get(P::shape) != static_cast<float>(Shape::classic);
        };
        g.addHandle(std::move(relative));
        h.pick = [&ctx, x, id](visage::Point u) {
            auto p = ctx.model.restParams();
            const auto at = [&](float value) {
                p[id] = value;
                const Circuit circuit(p);
                return circuit.shape(x * circuit.drive);
            };
            const double lo = at(0), hi = at(1);
            if (std::abs(hi - lo) < 1.e-7)
                return;
            const double value = (3.4 * (static_cast<double>(u.y) - 0.5) - lo) / (hi - lo);
            ctx.model.set(id, ctx.model.throughRoutes(id, std::clamp(value, static_cast<double>(spec(id).min), 1.0)));
        };
        g.addHandle(std::move(h));
    }
    follow(ctx, g);
    g.onPaint = [&ctx, compact, plot = std::make_shared<TransferPlot>()](visage::Canvas& c, Graph& graph) {
        const auto p = ctx.model.playedParams();
        const Circuit circuit(p);
        hba::kit::drawGrid(c, graph, {-1, 1},
                           {{-1, compact ? "" : "-1"},
                            {-0.5f, ""},
                            {0, compact ? "" : "0", true},
                            {0.5f, ""},
                            {1, compact ? "" : "+1"}},
                           {-1.7f, 1.7f}, {{-1, compact ? "" : "-1"}, {0, "", true}, {1, compact ? "" : "+1"}});
        hba::kit::drawCaption(c, graph, compact ? "DRIVEN TRANSFER" : "TRANSFER   /   BEFORE COMPENSATION");
        plot->set(circuit);
        plot->draw(c, graph);
    };
}

static float tagLeft(const Graph& graph, std::size_t i) {
    const float x = graph.toX(graph.unitOf(i).x);
    return std::clamp(x + graph.px(i ? 2 : -76), graph.plotX(), graph.toX(1) - graph.px(74));
}

void crossoverGraph(Context& ctx, Graph& g) {
    g.setInsets(24, 5, 24, 22);
    for (const auto id : kSplits) {
        auto h = hba::kit::handleX(ctx.model, std::string(spec(id).name), id);
        h.grabOnly = true;
        throughRoutesX(
            ctx, h, id, [](float hz) { return kFrequency.unit(hz); }, [](float u) { return kFrequency.value(u); },
            0.5f);
        g.addHandle(std::move(h));
    }
    follow(ctx, g);
    {
        struct SplitDrag {
            ParamId id{};
            float offset{};
            bool open{};
        };
        // The frequency tag and the rest of its line drag the same split without jumping it on a click.
        auto drag = std::make_shared<SplitDrag>();
        g.setParts({.at =
                        [&g](visage::Point u) {
                            for (std::size_t i = 0; i < kSplits.size(); ++i) {
                                const float dx = (u.x - g.unitOf(i).x) * g.plotW();
                                const float inTag = g.toX(u.x) - tagLeft(g, i);
                                if (std::abs(dx) < g.px(10) ||
                                    (u.y >= 1.f - g.px(22) / g.plotH() && inTag >= 0 && inTag <= g.px(74)))
                                    return static_cast<int>(i);
                            }
                            return -1;
                        },
                    .press =
                        [&g, drag](int i, visage::Point u) {
                            drag->id = kSplits[static_cast<std::size_t>(i)];
                            drag->offset = g.unitOf(static_cast<std::size_t>(i)).x - u.x;
                        },
                    .drag =
                        [&ctx, drag](visage::Point u) {
                            const auto id = drag->id;
                            if (!drag->open) {
                                ctx.settle(static_cast<int>(id));
                                ctx.model.begin(id);
                                drag->open = true;
                            }
                            const auto hz =
                                std::clamp(kFrequency.value(u.x + drag->offset), spec(id).min, spec(id).max);
                            ctx.model.set(id, ctx.model.throughRoutes(id, hz));
                        },
                    .release =
                        [&ctx, drag] {
                            if (drag->open)
                                ctx.model.end(drag->id);
                            drag->open = false;
                        }});
    }
    g.onPaint = [&ctx, traces = std::make_shared<std::array<Trace, 4>>()](visage::Canvas& c, Graph& graph) {
        const Params p = ctx.model.playedParams();
        const auto& t = ctx.theme;
        for (const auto& tick : hba::kit::frequencyLines(20, 20000)) {
            const float x = graph.toX(kFrequency.unit(tick.at));
            vline(c, x, graph.plotY(), graph.plotH(), 1, t.inkA(tick.major ? .14f : .067f));
            tabular(c, ctx, tick.label, x - graph.px(20), graph.toY(0) + graph.px(4), graph.px(14), 10, .68f,
                    Weight::medium, visage::Font::kCenter, graph.px(40));
        }
        hline(c, graph.plotX(), graph.toY(.5f), graph.plotW(), 1, t.inkA(.11f));
        if (ctx.model.sounding()) {
            auto& shade = (*traces)[3];
            shade.set(ctx.model.visuals().inputSpectrumDb, -90, 0);
            shade.draw(c, graph, Look::shade, 0.0f);
        }
        const auto values = splitPlot<257>(p, ctx.model.filterRate());
        for (std::size_t i = 0; i < 3; ++i) {
            auto& trace = (*traces)[i];
            trace.setTint(linkColour(i));
            trace.set(values[i], 0, 1);
            trace.draw(c, graph, Look::light, 0.0f);
        }
        for (std::size_t i = 0; i < kSplits.size(); ++i) {
            const float x = graph.toX(graph.unitOf(i).x);
            const float y = graph.plotY();
            const float tag = tagLeft(graph, i);
            const auto colour = linkColour(i * 2);
            const bool hot = graph.glow(i) > .01f || graph.hoveredPart() == static_cast<int>(i);
            vline(c, x, y, graph.plotH(), graph.px(hot ? 2.5f : 1.5f), colour);
            c.setColor(ctx.theme.bgA(.94f));
            c.roundedRectangle(tag, y, graph.px(74), graph.px(22), graph.px(4));
            c.setColor(hba::ui::colour::withAlpha(colour, hot ? .94f : .52f));
            c.roundedRectangleBorder(tag, y, graph.px(74), graph.px(22), graph.px(4), graph.px(1));
            const auto id = kSplits[i];
            tabular(c, ctx, hba::core::formatValueText(ctx.model.restParams()[id], {Unit::hz}), tag, y, graph.px(22),
                    11.6f, 1.f, Weight::semibold, visage::Font::kCenter, graph.px(74), colour);
        }
    };
}

// A post-split probe. These are the same taps as Low, Mid and High solo,
// including their clean fraction and gain compensation, before Return.
BandProbe probeBand(const Params& p, std::size_t i) {
    BandProbe result;
    const Circuit circuit(p);
    const double input = hba::dsp::dbToGain(p[P::inputGain]);
    constexpr auto sine = [](double u) { return std::sin(2 * std::numbers::pi * u); };
    const double peak = hba::dsp::dbToGain(-12.);
    for (std::size_t j = 0; j < result.dry.size(); ++j) {
        const double sample = peak * sine(static_cast<double>(j) / (result.dry.size() - 1));
        const double driven = circuit.shape(circuit.feeds[i] * (input * sample));
        const double stem = circuit.bandWet[i] * driven + circuit.bypass[i] * sample;
        result.dry[j] = static_cast<float>(sample);
        result.wet[j] = static_cast<float>(circuit.compensate * stem);
        result.peak = std::max(result.peak, std::abs(result.wet[j]));
    }
    // Very high feed can traverse the entire transfer between two samples.
    // Locate its corners in phase and retain narrow peaks at both crossings.
    auto probe = circuit;
    probe.drive = circuit.feeds[i] * input * peak;
    TransferPlot transfer;
    transfer.set(probe);
    for (const auto& point : transfer.line) {
        const double u = std::clamp(2. * point.x - 1., -1., 1.);
        const float tip =
            static_cast<float>(circuit.compensate * (circuit.bandWet[i] * point.y + circuit.bypass[i] * peak * u));
        result.peak = std::max(result.peak, std::abs(tip));
        const double phase = std::asin(u) / (2. * std::numbers::pi);
        for (double at : {phase < 0 ? 1. + phase : phase, .5 - phase}) {
            const auto j = std::min(static_cast<std::size_t>(at * (result.wet.size() - 1)), result.wet.size() - 2);
            const auto [lo, hi] = std::minmax(result.wet[j], result.wet[j + 1]);
            const float base = std::clamp(tip, lo, hi);
            if (std::abs(tip - base) > .001f)
                result.excursions.push_back({static_cast<float>(at), base, tip});
        }
    }
    return result;
}

void bandPad(Context& ctx, Graph& g, std::size_t i) {
    constexpr std::array names{"LOW", "MID", "HIGH"};
    const auto feed = kFeeds[i], wet = kBandWet[i];
    const hba::kit::Axis db{spec(feed).min, spec(feed).max};
    auto h = hba::kit::handle(ctx.model, std::string(names[i]), feed, wet);
    h.place = [&ctx, feed, wet, db](bool live) {
        return visage::Point{db.unit(played(ctx, feed, live)), played(ctx, wet, live)};
    };
    h.pick = [&ctx, feed, wet, db](visage::Point u) {
        ctx.model.set(feed, ctx.model.throughRoutes(feed, db.value(u.x)));
        ctx.model.set(wet, ctx.model.throughRoutes(wet, u.y));
    };
    g.setInsets(10, 35, 10, 41);
    g.plotOnly = true;
    g.addHandle(std::move(h));
    follow(ctx, g);
    g.onPaint = [&ctx, i, db, label = names[i], traces = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& c,
                                                                                                   Graph& graph) {
        const auto& t = ctx.theme;
        const auto hue = linkColour(i);
        const auto colour = [hue](float amount) { return hba::ui::colour::withAlpha(hue, amount); };
        const auto data = probeBand(ctx.model.playedParams(), i);
        const float limit = std::max(data.peak, static_cast<float>(hba::dsp::dbToGain(-12.))) * 1.29f;
        const float x = graph.plotX(), y = graph.plotY(), w = graph.plotW(), height = graph.plotH();
        const auto u = graph.unitOf(0);
        caps(c, ctx, label, x, graph.px(3), graph.px(13), .97f, 10, visage::Font::kLeft, w, hue);
        const auto peak =
            data.peak > 1.e-5f
                ? hba::core::formatValueText(static_cast<float>(hba::dsp::gainToDb(data.peak)), {Unit::dB})
                : std::string("Silent");
        tabular(c, ctx, peak, x, graph.px(3), graph.px(13), 10, .78f, Weight::medium, visage::Font::kRight, w);
        c.setColor(colour(.035f + .045f * graph.glow(0)));
        c.roundedRectangle(x, y, w, height, graph.px(5));
        c.setColor(colour(.18f + .4f * graph.glow(0)));
        c.roundedRectangleBorder(x, y, w, height, graph.px(5), graph.px(1));
        for (float level : {.25f, .5f, .75f})
            hline(c, x, graph.toY(level), w, 1, t.inkA(level == .5f ? .15f : .065f));
        for (float value : {-12.f, 0.f, 12.f})
            vline(c, graph.toX(db.unit(value)), y, height, 1, t.inkA(value == 0.f ? .19f : .065f));
        auto& [ref, voice] = *traces;
        ref.set(data.dry, -limit, limit);
        ref.draw(c, graph, Look::ghost);
        voice.setTint(hue);
        voice.set(data.wet, -limit, limit);
        voice.draw(c, graph, Look::light, .5f);
        c.setColor(hue);
        for (const auto& corner : data.excursions) {
            const float at = graph.toX(corner.phase);
            const auto yAt = [&](float a) { return graph.toY(.5f + .5f * a / limit); };
            c.segment(at, yAt(corner.base), at, yAt(corner.tip), graph.px(1.3f), true);
        }
        const auto line = colour(.47f + .35f * graph.glow(0));
        vline(c, graph.toX(u.x), y, height, graph.px(1), line);
        hline(c, x, graph.toY(u.y), w, graph.px(1), line);
        const float row = graph.toY(0) + graph.px(10);
        tabular(c, ctx, "−24", x, row, graph.px(13), 10, .65f, Weight::regular);
        tabular(c, ctx, "0", graph.toX(db.unit(0)) - graph.px(10), row, graph.px(13), 10, .65f, Weight::regular,
                visage::Font::kCenter, graph.px(20));
        tabular(c, ctx, "+18", x, row, graph.px(13), 10, .65f, Weight::regular, visage::Font::kRight, w);
    };
}

// A memoryless shaper preserves the time symmetry of a cosine. Only half a period
// and the real part of each DFT bin are needed, including the two endpoints once.
Harmonics sineHarmonics(const Params& p) {
    constexpr std::size_t n = 2048;
    static const auto cosines = [] {
        std::array<double, n> table{};
        for (std::size_t i = 0; i < n; ++i)
            table[i] = std::cos(2 * std::numbers::pi * static_cast<double>(i) / n);
        return table;
    }();
    const Circuit circuit(p);
    const auto peak = hba::dsp::dbToGain(-12.) * circuit.drive;
    std::array<double, n / 2 + 1> wave{};
    for (std::size_t i = 0; i < wave.size(); ++i)
        wave[i] = circuit.shape(peak * cosines[i]);
    wave.front() *= .5;
    wave.back() *= .5;
    Harmonics result{};
    for (std::size_t k = 0; k < result.size(); ++k) {
        double sum = 0;
        for (std::size_t i = 0; i < wave.size(); ++i)
            sum += wave[i] * cosines[(i * (k + 1)) % n];
        result[k] = static_cast<float>(std::max(-72., hba::dsp::gainToDb(4 * std::abs(sum) / n)));
    }
    return result;
}

void harmonicGraph(Context& ctx, Graph& g) {
    auto values = std::make_shared<Harmonics>();
    g.setInsets(1, 20, 1, 4);
    follow(ctx, g);
    g.onPaint = [&ctx, values](visage::Canvas& c, Graph& graph) {
        const auto& t = ctx.theme;
        *values = sineHarmonics(ctx.model.playedParams());
        const float w = graph.plotW() / static_cast<float>(values->size());
        caps(c, ctx, "−12 DB SINE", 0, 0, ctx.px(12), .7f, 9);
        caps(c, ctx, "ODD", graph.toX(1) - ctx.px(82), 0, ctx.px(12), .9f, 9, visage::Font::kLeft, ctx.px(35),
             linkColour(1));
        caps(c, ctx, "EVEN", graph.toX(1) - ctx.px(42), 0, ctx.px(12), .9f, 9, visage::Font::kRight, ctx.px(42),
             linkColour(0));
        for (std::size_t k = 0; k < values->size(); ++k) {
            const auto colour = linkColour(k % 2 == 0 ? 1 : 0);
            const float x = graph.plotX() + static_cast<float>(k) * w;
            const float top = graph.toY(std::clamp(((*values)[k] + 72.f) / 78.f, 0.f, 1.f));
            const float h = graph.toY(0) - top;
            hline(c, x, graph.toY(0), w * .7f, 1, t.inkA(.24f));
            if (h > 0.f) {
                c.setColor(visage::Brush::vertical(visage::Color(colour),
                                                   visage::Color(hba::ui::colour::withAlpha(colour, .19f))));
                c.rectangle(x, top, w * .7f, h);
            }
        }
    };
    g.describe = [values](visage::Point u) {
        const auto i = std::min(static_cast<std::size_t>(u.x * static_cast<float>(values->size())), values->size() - 1);
        const auto db = (*values)[i];
        return "H" + std::to_string(i + 1) + "  " +
               (db <= -72 ? std::string("≤ −72 dB") : hba::core::formatValueText(db, {Unit::dB}));
    };
}

// At rest as in play, the same three test tones enter the seven-way split. Each
// waveform is its own contribution to the sum. The four faders set the returns.
void probeGraph(Context& ctx, Graph& g) {
    g.setInsets(74, 28, 16, 12);
    for (std::size_t i = 0; i < 4; ++i) {
        const auto id = kLinks[i];
        auto h = hba::kit::handleX(ctx.model, std::string(spec(id).name), id);
        h.grabOnly = true;
        throughRoutesX(
            ctx, h, id, [](float v) { return v; }, [](float u) { return u; }, 0.875f - 0.25f * static_cast<float>(i));
        g.addHandle(std::move(h));
    }
    follow(ctx, g);
    g.onPaint = [&ctx, traces = std::make_shared<std::array<visage::GraphData, 8>>()](visage::Canvas& c, Graph& graph) {
        const Params p = ctx.model.playedParams();
        const Circuit circuit(p);
        static const auto input = [] {
            std::array<std::array<double, 3>, kProbePoints> frames{};
            for (int j = 0; j < kProbePoints; ++j)
                frames[static_cast<std::size_t>(j)] = probeInput(j, kProbePoints);
            return frames;
        }();
        for (auto& d : *traces)
            if (d.numPoints() != kProbePoints)
                d.setNumPoints(kProbePoints);
        double peak = 0.1;
        for (int j = 0; j < kProbePoints; ++j) {
            const auto& in = input[static_cast<std::size_t>(j)];
            const auto stems = circuit.process(in[0], in[1], in[2]);
            for (std::size_t i = 0; i < 4; ++i) {
                (*traces)[i][j] = static_cast<float>(stems[i + 3]);
                peak = std::max(peak, std::abs(stems[i + 3]));
            }
        }
        hba::kit::drawCaption(c, graph, "SAMPLED THREE-TONE TEST");
        const auto legend = [&](float inset, const char* label, unsigned colour) {
            const float x = graph.toX(1) - graph.px(inset);
            if (colour != 0)
                hline(c, x, graph.px(7), graph.px(16), graph.px(1.5f), colour);
            else
                for (std::size_t i = 0; i < kLinks.size(); ++i)
                    hline(c, x + graph.px(4.0f * static_cast<float>(i)), graph.px(7), graph.px(4), graph.px(1.5f),
                          linkColour(i));
            caps(c, ctx, label, x + graph.px(22), graph.px(1), graph.px(12), 0.64f, 9.0f);
        };
        legend(178, "FULL", ctx.theme.inkA(0.4f));
        legend(100, "AT LEVEL", 0);
        const auto& t = ctx.theme;
        const float x = graph.plotX(), w = graph.plotW(), height = graph.plotH() * 0.22f;
        for (std::size_t i = 0; i < 4; ++i) {
            const auto id = kLinks[i];
            const float y = graph.toY(0.875f - 0.25f * static_cast<float>(i));
            hline(c, x, y, w, 1.0f, t.inkA(0.12f));
            hline(c, x, y, w * p[id], 1.0f, t.accentA(0.54f));
            auto& d = (*traces)[i];
            auto& full = (*traces)[i + 4];
            for (int j = 0; j < kProbePoints; ++j) {
                const float u = 0.48f * d[j] / static_cast<float>(peak);
                full[j] = 0.5f - u;
                d[j] = 0.5f - p[id] * u;
            }
            c.setColor(t.inkA(0.25f));
            c.graphLine(full, x, y - 0.5f * height, w, height, graph.px(1.0f));
            c.setColor(hba::ui::colour::withAlpha(linkColour(i), 0.78f));
            c.graphLine(d, x, y - 0.5f * height, w, height, graph.px(1.35f));
            text(c, ctx, std::string(spec(id).name), 0, y - graph.px(7), x, graph.px(14), 10.1f, 0.74f);
        }
    };
}
} // namespace xd::ui
